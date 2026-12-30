--!nonstrict
-- Bar widget for local/org-todo: shows active TODO count and toggles the panel.

local Store = require("./store.luau")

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

local function getRefreshMs(): number
	local sec = noctalia.getConfig("refresh_interval")
	if type(sec) == "number" and sec >= 2 then
		return sec * 1000
	end
	return 5000
end

local function refreshWidget()
	local doc = Store.load(getFilePath(), getFormatPref())
	local openCount = #doc.todos
	local ideaCount = #doc.ideas

	barWidget.setGlyph("checklist")
	if openCount > 0 then
		barWidget.setText(tostring(openCount))
	else
		barWidget.setText("")
	end

	local tipLines = {
		string.format("TODO: %d  |  灵感: %d  (%s)", openCount, ideaCount, doc.format:upper()),
	}
	local limit = math.min(openCount, 5)
	for i = 1, limit do
		table.insert(tipLines, "  • " .. doc.todos[i].text)
	end
	if openCount > 5 then
		table.insert(tipLines, string.format("  ... 还有 %d 项", openCount - 5))
	end
	table.insert(tipLines, "左键打开面板 · 右键立即刷新")
	barWidget.setTooltip(table.concat(tipLines, "\n"))
end

function update()
	refreshWidget()
end

function onConfigChanged()
	noctalia.setUpdateInterval(getRefreshMs())
	refreshWidget()
end

function onClick()
	noctalia.togglePanel("local/org-todo:main")
end

function onRightClick()
	refreshWidget()
end

-- Noctalia 在加载脚本时执行顶层代码，不再单独调用 onInit()
noctalia.setUpdateInterval(getRefreshMs())
refreshWidget()
