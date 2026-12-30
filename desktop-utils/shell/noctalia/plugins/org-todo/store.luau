--!nonstrict
-- Shared Org-mode / Markdown parser & non-destructive line writer for local/org-todo.

local Store = {}

export type Item = {
	lineIndex: number,
	endLineIndex: number,
	kind: string, -- "todo" | "done" | "idea"
	text: string,
	meta: string?,
}

export type ParsedDoc = {
	path: string,
	format: string, -- "org" | "md"
	lines: { string },
	todos: { Item },
	dones: { Item },
	ideas: { Item },
	exists: boolean,
}

local function trim(s: string): string
	return (s:gsub("^%s+", ""):gsub("%s+$", ""))
end

function Store.resolveFormat(path: string, formatPref: string?): string
	if formatPref == "org" or formatPref == "md" then
		return formatPref
	end
	local lower = path:lower()
	if lower:match("%.md$") or lower:match("%.markdown$") then
		return "md"
	end
	return "org"
end

function Store.splitLines(content: string): { string }
	local lines = {}
	if content == "" then
		return lines
	end
	local normalized = content:gsub("\r\n", "\n")
	local pos = 1
	while true do
		local nl = normalized:find("\n", pos, true)
		if not nl then
			local tail = normalized:sub(pos)
			if tail ~= "" then
				table.insert(lines, tail)
			end
			break
		end
		table.insert(lines, normalized:sub(pos, nl - 1))
		pos = nl + 1
	end
	return lines
end

local function joinLines(lines: { string }): string
	if #lines == 0 then
		return ""
	end
	return table.concat(lines, "\n") .. "\n"
end

local function formatTimestamp(fmt: string): string
	local ok, ts = pcall(function()
		if fmt == "org" then
			return os.date("[%Y-%m-%d %a %H:%M]")
		else
			return os.date("%Y-%m-%d %H:%M")
		end
	end)
	if ok and type(ts) == "string" then
		return ts
	end
	return ""
end

function Store.ensureParentDir(path: string)
	local dir = path:match("^(.*)/[^/]+$")
	if not dir or dir == "" then
		return
	end
	local expanded = dir:gsub("^~", "$HOME")
	noctalia.runAsync('mkdir -p "' .. expanded .. '"', function() end)
end

local function defaultHeader(fmt: string): { string }
	if fmt == "org" then
		return {
			"#+TITLE: Inbox",
			"",
		}
	end
	return {
		"# Inbox",
		"",
	}
end

local function parseOrg(lines: { string }): ({ Item }, { Item }, { Item })
	local todos: { Item } = {}
	local dones: { Item } = {}
	local ideas: { Item } = {}

	local i = 1
	while i <= #lines do
		local line = lines[i]
		local stars, state, rest = line:match("^(%*+)%s+(TODO)%s+(.+)$")
		if not stars then
			stars, state, rest = line:match("^(%*+)%s+(DONE)%s+(.+)$")
		end

		if stars and state and rest then
			local endIdx = i
			local meta: string? = nil
			-- Capture immediate inactive timestamp line if present
			if i + 1 <= #lines then
				local nextTs = lines[i + 1]:match("^%s*(%[%d%d%d%d%-%d%d%-%d%d[^%]]*%])%s*$")
				if nextTs then
					meta = nextTs
					endIdx = i + 1
				end
			end
			local item: Item = {
				lineIndex = i,
				endLineIndex = endIdx,
				kind = if state == "TODO" then "todo" else "done",
				text = trim(rest),
				meta = meta,
			}
			if state == "TODO" then
				table.insert(todos, item)
			else
				table.insert(dones, item)
			end
			i = endIdx + 1
		else
			-- Idea heading: marked with :idea: tag
			local ideaStars, ideaTitle = line:match("^(%*+)%s+(.-)%s+:idea:%s*$")
			if ideaStars and ideaTitle and trim(ideaTitle) ~= "" then
				local endIdx = i
				local meta: string? = nil
				if i + 1 <= #lines then
					local nextTs = lines[i + 1]:match("^%s*(%[%d%d%d%d%-%d%d%-%d%d[^%]]*%])%s*$")
					if nextTs then
						meta = nextTs
						endIdx = i + 1
					end
				end
				table.insert(ideas, {
					lineIndex = i,
					endLineIndex = endIdx,
					kind = "idea",
					text = trim(ideaTitle),
					meta = meta,
				})
				i = endIdx + 1
			else
				i += 1
			end
		end
	end

	return todos, dones, ideas
end

