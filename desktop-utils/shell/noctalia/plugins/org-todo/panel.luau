--!nonstrict
-- Centered floating Org-mode & Markdown live notebook panel for local/org-todo.
-- Features:
--   1. Top-left close button (`panel.close()`)
--   2. Live split WYSIWYG editor + real-time Org-mode & Markdown preview
--   3. Debounced + immediate real-time auto-save (never loses edits on close)
--   4. Built-in structured TODO / Idea / Done quick management tab

local Store = require("./store.luau")

local viewMode = "split" -- "split" | "preview" | "tasks"
local activeTab = "todo" -- "todo" | "idea" | "done"
local captureKind = "todo" -- "todo" | "idea"
local draftText = ""
local inputNonce = 0

local editorText = ""
local lastSavedText = ""
local editorNonce = 0
local previewFormatOverride: string? = nil -- nil = follow file format, or "org" / "md"

local isPanelOpen = false
local isDirty = false
local idleTicks = 0
local dirtyTicks = 0
local pollTicks = 0
local lastKnownMtime: number? = nil

local saveStateText = "已同步"
local saveStateColor = "on_surface_variant"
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

local function getActiveRenderFormat(doc: Store.ParsedDoc): string
	if previewFormatOverride == "org" or previewFormatOverride == "md" then
		return previewFormatOverride
	end
	return doc.format
end

local function currentTimeLabel(): string
	local ok, ts = pcall(function()
		return os.date("%H:%M:%S")
	end)
	if ok and type(ts) == "string" then
		return ts
	end
	return ""
end

local function readFileMtime(path: string): number?
	if type(noctalia) == "table" and type(noctalia.fileInfo) == "function" then
		local ok, info = pcall(noctalia.fileInfo, path)
		if ok and type(info) == "table" and type(info.mtime) == "number" then
			return info.mtime
		end
	end
	return nil
end

local renderUI: () -> ()

local function reloadFromDisk(resetEditorInput: boolean)
	local path = getFilePath()
	local doc = Store.load(path, getFormatPref())
	currentDoc = doc
	editorText = doc.raw
	lastSavedText = doc.raw
	isDirty = false
	idleTicks = 0
	dirtyTicks = 0
	lastKnownMtime = readFileMtime(path)
	if resetEditorInput then
		editorNonce += 1
	end
	saveStateText = "已同步"
	saveStateColor = "on_surface_variant"
end

local function flushSave(force: boolean): boolean
	if not isDirty and (not force or editorText == lastSavedText) then
		return true
	end

	local path = getFilePath()
	local ok, err = Store.writeRaw(path, editorText)
	if ok then
		lastSavedText = editorText
		isDirty = false
		idleTicks = 0
		dirtyTicks = 0
		lastKnownMtime = readFileMtime(path)
		currentDoc = Store.parseContent(path, editorText, getFormatPref(), true)
		local ts = currentTimeLabel()
		saveStateText = if ts ~= "" then ("已保存 " .. ts) else "已保存"
		saveStateColor = "primary"
		return true
	else
		saveStateText = "保存失败: " .. tostring(err or "请检查目录权限")
		saveStateColor = "error"
		return false
	end
end

local function onEditorChange(text: string)
	if text == editorText then
		return
	end
	editorText = text
	isDirty = true
	idleTicks = 0
	saveStateText = "保存中…"
	saveStateColor = "tertiary"
	-- Keep in-memory counts in sync as user types
	currentDoc = Store.parseContent(getFilePath(), editorText, getFormatPref(), true)
	renderUI()
end

local function appendSnippet(snippet: string)
	if editorText ~= "" and editorText:sub(-1) ~= "\n" then
		editorText = editorText .. "\n" .. snippet
	else
		editorText = editorText .. snippet
	end
	editorNonce += 1
	isDirty = true
	flushSave(true)
	renderUI()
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

	flushSave(false)
	if not currentDoc then
		reloadFromDisk(true)
	end
	local doc = currentDoc :: Store.ParsedDoc
	local ok, err = Store.addItem(doc, targetKind, body)
	if ok then
		draftText = ""
		inputNonce += 1
		activeTab = targetKind
		statusMessage = if targetKind == "todo" then "已添加 TODO" else "已记录灵感"
		reloadFromDisk(true)
	else
		statusMessage = "写入失败: " .. tostring(err or "请确认目录存在")
	end
	renderUI()
