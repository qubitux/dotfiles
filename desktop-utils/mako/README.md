# mako

Wayland 轻量级桌面消息通知守护进程，用于接收并展示应用与系统发送的桌面通知（如 `notify-send`、U 盘挂载提示、聊天消息等）。

## 作用与特性

- **视觉与布局**：停靠在屏幕右上角（`top-right`）、位于 `overlay` 层，宽 `380px`、圆角 `12px`，最多同屏展示 `5` 条通知。
- **通知行为**：默认超时 `5000ms`，按时间倒序排列（最新在前）、按应用名分组，支持 Pango 富文本标记、应用图标（最大 `48px`）与点击交互。
- **会话托管**：提供 `systemd --user` 服务，随 Wayland 图形会话自动拉起并在异常退出时自动重启。

## 文件说明

| 文件 | 说明 |
| :--- | :--- |
| `config` | 通知外观、位置、字体与超时行为配置 |
| `mako.service` | `systemd --user` 用户服务单元 |

## 部署目标

- `config` → `~/.config/mako/config`（symlink）
- `mako.service` → `~/.config/systemd/user/mako.service`（symlink）

## 常用命令

```bash
# 启用并启动通知守护进程
systemctl --user enable --now mako.service

# 重载配置 / 发送测试通知
makoctl reload
notify-send "Mako" "测试通知消息"

# 关闭所有当前通知
makoctl dismiss --all
```
