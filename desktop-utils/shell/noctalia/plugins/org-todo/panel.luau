--!nonstrict
-- Popup panel for local/org-todo: quick capture for Ideas & TODOs in .org / .md.

local Store = require("./store.luau")

local activeTab = "todo" -- "todo" | "idea" | "done"
local captureKind = "todo" -- "todo" | "idea"
local draftText = ""
local inputNonce = 0
local statusMessage = ""
local currentDoc: Store.ParsedDoc? = nil

local function getFilePath(): string
	local path = noctalia.getConfig("file_path")
	if type(path) == "string" and path ~= "" then
		return path
	end
	return "~/org/inbox.org"
end

local function getFormatPref(): string
	local fmt = noctalia.getConfig("format")
	if type(fmt) == "string" and fmt ~= "" then
		return fmt
	end
	return "auto"
end

local function getDefaultCapture(): string
	local def = noctalia.getConfig("default_capture")
	if def == "idea" then
		return "idea"
	end
	return "todo"
end

local function getEditorCmd(): string
	local cmd = noctalia.getConfig("editor_cmd")
	if type(cmd) == "string" and cmd ~= "" then
		return cmd
	end
	return "kitty -e nvim"
end

local renderUI: () -> ()

local function reloadDoc()
	currentDoc = Store.load(getFilePath(), getFormatPref())
end

local function handleSubmit(raw: string?)
	local source = if type(raw) == "string" and raw ~= "" then raw else draftText
	local text = (source:gsub("^%s+", ""):gsub("%s+$", ""))
	if text == "" then
		return
	end

	-- Prefix shortcuts: "t ..." forces TODO, "i ..." forces Idea
	local targetKind = captureKind
	local body = text
	local prefix, rest = text:match("^([tTiI])%s+(.+)$")
	if prefix and rest then
		if prefix:lower() == "t" then
			targetKind = "todo"
		else
			targetKind = "idea"
		end
		body = rest
	end

	if not currentDoc then
		reloadDoc()
	end
	local doc = currentDoc :: Store.ParsedDoc
	local ok, err = Store.addItem(doc, targetKind, body)
	if ok then
		draftText = ""
		inputNonce += 1
		activeTab = targetKind
		statusMessage = if targetKind == "todo" then "已添加 TODO" else "已记录灵感"
		reloadDoc()
	else
		statusMessage = "写入失败: " .. tostring(err or "请确认目录存在")
	end
	renderUI()
end

local function openInEditor()
	local path = getFilePath()
	local expanded = path:gsub("^~", "$HOME")
	local editor = getEditorCmd()
	local dir = expanded:match("^(.*)/[^/]+$")
	local cmd
	if dir and dir ~= "" then
		cmd = string.format('mkdir -p "%s" && touch "%s" && %s "%s"', dir, expanded, editor, expanded)
	else
		cmd = string.format('touch "%s" && %s "%s"', expanded, editor, expanded)
	end
	noctalia.runAsync(cmd, function() end)
end

local function buildItemRow(doc: Store.ParsedDoc, item: Store.Item)
	if item.kind == "idea" then
		local titleChildren = {
			ui.label({ text = item.text, wrap = true }),
		}
		if item.meta and item.meta ~= "" then
			table.insert(titleChildren, ui.label({
				text = item.meta,
				fontSize = 11,
				color = "on_surface_variant",
			}))
		end

		return ui.row({
			padding = 8,
			gap = 8,
			align = "center",
			fill = "surface_container",
			radius = 8,
		}, {
			ui.glyph({ name = "bulb", color = "tertiary", size = 16 }),
			ui.column({ gap = 2, flexGrow = 1 }, titleChildren),
			ui.button({
				glyph = "checklist",
				variant = "ghost",
				onClick = function()
					local ok, err = Store.promoteIdeaToTodo(doc, item)
					if ok then
						statusMessage = "已转为 TODO"
						reloadDoc()
					else
						statusMessage = "转换失败: " .. tostring(err)
					end
					renderUI()
				end,
			}),
			ui.button({
				glyph = "x",
				variant = "ghost",
				onClick = function()
					local ok, err = Store.deleteItem(doc, item)
					if ok then
						statusMessage = "已删除"
						reloadDoc()
					else
						statusMessage = "删除失败: " .. tostring(err)
					end
					renderUI()
				end,
			}),
		})
	end

	local isDone = (item.kind == "done")
	local titleChildren = {
		ui.label({
			text = item.text,
			wrap = true,
			color = if isDone then "on_surface_variant" else "on_surface",
		}),
	}
	if item.meta and item.meta ~= "" then
		table.insert(titleChildren, ui.label({
			text = item.meta,
			fontSize = 11,
			color = "on_surface_variant",
		}))
	end

	return ui.row({
		padding = 8,
		gap = 8,
		align = "center",
		fill = "surface_container",
		radius = 8,
	}, {
		ui.button({
			glyph = if isDone then "square-check" else "square",
			variant = "ghost",
			onClick = function()
				local ok, err = Store.toggleTodo(doc, item)
				if ok then
					statusMessage = if isDone then "已重新打开" else "已完成"
					reloadDoc()
				else
					statusMessage = "更新失败: " .. tostring(err)
				end
				renderUI()
			end,
		}),
		ui.column({ gap = 2, flexGrow = 1 }, titleChildren),
		ui.button({
			glyph = "x",
			variant = "ghost",
			onClick = function()
				local ok, err = Store.deleteItem(doc, item)
				if ok then
					statusMessage = "已删除"
					reloadDoc()
				else
					statusMessage = "删除失败: " .. tostring(err)
				end
				renderUI()
			end,
		}),
	})
