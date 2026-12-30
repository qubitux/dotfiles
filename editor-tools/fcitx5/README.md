# fcitx5

Fcitx5 输入法框架配置模块，负责中/日多语言输入法方案、双拼与拼音行为选项、快捷键以及桌面会话环境变量。

## 作用与特性

- **输入法组与方案（`profile`）**：默认美式键盘布局（`us`），默认输入法为自然码双拼（`shuangpin`），完整序列包含：
  1. `keyboard-us`（英文键盘）
  2. `shuangpin`（双拼，默认自然码）
  3. `mozc`（日语输入法）
  4. `zrm`（自然码码表）
  5. `rime`（中州韵输入法引擎）
- **拼音与双拼行为（`conf/pinyin.conf`）**：开启 `PreeditMode="Commit preview"`（提交预览预编辑）、`PartialFinal=True`（部分韵母模糊匹配）以及 URL/邮箱快捷短语正则触发。
- **全局热键与通知**：禁用单独修饰键临时切换（`AltTriggerKeys=`），屏蔽 KDE Wayland 诊断提示（`wayland-diagnose-kde`）。
- **会话环境变量（`environment.d/fcitx5.conf`）**：通过 `systemd` 用户环境注入 `INPUT_METHOD`、`GTK_IM_MODULE`、`QT_IM_MODULE` 与 `XMODIFIERS`。
- **缓存与词库隔离**：按单文件软链部署，不包含运行时自动生成的 `conf/cached_layouts` 以及 `~/.local/share/fcitx5/` 下的个人词库与 Rime 编译产物。

## 文件说明

| 路径 | 说明 |
| :--- | :--- |
| `config` | Fcitx5 全局快捷键与基础行为配置 |
| `profile` | 输入法分组、顺序与默认输入法配置 |
| `conf/pinyin.conf` | 拼音/双拼预编辑模式、模糊音与快捷短语配置 |
| `conf/chttrans.conf` | OpenCC 简繁转换配置 |
| `conf/punctuation.conf` | 中英文标点映射配置 |
| `conf/notifications.conf` | 已隐藏的 Fcitx5 通知项 |
| `environment.d/fcitx5.conf` | `systemd --user` 输入法环境变量配置 |

## 部署目标

- `config`、`profile`、`conf/*.conf` → `~/.config/fcitx5/*`（单文件 symlink）
- `environment.d/fcitx5.conf` → `~/.config/environment.d/fcitx5.conf`（symlink）

## 依赖与常用命令

```bash
# Arch Linux 配套组件
sudo pacman -S --needed fcitx5 fcitx5-chinese-addons fcitx5-mozc fcitx5-rime fcitx5-gtk fcitx5-qt fcitx5-configtool

# 修改配置后热重载（或重启守护进程）
fcitx5-remote -r
fcitx5 -d --replace
```
