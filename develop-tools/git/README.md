# git

Git 分布式版本控制全局基础配置模块，统一跨机器的提交身份、默认分支并预留本机私密覆盖入口。

## 作用与特性

- **基础设置**：配置默认提交用户名/邮箱，将 `init.defaultBranch` 设为 `main`。
- **本机私密隔离**：通过 `[include] path = ~/.gitconfig.local` 加载本机专属设置（如 HTTP 代理、工作邮箱、SSH 签名或凭据助手），避免敏感或机器相关配置进入公开仓库。

## 文件说明

| 文件 | 说明 |
| :--- | :--- |
| `gitconfig` | Git 全局主配置 |
| `gitconfig.local.example` | `~/.gitconfig.local` 本机覆盖配置参考模板 |

## 部署目标

- `gitconfig` → `~/.gitconfig`（symlink）
- 本机按需复制 `gitconfig.local.example` 为 `~/.gitconfig.local`（不纳入 Git 追踪）
