# swayidle

Wayland 空闲状态管理模块，用于在长时间无键鼠操作或系统休眠前自动执行息屏与锁屏策略。

## 作用与特性

- **自动息屏**：空闲 `600s`（10 分钟）后关闭显示器，恢复活动时自动点亮（当前配置使用 `niri msg action power-off-monitors / power-on-monitors`）。
- **自动锁屏**：空闲 `1800s`（30 分钟）后调用 `swaylock -f` 锁定屏幕。
- **休眠前锁屏**：在系统挂起/休眠（`before-sleep`）前强制锁屏，搭配 `-w` 参数等待锁屏就绪后再进入睡眠。

## 文件说明

| 文件 | 说明 |
| :--- | :--- |
| `config` | 空闲超时与休眠前锁屏规则配置 |
| `swayidle.service` | `systemd --user` 用户服务单元（执行 `swayidle -w`） |

## 部署目标

- `config` → `~/.config/swayidle/config`（symlink）
- `swayidle.service` → `~/.config/systemd/user/swayidle.service`（symlink）

## 常用命令

```bash
# 启用并启动空闲管理服务
systemctl --user enable --now swayidle.service

# 修改超时策略后重启生效
systemctl --user restart swayidle.service
```