local function parseMd(lines: { string }): ({ Item }, { Item }, { Item })
	local todos: { Item } = {}
	local dones: { Item } = {}
	local ideas: { Item } = {}

	for i, line in ipairs(lines) do
		local _, mark, rest = line:match("^(%s*[-*])%s+%[([%sxX])%]%s+(.+)$")
		if mark and rest then
			local isDone = (mark == "x" or mark == "X")
			local item: Item = {
				lineIndex = i,
				endLineIndex = i,
				kind = if isDone then "done" else "todo",
				text = trim(rest),
				meta = nil,
			}
			if isDone then
				table.insert(dones, item)
			else
				table.insert(todos, item)
			end
		else
			local _, ideaBody = line:match("^(%s*[-*])%s+(.-)%s+#idea%s*$")
			if ideaBody and trim(ideaBody) ~= "" then
				local ts, cleanText = ideaBody:match("^%((%d%d%d%d%-%d%d%-%d%d%s+%d%d:%d%d)%)%s+(.+)$")
				table.insert(ideas, {
					lineIndex = i,
					endLineIndex = i,
					kind = "idea",
					text = trim(cleanText or ideaBody),
					meta = ts,
				})
			end
		end
	end

	return todos, dones, ideas
end

function Store.load(path: string, formatPref: string?): ParsedDoc
	local fmt = Store.resolveFormat(path, formatPref)
	local raw = noctalia.readFile(path)
	local exists = raw ~= nil
	local lines = Store.splitLines(raw or "")

	local todos, dones, ideas
	if fmt == "org" then
		todos, dones, ideas = parseOrg(lines)
	else
		todos, dones, ideas = parseMd(lines)
	end

	return {
		path = path,
		format = fmt,
		lines = lines,
		todos = todos,
		dones = dones,
		ideas = ideas,
		exists = exists,
	}
end

local function saveLines(path: string, lines: { string }): (boolean, string?)
	local ok, err = noctalia.writeFile(path, joinLines(lines))
	if not ok then
		Store.ensureParentDir(path)
		return false, err
	end
	return true, nil
end

function Store.addItem(doc: ParsedDoc, kind: string, rawText: string): (boolean, string?)
	local text = trim(rawText)
	if text == "" then
		return false, "Empty text"
	end

	local lines = table.clone(doc.lines)
	if #lines == 0 then
		for _, h in ipairs(defaultHeader(doc.format)) do
			table.insert(lines, h)
		end
	end

	local ts = formatTimestamp(doc.format)
	if doc.format == "org" then
		if kind == "idea" then
			table.insert(lines, "* " .. text .. " :idea:")
			if ts ~= "" then
				table.insert(lines, "  " .. ts)
			end
		else
			table.insert(lines, "* TODO " .. text)
			if ts ~= "" then
				table.insert(lines, "  " .. ts)
			end
		end
	else
		if kind == "idea" then
			if ts ~= "" then
				table.insert(lines, "- (" .. ts .. ") " .. text .. " #idea")
			else
				table.insert(lines, "- " .. text .. " #idea")
			end
		else
			table.insert(lines, "- [ ] " .. text)
		end
	end

	return saveLines(doc.path, lines)
end

function Store.toggleTodo(doc: ParsedDoc, item: Item): (boolean, string?)
	local lines = table.clone(doc.lines)
	local line = lines[item.lineIndex]
	if not line then
		return false, "Line not found"
	end

	if doc.format == "org" then
		if item.kind == "todo" then
			lines[item.lineIndex] = (line:gsub("^(%*+%s+)TODO(%s+)", "%1DONE%2", 1))
		elseif item.kind == "done" then
			lines[item.lineIndex] = (line:gsub("^(%*+%s+)DONE(%s+)", "%1TODO%2", 1))
		end
	else
		if item.kind == "todo" then
			lines[item.lineIndex] = (line:gsub("^(%s*[-*]%s+)%[%s%](%s+)", "%1[x]%2", 1))
		elseif item.kind == "done" then
			lines[item.lineIndex] = (line:gsub("^(%s*[-*]%s+)%[[xX]%](%s+)", "%1[ ]%2", 1))
		end
	end

	return saveLines(doc.path, lines)
end

function Store.promoteIdeaToTodo(doc: ParsedDoc, item: Item): (boolean, string?)
	local lines = table.clone(doc.lines)
	local line = lines[item.lineIndex]
	if not line then
		return false, "Line not found"
	end

	if doc.format == "org" then
		local stars, title = line:match("^(%*+)%s+(.-)%s+:idea:%s*$")
		if stars and title then
			lines[item.lineIndex] = stars .. " TODO " .. trim(title)
		end
	else
		local prefix, body = line:match("^(%s*[-*])%s+(.-)%s+#idea%s*$")
		if prefix and body then
			local _, cleanText = body:match("^%((%d%d%d%d%-%d%d%-%d%d%s+%d%d:%d%d)%)%s+(.+)$")
			lines[item.lineIndex] = prefix .. " [ ] " .. trim(cleanText or body)
		end
	end

	return saveLines(doc.path, lines)
end

function Store.deleteItem(doc: ParsedDoc, item: Item): (boolean, string?)
	local lines = {}
	for i, line in ipairs(doc.lines) do
		if i < item.lineIndex or i > item.endLineIndex then
			table.insert(lines, line)
		end
	end
	return saveLines(doc.path, lines)
end

return Store
