# swaybg

Wayland 静态桌面壁纸守护进程模块，用于在图形会话启动后渲染桌面背景图片。

## 作用与特性

- **自动加载壁纸**：默认读取 `~/Pictures/wallpaper.jpg`，以 `--mode fill`（等比填满屏幕）方式显示。
- **轻量常驻**：通过 `systemd --user` 随 `graphical-session.target` 自动启动，异常退出时自动重启，兼容 Niri、Hyprland 等支持 `wlr-layer-shell` 的合成器。

## 文件说明

| 文件 | 说明 |
| :--- | :--- |
| `swaybg.service` | `systemd --user` 壁纸服务单元 |

## 部署目标

- `swaybg.service` → `~/.config/systemd/user/swaybg.service`（symlink）

## 常用命令

```bash
# 启用并启动壁纸服务
systemctl --user enable --now swaybg.service

# 替换 ~/Pictures/wallpaper.jpg 后刷新壁纸
systemctl --user restart swaybg.service
```
