--!nonstrict
-- Shared Org-mode / Markdown parser, live preview renderer & auto-save store for local/org-todo.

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
	raw: string,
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

-- Preserves trailing empty lines (used by the live preview renderer).
local function splitLinesPreserveEmpty(content: string): { string }
	local lines = {}
	if content == "" then
		return lines
	end
	local normalized = content:gsub("\r\n", "\n")
	local pos = 1
	while true do
		local nl = normalized:find("\n", pos, true)
		if not nl then
			table.insert(lines, normalized:sub(pos))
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
	if type(noctalia) == "table" and type(noctalia.mkdirAll) == "function" then
		pcall(noctalia.mkdirAll, dir)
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

function Store.parseContent(path: string, raw: string, formatPref: string?, exists: boolean?): ParsedDoc
	local fmt = Store.resolveFormat(path, formatPref)
	local normalized = (raw or ""):gsub("\r\n", "\n")
	local lines = Store.splitLines(normalized)

	local todos, dones, ideas
	if fmt == "org" then
		todos, dones, ideas = parseOrg(lines)
	else
		todos, dones, ideas = parseMd(lines)
	end

	return {
		path = path,
		format = fmt,
		raw = normalized,
		lines = lines,
		todos = todos,
		dones = dones,
		ideas = ideas,
		exists = if exists == nil then true else exists,
	}
end

function Store.load(path: string, formatPref: string?): ParsedDoc
	local raw = noctalia.readFile(path)
	local exists = raw ~= nil
	return Store.parseContent(path, raw or "", formatPref, exists)
end

function Store.writeRaw(path: string, content: string): (boolean, string?)
	Store.ensureParentDir(path)
	local normalized = content:gsub("\r\n", "\n")
	local ok, err = noctalia.writeFile(path, normalized)
	if not ok then
		return false, err
	end
	return true, nil
end

local function saveLines(path: string, lines: { string }): (boolean, string?)
	return Store.writeRaw(path, joinLines(lines))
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

-- ============================================================================
-- Live Preview Renderers (Org-mode -> Markdown & Markdown preview enhancement)
-- ============================================================================