end

local function openInEditor()
	flushSave(true)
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
	local rowKey = string.format("%s_%d", item.kind, item.lineIndex)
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
			key = rowKey,
			padding = 8,
			gap = 8,
			align = "center",
			fill = "surface_container",
			radius = 8,
		}, {
			ui.glyph({ name = "bulb", color = "tertiary", size = 16 }),
			ui.column({ gap = 2, flexGrow = 1 }, titleChildren),
			ui.button({
				key = rowKey .. "_promote",
				glyph = "checklist",
				variant = "ghost",
				onClick = function()
					local ok, err = Store.promoteIdeaToTodo(doc, item)
					if ok then
						statusMessage = "已转为 TODO"
						reloadFromDisk(true)
					else
						statusMessage = "转换失败: " .. tostring(err)
					end
					renderUI()
				end,
			}),
			ui.button({
				key = rowKey .. "_del",
				glyph = "x",
				variant = "ghost",
				onClick = function()
					local ok, err = Store.deleteItem(doc, item)
					if ok then
						statusMessage = "已删除"
						reloadFromDisk(true)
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
		key = rowKey,
		padding = 8,
		gap = 8,
		align = "center",
		fill = "surface_container",
		radius = 8,
	}, {
		ui.button({
			key = rowKey .. "_toggle",
			glyph = if isDone then "square-check" else "square",
			variant = "ghost",
			onClick = function()
				local ok, err = Store.toggleTodo(doc, item)
				if ok then
					statusMessage = if isDone then "已重新打开" else "已完成"
					reloadFromDisk(true)
				else
					statusMessage = "更新失败: " .. tostring(err)
				end
				renderUI()
			end,
		}),
		ui.column({ gap = 2, flexGrow = 1 }, titleChildren),
		ui.button({
			key = rowKey .. "_del",
			glyph = "x",
			variant = "ghost",
			onClick = function()
				local ok, err = Store.deleteItem(doc, item)
				if ok then
					statusMessage = "已删除"
					reloadFromDisk(true)
				else
					statusMessage = "删除失败: " .. tostring(err)
				end
				renderUI()
			end,
		}),
	})
end

local function buildEditorPane(renderFmt: string)
	local isOrg = (renderFmt == "org")
	return ui.column({
		gap = 8,
		padding = 10,
		flexGrow = 1,
		fill = "surface_container",
		radius = 10,
	}, {
		ui.row({ align = "center", gap = 6 }, {
			ui.glyph({ name = "edit", color = "primary", size = 14 }),
			ui.label({
				text = if isOrg then "编辑 · Org-mode" else "编辑 · Markdown",
				fontSize = 12,
				fontWeight = "bold",
				color = "on_surface_variant",
				flexGrow = 1,
			}),
			ui.button({
				key = "snip_todo",
				text = "+ TODO",
				variant = "ghost",
				onClick = function()
					if isOrg then
						appendSnippet("* TODO ")
					else
						appendSnippet("- [ ] ")
					end
				end,
			}),
			ui.button({
				key = "snip_heading",
				text = "+ 标题",
				variant = "ghost",
				onClick = function()
					if isOrg then
						appendSnippet("* ")
					else
						appendSnippet("## ")
					end
				end,
			}),
			ui.button({
				key = "snip_code",
				text = "+ 代码",
				variant = "ghost",
				onClick = function()
					if isOrg then
						appendSnippet("#+BEGIN_SRC \n\n#+END_SRC\n")
					else
						appendSnippet("```\n\n```\n")
					end
				end,
			}),
		}),
		ui.input({
			key = "note_editor_" .. tostring(editorNonce),
			value = editorText,
			placeholder = if isOrg
				then "直接输入 Org-mode 内容，右侧实时渲染并自动保存...\n示例: * TODO 任务 / *粗体* / ~代码~ / #+BEGIN_SRC"
				else "直接输入 Markdown 内容，右侧实时渲染并自动保存...\n示例: # 标题 / - [ ] 待办 / **粗体** / `代码`",
			multiline = true,
			flexGrow = 1,
			focus = true,
			onChange = function(text)
				onEditorChange(text)
			end,
			onSubmit = function(text)
				editorText = text
				isDirty = true
				flushSave(true)
				renderUI()
			end,
		}),
	})
end

local function buildPreviewPane(renderFmt: string)
	local previewMd = Store.renderPreviewMarkdown(editorText, renderFmt)
	return ui.column({
		gap = 8,
		padding = 12,
		flexGrow = 1,
		fill = "surface_container_low",
		radius = 10,
	}, {
		ui.row({ align = "center", gap = 6 }, {
			ui.glyph({ name = "eye", color = "secondary", size = 14 }),
			ui.label({
				text = if renderFmt == "org" then "实时渲染 · Org-mode" else "实时渲染 · Markdown",
				fontSize = 12,
				fontWeight = "bold",
				color = "on_surface_variant",
				flexGrow = 1,
			}),
		}),
		ui.scroll({
			flexGrow = 1,
			clip = true,
		}, {
			ui.markdown({
				text = previewMd,
			}),
		}),
	})
end

local function buildTasksBody(doc: Store.ParsedDoc)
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

	return ui.column({ gap = 10, flexGrow = 1 }, {
		ui.row({ gap = 6, align = "center" }, {
			ui.button({
				key = "cap_todo",
				text = "TODO",
				glyph = "checklist",
				variant = if captureKind == "todo" then "primary" else "ghost",
				onClick = function()
					captureKind = "todo"
					renderUI()
				end,
			}),
			ui.button({
				key = "cap_idea",
				text = "灵感",
				glyph = "bulb",
				variant = if captureKind == "idea" then "primary" else "ghost",
				onClick = function()
					captureKind = "idea"
					renderUI()
				end,
			}),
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
				key = "cap_submit",
				glyph = "plus",
				variant = "primary",
				onClick = function()
					handleSubmit(draftText)
				end,
			}),
		}),

		ui.row({ gap = 6, align = "center" }, {
			ui.button({
				key = "tab_todo",
				text = string.format("待办 (%d)", #doc.todos),
				variant = if activeTab == "todo" then "primary" else "ghost",
				onClick = function()
					activeTab = "todo"
					renderUI()
				end,
			}),
			ui.button({
				key = "tab_idea",
				text = string.format("灵感 (%d)", #doc.ideas),
				variant = if activeTab == "idea" then "primary" else "ghost",
				onClick = function()
					activeTab = "idea"
					renderUI()
				end,
			}),
			ui.button({
				key = "tab_done",
				text = string.format("已完成 (%d)", #doc.dones),
				variant = if activeTab == "done" then "primary" else "ghost",
				onClick = function()
					activeTab = "done"
					renderUI()
				end,
			}),
		}),

		ui.scroll({
			flexGrow = 1,
			gap = 6,
			clip = true,
		}, listChildren),
	})
end

renderUI = function()
	if not currentDoc then
		reloadFromDisk(true)
	end
	local doc = currentDoc :: Store.ParsedDoc
	local renderFmt = getActiveRenderFormat(doc)

	local bodyNode
	if viewMode == "split" then
		bodyNode = ui.row({
			gap = 12,
			flexGrow = 1,
			align = "stretch",
		}, {
			buildEditorPane(renderFmt),
			buildPreviewPane(renderFmt),
		})
	elseif viewMode == "preview" then
		bodyNode = buildPreviewPane(renderFmt)
	else
		bodyNode = buildTasksBody(doc)
	end

	local lineCount = #doc.lines
	local statsText = string.format("%d 行 · TODO %d · 灵感 %d · Ctrl+Enter 立即保存", lineCount, #doc.todos, #doc.ideas)
	local pathText = doc.path
	if statusMessage ~= "" then
		pathText = statusMessage .. " · " .. pathText
	end

	panel.render(
		ui.column({ gap = 10, padding = 14, flexGrow = 1 }, {
			-- Header: Top-left Close button + Title + Mode Switcher + Utilities
			ui.row({ align = "center", gap = 8 }, {
				ui.button({
					key = "btn_close_top_left",
					glyph = "x",
					variant = "ghost",
					onClick = function()
						flushSave(true)
						panel.close()
					end,
				}),
				ui.glyph({ name = "notes", color = "primary", size = 18 }),
				ui.label({
					text = "Org / Markdown 笔记",
					fontSize = 15,
					fontWeight = "bold",
					flexGrow = 1,
				}),
				ui.button({
					key = "btn_toggle_format",
					text = renderFmt:upper(),
					variant = "ghost",
					onClick = function()
						if renderFmt == "org" then
							previewFormatOverride = "md"
						else
							previewFormatOverride = "org"
						end
						renderUI()
					end,
				}),
				ui.button({
					key = "mode_split",
					text = "即写即看",
					glyph = "layout-columns",
					variant = if viewMode == "split" then "primary" else "ghost",
					onClick = function()
						viewMode = "split"
						renderUI()
					end,
				}),
				ui.button({
					key = "mode_preview",
					text = "仅预览",
					glyph = "eye",
					variant = if viewMode == "preview" then "primary" else "ghost",
					onClick = function()
						flushSave(false)
						viewMode = "preview"
						renderUI()
					end,
				}),
				ui.button({
					key = "mode_tasks",
					text = string.format("待办 (%d)", #doc.todos),
					glyph = "checklist",
					variant = if viewMode == "tasks" then "primary" else "ghost",
					onClick = function()
						flushSave(true)
						viewMode = "tasks"
						renderUI()
					end,
				}),
				ui.button({
					key = "btn_refresh",
					glyph = "refresh",
					variant = "ghost",
					onClick = function()
						flushSave(false)
						statusMessage = "已从磁盘刷新"
						reloadFromDisk(true)
						renderUI()
					end,
				}),
				ui.button({
					key = "btn_open_editor",
					glyph = "external-link",
					variant = "ghost",
					onClick = function()
						openInEditor()
					end,
				}),
			}),

			ui.separator({}),

			-- Main content area
			bodyNode,

			ui.separator({}),

			-- Footer: Live auto-save status & stats
			ui.row({ align = "center", gap = 10 }, {
				ui.label({
					text = "● " .. saveStateText,
					fontSize = 11,
					fontWeight = "bold",
					color = saveStateColor,
				}),
				ui.label({
					text = pathText,
					fontSize = 11,
					color = "on_surface_variant",
					flexGrow = 1,
				}),
				ui.label({
					text = statsText,
					fontSize = 11,
					color = "on_surface_variant",
				}),
			}),
		})
	)
end

function update()
	if not isPanelOpen then
		return
	end

	if isDirty then
		idleTicks += 1
		dirtyTicks += 1
		-- Auto-save after ~500ms pause (2 ticks * 250ms) or at least every ~2s (8 ticks)
		if idleTicks >= 2 or dirtyTicks >= 8 then
			flushSave(false)
			renderUI()
		end
	else
		pollTicks += 1
		-- Periodically check external disk edits (e.g., Emacs/Neovim) every ~2s
		if pollTicks >= 8 then
			pollTicks = 0
			local mtime = readFileMtime(getFilePath())
			if mtime and lastKnownMtime and mtime ~= lastKnownMtime then
				reloadFromDisk(true)
				renderUI()
			end
		end
	end
end

function onOpen(_context)
	isPanelOpen = true
	captureKind = getDefaultCapture()
	statusMessage = ""
	previewFormatOverride = nil
	reloadFromDisk(true)
	if currentDoc and not currentDoc.exists then
		Store.ensureParentDir(currentDoc.path)
	end
	noctalia.setUpdateInterval(250)
	renderUI()
end

function onClose()
	flushSave(true)
	isPanelOpen = false
	noctalia.setUpdateInterval(5000)
end

function onConfigChanged()
	flushSave(true)
	previewFormatOverride = nil
	reloadFromDisk(true)
	renderUI()
end
