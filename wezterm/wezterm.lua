-- ============================================================================
-- WezTerm 个人配置
-- 仓库维护路径: wezterm/wezterm.lua
-- 部署目标路径: ~/.wezterm.lua（Windows 为 %USERPROFILE%\.wezterm.lua）
-- 说明: 以本机原有 .wezterm.lua 为基础整理，去掉 UTF-8 BOM 并补全逐项注释
-- ============================================================================

local wezterm = require 'wezterm'
-- 使用 config_builder 构建配置：跨 WezTerm 版本兼容，避免 API 变更直接报错
local config = wezterm.config_builder()

-- ── 1. 渲染与显卡选择（跨平台） ─────────────────────────────────────
-- 通过 WebGpu 前端使用 GPU 硬件加速。需要注意：并非所有 (backend, GPU) 组合的
-- 窗口透明效果都正常——Windows 下 Dx12 + WebGpu 的 window_background_opacity
-- 存在上游缺陷（背景可能变黑或完全不透明），因此把 Dx12 排在 Vulkan / Gl 之后。
local gpus = {}
if wezterm.gui and wezterm.gui.enumerate_gpus then
  local ok, list = pcall(wezterm.gui.enumerate_gpus)
  if ok and type(list) == 'table' then
    gpus = list
  end
end

-- 设备类型优先级：独显 > 核显 > 虚拟 GPU > 其他；Cpu 为软件光栅化，直接排除
local device_score = {
  DiscreteGpu = 4,
  IntegratedGpu = 3,
  VirtualGpu = 2,
  Other = 1, -- Gl/OpenGL 后端常把真实显卡标记为 Other
}

-- 后端优先级按目标平台区分（wezterm.target_triple 自动适配各平台）：
--   macOS : Metal（原生）> Vulkan > Gl > Dx12
--   Windows: Vulkan（透明正常）> Gl（透明正常）> Dx12（WebGpu 下透明有缺陷）
--   Linux 等: Vulkan > Gl > Dx12 > Metal
local backend_score
local triple = wezterm.target_triple or ''
if triple:find('darwin', 1, true) or triple:find('apple', 1, true) then
  backend_score = { Metal = 4, Vulkan = 3, Gl = 2, Dx12 = 1 }
elseif triple:find('windows', 1, true) then
  backend_score = { Vulkan = 4, Gl = 3, Dx12 = 1 }
else
  backend_score = { Vulkan = 4, Gl = 3, Dx12 = 1, Metal = 1 }
end

-- 综合打分 = 后端分 * 10 + 设备分：优先保证透明与渲染稳定的后端，再优先独显
local best_gpu, best_score = nil, -1
for _, gpu in ipairs(gpus) do
  local ds = device_score[gpu.device_type] or 0
  local bs = backend_score[gpu.backend] or 0
  if ds > 0 and bs > 0 then
    local score = bs * 10 + ds
    if score > best_score then
      best_gpu, best_score = gpu, score
    end
  end
end

if best_gpu then
  config.front_end = 'WebGpu'
  config.webgpu_preferred_adapter = best_gpu
  -- 双显卡环境下声明偏好高性能独显（与显式 adapter 配合，避免误落核显）
  config.webgpu_power_preference = 'HighPerformance'
else
  -- 枚举不到可用 GPU（远程桌面/虚拟机/纯软件环境）时退回 OpenGL，避免 WebGpu 初始化失败
  config.front_end = 'OpenGL'
end

-- ── 2. 字体 ────────────────────────────────────────────────────────
-- 字体家族名跨平台适配：
--   Linux/macOS: JetBrainsMono Nerd Font
--   Windows    : JetBrainsMono NF（WezTerm 内部会归一化为 JetBrainsMono Nerd Font 别名）
local is_windows = wezterm.target_triple:find('windows', 1, true) ~= nil
local font_family = is_windows and 'JetBrainsMono NF' or 'JetBrainsMono Nerd Font'

-- 字重适配：Windows 本机只安装了 Light/Medium/Bold，缺少 Regular，
-- 请求默认 Regular 会触发“Unable to load a font”回退警告；这里显式使用最接近的 Medium。
-- Linux 等平台保持默认 Regular（如本机也未安装 Regular，可改为 Medium/Light）。
local font_weight = is_windows and 'Medium' or 'Regular'

-- 使用 font_with_fallback 保留字形回退能力，保证 Nerd Font 图标与分隔符正常显示
config.font = wezterm.font_with_fallback({
  font_family,
}, { weight = font_weight })
-- 字号（单位 pt）
config.font_size = 12.0

-- ── 3. 窗口外观 ────────────────────────────────────────────────────
-- 整窗背景不透明度：0.8 = 80% 不透明（0 全透明，1 完全不透明）
-- 注意：1) Windows 需在“设置 → 个性化 → 颜色”中开启“透明效果”；
--       2) WebGpu 后端请使用 Vulkan/Gl，Dx12 下该选项存在上游失效问题；
--       3) 修改 GPU 适配器/前端后需完全退出并重启 WezTerm 才生效
config.window_background_opacity = 0.8

-- 窗口装饰：RESIZE = 隐藏系统标题栏，仅保留可拖拽调整大小的边框（跨平台通用）
-- 注意：不要改成 NONE，否则窗口无法正常缩放/最小化；隐藏标题栏后可通过标签栏拖动窗口
--      （Windows 下也可按住 Ctrl+Shift 拖动窗口任意位置移动）
config.window_decorations = 'RESIZE'

-- ── 4. 背景图片 ────────────────────────────────────────────────────
-- 使用家目录下的 Pictures/wallpaper.jpg 作为终端背景图
-- wezterm.home_dir 在 Windows 下对应用户目录（%USERPROFILE%），避免硬编码用户名
-- 注意：Windows 路径不区分大小写，pictures/Pictures 均可；Linux 下需保持真实大小写
config.background = {
  {
    source = {
      File = {
        path = wezterm.home_dir .. '/Pictures/wallpaper.jpg',
      },
    },
    -- 图片图层自身的不透明度（0.0~1.0）：控制壁纸显现强度，
    -- 会与 window_background_opacity 叠加生效（调透明时建议同时观察两者）
    opacity = 0.05,
  },
}

return config