end

renderUI = function()
	if not currentDoc then
		reloadDoc()
	end
	local doc = currentDoc :: Store.ParsedDoc

	local activeItems: { Store.Item }
	local emptyHint: string
	if activeTab == "todo" then
		activeItems = doc.todos
		emptyHint = "暂无待办，在上方输入后按回车即可记录"
	elseif activeTab == "idea" then
		activeItems = doc.ideas
		emptyHint = "暂无灵感记录（输入框前缀 'i ' 可快速记灵感）"
	else
		activeItems = doc.dones
		emptyHint = "暂无已完成项"
	end

	local listChildren = {}
	if #activeItems == 0 then
		table.insert(listChildren, ui.label({
			text = emptyHint,
			color = "on_surface_variant",
			align = "center",
		}))
	else
		for _, item in ipairs(activeItems) do
			table.insert(listChildren, buildItemRow(doc, item))
		end
	end

	local footerLeft = doc.path .. "  [" .. doc.format:upper() .. "]"
	if statusMessage ~= "" then
		footerLeft = statusMessage .. " · " .. footerLeft
	end

	panel.render(
		ui.column({ gap = 10, padding = 14, flexGrow = 1 }, {
			-- Header
			ui.row({ align = "center", gap = 8 }, {
				ui.glyph({ name = "checklist", color = "primary", size = 18 }),
				ui.label({
					text = "灵感与 TODO",
					fontSize = 16,
					fontWeight = "bold",
					flexGrow = 1,
				}),
				ui.button({
					glyph = "refresh",
					variant = "ghost",
					onClick = function()
						statusMessage = "已刷新"
						reloadDoc()
						renderUI()
					end,
				}),
				ui.button({
					glyph = "external-link",
					variant = "ghost",
					onClick = function()
						openInEditor()
					end,
				}),
			}),

			-- Quick capture mode switcher + input
			ui.row({ gap = 6, align = "center" }, {
				ui.button({
					text = "TODO",
					glyph = "checklist",
					variant = if captureKind == "todo" then "primary" else "ghost",
					onClick = function()
						captureKind = "todo"
						renderUI()
					end,
				}),
				ui.button({
					text = "灵感",
					glyph = "bulb",
					variant = if captureKind == "idea" then "primary" else "ghost",
					onClick = function()
						captureKind = "idea"
						renderUI()
					end,
				}),
			}),

			ui.row({ gap = 6, align = "center" }, {
				ui.input({
					key = "capture_input_" .. tostring(inputNonce),
					value = draftText,
					placeholder = if captureKind == "todo"
						then "输入 TODO 并回车（前缀 'i ' 记灵感）..."
						else "输入灵感并回车（前缀 't ' 记 TODO）...",
					flexGrow = 1,
					submitOnEnter = true,
					onChange = function(text)
						draftText = text
					end,
					onSubmit = function(text)
						handleSubmit(text)
					end,
				}),
				ui.button({
					glyph = "plus",
					variant = "primary",
					onClick = function()
						handleSubmit(draftText)
					end,
				}),
			}),

			-- Filter tabs
			ui.row({ gap = 6, align = "center" }, {
				ui.button({
					text = string.format("待办 (%d)", #doc.todos),
					variant = if activeTab == "todo" then "primary" else "ghost",
					onClick = function()
						activeTab = "todo"
						renderUI()
					end,
				}),
				ui.button({
					text = string.format("灵感 (%d)", #doc.ideas),
					variant = if activeTab == "idea" then "primary" else "ghost",
					onClick = function()
						activeTab = "idea"
						renderUI()
					end,
				}),
				ui.button({
					text = string.format("已完成 (%d)", #doc.dones),
					variant = if activeTab == "done" then "primary" else "ghost",
					onClick = function()
						activeTab = "done"
						renderUI()
					end,
				}),
			}),

			ui.separator({}),

			-- Scrollable items list
			ui.scroll({
				flexGrow = 1,
				gap = 6,
				clip = true,
			}, listChildren),

			ui.separator({}),

			-- Footer
			ui.label({
				text = footerLeft,
				fontSize = 11,
				color = "on_surface_variant",
			}),
		})
	)
end

function onOpen(_context)
	captureKind = getDefaultCapture()
	statusMessage = ""
	reloadDoc()
	if currentDoc and not currentDoc.exists then
		Store.ensureParentDir(currentDoc.path)
	end
	renderUI()
end

function onConfigChanged()
	reloadDoc()
	renderUI()
end
