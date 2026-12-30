# udiskie

可移动存储设备（U 盘、移动硬盘等）自动挂载守护进程模块，负责在插入外部磁盘时自动挂载并发送桌面通知。

## 作用与特性

- **插拔自动挂载**：开启 `automount: true`，插入可移动磁盘后自动通过 UDisks2 挂载。
- **桌面通知联动**：开启 `notify: true`，挂载/卸载状态通过 `mako` 展示桌面通知。
- **无冗余托盘图标**：关闭内置托盘（`tray: false` / `--no-tray`），由状态栏的 USB 模块统一展示与安全弹出，点击打开时调用 `xdg-open`。

## 文件说明

| 文件 | 说明 |
| :--- | :--- |
| `config.yml` | 自动挂载、通知与默认文件管理器配置 |
| `udiskie.service` | `systemd --user` 用户服务单元 |

## 部署目标

- `config.yml` → `~/.config/udiskie/config.yml`（symlink）
- `udiskie.service` → `~/.config/systemd/user/udiskie.service`（symlink）

## 常用命令

```bash
# 启用并启动自动挂载服务
systemctl --user enable --now udiskie.service

# 手动安全卸载指定挂载点
udiskie-umount /run/media/$USER/<label>
```