local function convertOrgInline(text: string): string
	if text == "" then
		return ""
	end

	-- Protect inline code, links, and timestamps with placeholders so emphasis
	-- rules do not mangle URLs, paths, or code spans.
	local tokens: { string } = {}
	local function stash(rendered: string): string
		table.insert(tokens, rendered)
		return "\001ORG" .. tostring(#tokens) .. "\002"
	end

	local out = text

	-- Links: [[url][description]] and [[url]]
	out = out:gsub("%[%[(.-)%]%[(.-)%]%]", function(url, desc)
		return stash("[" .. desc .. "](" .. url .. ")")
	end)
	out = out:gsub("%[%[(.-)%]%]", function(url)
		return stash("[" .. url .. "](" .. url .. ")")
	end)

	-- Inline code: ~code~ and =verbatim=
	out = out:gsub("~([^~\n]+)~", function(code)
		return stash("`" .. code .. "`")
	end)
	out = out:gsub("=([^=\n]+)=", function(code)
		return stash("`" .. code .. "`")
	end)

	-- Active & inactive Org timestamps: <2027-01-01 Fri ...> and [2027-01-01 Fri ...]
	out = out:gsub("(%[%d%d%d%d%-%d%d%-%d%d[^%]]*%])", function(ts)
		return stash("`" .. ts .. "`")
	end)
	out = out:gsub("(<%d%d%d%d%-%d%d%-%d%d[^>]*>)", function(ts)
		return stash("`" .. ts .. "`")
	end)

	-- Protect raw http(s):// URLs from /italic/ conversion
	out = out:gsub("(https?://%S+)", function(url)
		return stash("[" .. url .. "](" .. url .. ")")
	end)

	-- Pad with sentinel spaces so boundary checks work cleanly at string start/end
	local padded = " " .. out .. " "

	-- Bold: *text* -> **text** (non-whitespace edges, preceded by whitespace or punctuation)
	padded = padded:gsub("([%s%(%[%{%p])%*([^%s%*][^%*]-)%*([%s%)%]%}%.,;:!%?])", "%1**%2**%3")
	padded = padded:gsub("([%s%(%[%{%p])%*([^%s%*])%*([%s%)%]%}%.,;:!%?])", "%1**%2**%3")

	-- Strikethrough: +text+ -> ~~text~~
	padded = padded:gsub("([%s%(%[%{])%+([^%s%+][^%+]-)%+([%s%)%]%}%.,;:!%?])", "%1~~%2~~%3")

	-- Italic: /text/ -> *text* (only when bounded by whitespace/brackets, avoiding file paths)
	padded = padded:gsub("([%s%(%[%{])/([^%s/][^/]-)/([%s%)%]%}%.,;:!%?])", "%1*%2*%3")

	out = padded:sub(2, #padded - 1)

	-- Restore stashed tokens
	out = out:gsub("\001ORG(%d+)\002", function(idxStr)
		local idx = tonumber(idxStr)
		if idx and tokens[idx] then
			return tokens[idx]
		end
		return ""
	end)

	return out
end

local function isOrgTableSeparator(line: string): boolean
	return line:match("^%s*|[-+%s]+|%s*$") ~= nil or line:match("^%s*|[-+%s]+$") ~= nil
end

local function countTableColumns(line: string): number
	local trimmed = trim(line)
	if trimmed:sub(1, 1) == "|" then
		trimmed = trimmed:sub(2)
	end
	if trimmed:sub(-1) == "|" then
		trimmed = trimmed:sub(1, -2)
	end
	local cols = 1
	for _ in trimmed:gmatch("|") do
		cols += 1
	end
	return cols
end

local function buildMdTableSeparator(cols: number): string
	local parts = {}
	for _ = 1, math.max(cols, 1) do
		table.insert(parts, "---")
	end
	return "| " .. table.concat(parts, " | ") .. " |"
end

local function formatOrgTags(tagBlock: string): (string, boolean)
	local badges = {}
	local hasIdea = false
	for tag in tagBlock:gmatch("([^:]+)") do
		if tag ~= "" then
			if tag:lower() == "idea" then
				hasIdea = true
			end
			table.insert(badges, "`:" .. tag .. ":`")
		end
	end
	return table.concat(badges, " "), hasIdea
end

function Store.orgToMarkdown(raw: string): string
	local lines = splitLinesPreserveEmpty(raw)
	local out: { string } = {}
	local inSrc = false
	local inExample = false
	local inQuote = false
	local inDrawer = false
	local i = 1

	while i <= #lines do
		local line = lines[i]
		local trimmed = trim(line)
		local lower = trimmed:lower()

		-- Handle active block states first
		if inSrc then
			if lower:match("^#%+%s*end_src") then
				table.insert(out, "```")
				table.insert(out, "")
				inSrc = false
			else
				table.insert(out, line)
			end
			i += 1
		elseif inExample then
			if lower:match("^#%+%s*end_example") then
				table.insert(out, "```")
				table.insert(out, "")
				inExample = false
			else
				table.insert(out, line)
			end
			i += 1
		elseif inQuote then
			if lower:match("^#%+%s*end_quote") then
				table.insert(out, "")
				inQuote = false
			else
				if trimmed == "" then
					table.insert(out, "")
				else
					table.insert(out, "▎ *" .. convertOrgInline(trimmed) .. "*")
				end
			end
			i += 1
		elseif inDrawer then
			if lower == ":end:" then
				inDrawer = false
			end
			i += 1
		else
			-- Start of Org drawers (:PROPERTIES:, :LOGBOOK:, etc.)
			if trimmed:match("^:[%a_]+:$") and lower ~= ":end:" then
				inDrawer = true
				i += 1
			-- Start of source block
			elseif lower:match("^#%+%s*begin_src") then
				local lang = trimmed:match("^#%+%s*[Bb][Ee][Gg][Ii][Nn]_[Ss][Rr][Cc]%s+([^%s]+)") or ""
				table.insert(out, "```" .. lang)
				inSrc = true
				i += 1
			-- Start of example block
			elseif lower:match("^#%+%s*begin_example") then
				table.insert(out, "```")
				inExample = true
				i += 1
			-- Start of quote block
			elseif lower:match("^#%+%s*begin_quote") then
				inQuote = true
				i += 1
			-- Org document metadata keywords
			elseif lower:match("^#%+%s*title:") then
				local title = trim(trimmed:gsub("^#%+%s*[Tt][Ii][Tt][Ll][Ee]:", "", 1))
				if title ~= "" then
					table.insert(out, "# " .. convertOrgInline(title))
					table.insert(out, "")
				end
				i += 1
			elseif lower:match("^#%+%s*subtitle:") then
				local sub = trim(trimmed:gsub("^#%+%s*[Ss][Uu][Bb][Tt][Ii][Tt][Ll][Ee]:", "", 1))
				if sub ~= "" then
					table.insert(out, "*" .. convertOrgInline(sub) .. "*")
					table.insert(out, "")
				end
				i += 1
			elseif lower:match("^#%+%s*author:") or lower:match("^#%+%s*date:") or lower:match("^#%+%s*filetags:") then
				local k, v = trimmed:match("^#%+%s*([%w_%-]+):%s*(.*)$")
				if k and trim(v) ~= "" then
					table.insert(out, "`" .. k:upper() .. "` " .. convertOrgInline(trim(v)))
				end
				i += 1
			-- Other Org #+KEYWORD directives or # comments -> omit from preview
			elseif trimmed:match("^#%+") or trimmed:match("^#%s") or trimmed == "#" then
				i += 1
			-- Horizontal rule: 5+ dashes
			elseif trimmed:match("^%-%-%-%-%-+%s*$") then
				table.insert(out, "---")
				i += 1
			-- Org tables: collect contiguous | ... rows
			elseif trimmed:sub(1, 1) == "|" then
				local tableBlock: { string } = {}
				local hasSep = false
				local maxCols = 1
				while i <= #lines and trim(lines[i]):sub(1, 1) == "|" do
					local tline = trim(lines[i])
					if isOrgTableSeparator(tline) then
						hasSep = true
						table.insert(tableBlock, "__SEP__")
					else
						local cols = countTableColumns(tline)
						if cols > maxCols then
							maxCols = cols
						end
						table.insert(tableBlock, convertOrgInline(tline))
					end
					i += 1
				end

				local sepLine = buildMdTableSeparator(maxCols)
				local emittedSep = false
				for rowIdx, row in ipairs(tableBlock) do
					if row == "__SEP__" then
						if not emittedSep then
							table.insert(out, sepLine)
							emittedSep = true
						end
					else
						table.insert(out, row)
						if rowIdx == 1 and not hasSep and #tableBlock > 1 then
							table.insert(out, sepLine)
							emittedSep = true
						end
					end
				end
				table.insert(out, "")
			-- Org headings: * Heading
			elseif line:match("^(%*+)%s+(.+)$") then
				local stars, rest = line:match("^(%*+)%s+(.+)$")
				local level = math.min(#stars, 6)
				local hashes = string.rep("#", level)
				local body = trim(rest)

				-- Extract trailing :tag1:tag2:
				local tagSuffix = ""
				local hasIdea = false
				local beforeTags, rawTags = body:match("^(.-)%s+(:[%w_@#%%:]+:)%s*$")
				if beforeTags and rawTags then
					body = trim(beforeTags)
					tagSuffix, hasIdea = formatOrgTags(rawTags)
				end

				-- Extract TODO / DONE / NEXT / WAITING / CANCELLED keyword
				local keyword, afterKw = body:match("^(TODO)%s+(.+)$")
				if not keyword then
					keyword, afterKw = body:match("^(DONE)%s+(.+)$")
				end
				if not keyword then
					keyword, afterKw = body:match("^(NEXT)%s+(.+)$")
				end
				if not keyword then
					keyword, afterKw = body:match("^(WAITING)%s+(.+)$")
				end
				if not keyword then
					keyword, afterKw = body:match("^(CANCELLED)%s+(.+)$")
				end
				if keyword and afterKw then
					body = trim(afterKw)
				end

				-- Extract priority cookie [#A]
				local prio, afterPrio = body:match("^(%[#%u%])%s+(.+)$")
				if prio and afterPrio then
					body = trim(afterPrio)
				end

				local renderedBody = convertOrgInline(body)
				local pieces = {}
				if keyword == "TODO" or keyword == "NEXT" or keyword == "WAITING" then
					table.insert(pieces, "☐ **" .. keyword .. "**")
				elseif keyword == "DONE" or keyword == "CANCELLED" then
					table.insert(pieces, "☑ **" .. keyword .. "**")
					renderedBody = "~~" .. renderedBody .. "~~"
				elseif hasIdea then
					table.insert(pieces, "💡")
				end
				if prio then
					table.insert(pieces, "`" .. prio .. "`")
				end
				if renderedBody ~= "" then
					table.insert(pieces, renderedBody)
				end
				if tagSuffix ~= "" then
					table.insert(pieces, tagSuffix)
				end

				table.insert(out, hashes .. " " .. table.concat(pieces, " "))
				i += 1
			-- Org checkbox list items: - [ ] / - [X] / - [-] / + [ ]
			elseif line:match("^(%s*)[-+*]%s+%[([%s%-%xX])%]%s+(.*)$") then
				local indent, mark, rest = line:match("^(%s*)[-+*]%s+%[([%s%-%xX])%]%s+(.*)$")
				local content = convertOrgInline(rest)
				if mark == "x" or mark == "X" then
					table.insert(out, indent .. "- ☑ ~~" .. content .. "~~")
				elseif mark == "-" then
					table.insert(out, indent .. "- ◐ " .. content)
				else
					table.insert(out, indent .. "- ☐ " .. content)
				end
				i += 1
			-- Org unordered list with + or -
			elseif line:match("^(%s*)[+-]%s+(.*)$") then
				local indent, rest = line:match("^(%s*)[+-]%s+(.*)$")
				table.insert(out, indent .. "- " .. convertOrgInline(rest))
				i += 1
			-- Org ordered list with 1) or 1.
			elseif line:match("^(%s*)(%d+)[%.%)]%s+(.*)$") then
				local indent, num, rest = line:match("^(%s*)(%d+)[%.%)]%s+(.*)$")
				table.insert(out, indent .. num .. ". " .. convertOrgInline(rest))
				i += 1
			-- SCHEDULED / DEADLINE / CLOSED planning lines
			elseif trimmed:match("^SCHEDULED:") or trimmed:match("^DEADLINE:") or trimmed:match("^CLOSED:") then
				table.insert(out, convertOrgInline(trimmed))
				i += 1
			-- Regular text / blank lines
			else
				if trimmed == "" then
					table.insert(out, "")
				else
					table.insert(out, convertOrgInline(line))
				end
				i += 1
			end
		end
	end

	-- Close unterminated code block so live preview stays valid while typing
	if inSrc or inExample then
		table.insert(out, "```")
	end

	return table.concat(out, "\n")
end

function Store.markdownToPreview(raw: string): string
	local lines = splitLinesPreserveEmpty(raw)
	local out: { string } = {}
	local inFence = false

	for _, line in ipairs(lines) do
		local trimmed = trim(line)
		if trimmed:match("^```") or trimmed:match("^~~~") then
			inFence = not inFence
			table.insert(out, line)
		elseif inFence then
			table.insert(out, line)
		else
			-- Render GFM task list checkboxes crisply as Unicode boxes
			local indent, mark, rest = line:match("^(%s*)[-*+]%s+%[([%sxX])%]%s+(.*)$")
			if indent and mark and rest then
				if mark == "x" or mark == "X" then
					table.insert(out, indent .. "- ☑ ~~" .. rest .. "~~")
				else
					table.insert(out, indent .. "- ☐ " .. rest)
				end
			-- Style blockquotes explicitly since Noctalia MarkdownView has no blockquote block styling
			elseif line:match("^%s*>%s?(.*)$") then
				local quoteBody = line:match("^%s*>%s?(.*)$")
				if trim(quoteBody) == "" then
					table.insert(out, "")
				else
					table.insert(out, "▎ *" .. quoteBody .. "*")
				end
			else
				table.insert(out, line)
			end
		end
	end

	if inFence then
		table.insert(out, "```")
	end

	return table.concat(out, "\n")
end

function Store.renderPreviewMarkdown(raw: string, format: string): string
	if trim(raw or "") == "" then
		if format == "org" then
			return "*空白笔记 — 在左侧输入 Org-mode 内容即可实时渲染并自动保存*"
		end
		return "*空白笔记 — 在左侧输入 Markdown 内容即可实时渲染并自动保存*"
	end

	if format == "org" then
		return Store.orgToMarkdown(raw)
	end
	return Store.markdownToPreview(raw)
end

return Store
