# gammastep

Wayland 护眼色温调节模块，用于按日出日落时间自动平滑切换屏幕色温（白天标准白光，夜间暖色护眼），同时作为 Waybar / Quickshell 昼夜主题自动切换的日照时段参考。

## 作用与特性

- **自动色温与亮度微调**：白天 `6500K`（亮度 `1.0`）、夜间 `4200K`（亮度 `0.95`），开启平滑过渡（`fade=1`）。
- **无定位服务依赖**：采用 `location-provider=manual` 手动经纬度（默认上海 `31.23, 121.47`），无需安装 `geoclue2`。
- **Wayland 原生后端**：使用 `adjustment-method=wayland`（`wlr-gamma-control` 协议），兼容 Niri、Hyprland 等合成器。

## 文件说明

| 文件 | 说明 |
| :--- | :--- |
| `config.ini` | 色温、亮度、过渡与经纬度主配置 |
| `gammastep.service` | `systemd --user` 用户服务（随 `graphical-session.target` 自动启动） |

## 部署目标

- `config.ini` → `~/.config/gammastep/config.ini`（symlink）
- `gammastep.service` → `~/.config/systemd/user/gammastep.service`（symlink）

## 常用命令

```bash
# 启用并启动服务
systemctl --user enable --now gammastep.service

# 查看当前日照周期与色温状态
gammastep -p
```
