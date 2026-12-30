# scripts

仓库运维与窗口管理器依赖管理工具集，用于管理 `git subtree` 子仓库同步以及检查/维护 Hyprland 与 Niri 的系统依赖。

## 作用与特性

- **WM 依赖管理（`wm-deps` + `wm-deps.json`）**：按“共同依赖 / Hyprland 独有 / Niri 独有”分组检测已安装与缺失组件，支持查看依赖树、前置条件与官方文档，扫描配置文件发现未登记命令，并生成 Arch / Debian / Fedora / NixOS 分组安装命令。
- **Subtree 子仓库同步（`subtree.sh`）**：统一封装 `niri`、`nvim`、`doom`、`emacs` 四个 `git subtree` 子仓库的 `list`、`pull`、`push` 与 `add` 操作。

## 文件说明

| 文件 | 说明 |
| :--- | :--- |
| `wm-deps` | Hyprland & Niri 依赖管理 CLI（Python） |
| `wm-deps.json` | 窗口管理器依赖清单与各发行版包名映射 |
| `subtree.sh` | `git subtree` 子仓库批量拉取/推送封装脚本 |

## 常用命令

```bash
# 查看 Hyprland & Niri 依赖安装状态
./scripts/wm-deps list

# 查看某个依赖的前置条件与底层依赖树
./scripts/wm-deps deps quickshell

# 列出并同步所有 git subtree 子仓库
./scripts/subtree.sh list
./scripts/subtree.sh pull all
```
