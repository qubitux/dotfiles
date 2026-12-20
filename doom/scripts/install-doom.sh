#!/usr/bin/env bash
# =============================================================================
# Doom Emacs 一键安装与个人配置部署脚本
#
# 功能：
#   1. 检查基础依赖（git / emacs）及可能冲突的旧 ~/.emacs.d 目录
#   2. 自动从 GitHub 拉取 Doom Emacs 框架至 ~/.config/emacs（支持幂等重复运行）
#   3. 智能判断并将个人配置（qubitux/MyEmacs 的 doom 分支）放置到 ~/.config/doom
#   4. 自动执行 doom install --no-config / doom sync 完成插件构建
#
# 用法：
#   ./install-doom.sh [选项]
#   选项：
#     --copy       当从非默认路径的本地仓库运行时，复制而非软链接到 ~/.config/doom
#     --no-sync    仅拉取框架与放置配置，跳过 doom install / doom sync
#     --dry-run    仅打印将执行的操作，不修改任何文件（适合演练测试）
#     -h, --help   显示帮助信息
# =============================================================================

set -euo pipefail

# -----------------------------
# 默认配置（可通过环境变量覆盖）
# -----------------------------
DOOM_FRAMEWORK_REPO="${DOOM_FRAMEWORK_REPO:-https://github.com/doomemacs/doomemacs.git}"
USER_CONFIG_SSH_REPO="${USER_CONFIG_SSH_REPO:-git@github.com:qubitux/MyEmacs.git}"
USER_CONFIG_HTTPS_REPO="${USER_CONFIG_HTTPS_REPO:-https://github.com/qubitux/MyEmacs.git}"
USER_CONFIG_BRANCH="${USER_CONFIG_BRANCH:-doom}"

XDG_CONFIG_HOME="${XDG_CONFIG_HOME:-$HOME/.config}"
DOOM_EMACS_DIR="${DOOM_EMACS_DIR:-$XDG_CONFIG_HOME/emacs}"
DOOM_CONFIG_DIR="${DOOMDIR:-$XDG_CONFIG_HOME/doom}"

MODE_COPY=0
SKIP_SYNC=0
DRY_RUN=0
TIMESTAMP="$(date +%Y%m%d_%H%M%S)"

# -----------------------------
# 日志与辅助函数
# -----------------------------
info()    { printf '\033[1;34m[INFO]\033[0m %s\n' "$*"; }
ok()      { printf '\033[1;32m[ OK ]\033[0m %s\n' "$*"; }
warn()    { printf '\033[1;33m[WARN]\033[0m %s\n' "$*"; }
err()     { printf '\033[1;31m[ERR ]\033[0m %s\n' "$*" >&2; }

run_cmd() {
  if [[ "$DRY_RUN" -eq 1 ]]; then
    printf '\033[0;36m[DRY-RUN]\033[0m %s\n' "$*"
  else
    "$@"
  fi
}

realpath_safe() {
  local target="$1"
  if command -v realpath >/dev/null 2>&1; then
    realpath -m "$target" 2>/dev/null || readlink -f "$target" 2>/dev/null || echo "$target"
  else
    readlink -f "$target" 2>/dev/null || echo "$target"
  fi
}

usage() {
  sed -n '2,20p' "$0" | sed 's/^# \{0,1\}//'
}

# -----------------------------
# 解析命令行参数
# -----------------------------
while [[ $# -gt 0 ]]; do
  case "$1" in
    --copy)    MODE_COPY=1 ;;
    --no-sync) SKIP_SYNC=1 ;;
    --dry-run) DRY_RUN=1 ;;
    -h|--help) usage; exit 0 ;;
    *)
      err "未知参数: $1"
      usage
      exit 1
      ;;
  esac
  shift
done

# -----------------------------
# 1. 环境与依赖检查
# -----------------------------
check_dependencies() {
  info "检查运行环境依赖..."
  local missing=0
  for cmd in git emacs; do
    if ! command -v "$cmd" >/dev/null 2>&1; then
      err "未找到必需命令: $cmd，请先安装后重试。"
      missing=1
    fi
  done
  [[ "$missing" -eq 1 ]] && exit 1

  local emacs_ver
  emacs_ver="$(emacs --version | head -n 1)"
  ok "检测到 Emacs: $emacs_ver"

  for opt_cmd in rg fd; do
    if ! command -v "$opt_cmd" >/dev/null 2>&1; then
      warn "未检测到推荐工具 '$opt_cmd'（Doom 搜索/文件查找依赖它，建议安装）"
    fi
  done
}

# -----------------------------
# 2. 检查冲突的 ~/.emacs.d 目录
# -----------------------------
handle_legacy_emacs_d() {
  local legacy_dir="$HOME/.emacs.d"
  if [[ -e "$legacy_dir" || -L "$legacy_dir" ]]; then
    local real_legacy real_doom
    real_legacy="$(realpath_safe "$legacy_dir")"
    real_doom="$(realpath_safe "$DOOM_EMACS_DIR")"
    if [[ "$real_legacy" == "$real_doom" ]]; then
      ok "$legacy_dir 已指向 $DOOM_EMACS_DIR，无冲突。"
    else
      local backup_dir="${legacy_dir}.bak.${TIMESTAMP}"
      warn "检测到旧目录 $legacy_dir（Emacs 启动时会优先加载它并忽略 $DOOM_EMACS_DIR）"
      info "正在备份 $legacy_dir -> $backup_dir"
      run_cmd mv "$legacy_dir" "$backup_dir"
      ok "旧目录已安全备份至 $backup_dir"
    fi
  fi
}

# -----------------------------
# 3. 拉取 Doom Emacs 框架至 ~/.config/emacs
# -----------------------------
install_doom_framework() {
  info "检查 Doom Emacs 框架目录: $DOOM_EMACS_DIR"
  run_cmd mkdir -p "$(dirname "$DOOM_EMACS_DIR")"

  if [[ -d "$DOOM_EMACS_DIR/.git" && -x "$DOOM_EMACS_DIR/bin/doom" ]]; then
    ok "Doom Emacs 框架已存在于 $DOOM_EMACS_DIR，跳过克隆。"
    return 0
  fi

  if [[ -e "$DOOM_EMACS_DIR" || -L "$DOOM_EMACS_DIR" ]]; then
    local backup_dir="${DOOM_EMACS_DIR}.bak.${TIMESTAMP}"
    warn "$DOOM_EMACS_DIR 已存在但不是完整的 Doom Emacs 仓库，先备份至 $backup_dir"
    run_cmd mv "$DOOM_EMACS_DIR" "$backup_dir"
  fi

  info "正在从 GitHub 拉取 Doom Emacs 框架..."
  run_cmd git clone --depth 1 "$DOOM_FRAMEWORK_REPO" "$DOOM_EMACS_DIR"
  ok "Doom Emacs 框架拉取完成: $DOOM_EMACS_DIR"
}

# -----------------------------
# 4. 判断并放置个人配置至 ~/.config/doom
# -----------------------------
is_user_doom_config_dir() {
  local dir="$1"
  [[ -f "$dir/init.el" && -f "$dir/packages.el" && -f "$dir/config.el" && -d "$dir/lisp" ]]
}

clone_user_config() {
  local dest="$1"
  info "正在拉取个人 Doom 配置（分支: $USER_CONFIG_BRANCH）至 $dest..."
  if [[ "$DRY_RUN" -eq 1 ]]; then
    run_cmd git clone -b "$USER_CONFIG_BRANCH" --single-branch "$USER_CONFIG_SSH_REPO" "$dest"
    return 0
  fi

  # 优先尝试 SSH，若新机器尚未配置 SSH Key 则自动回退 HTTPS
  if git clone -b "$USER_CONFIG_BRANCH" --single-branch "$USER_CONFIG_SSH_REPO" "$dest" 2>/dev/null; then
    ok "已通过 SSH 拉取配置到 $dest"
  else
    warn "SSH 拉取失败（可能未配置 SSH Key），自动回退至 HTTPS..."
    rm -rf "$dest"
    git clone -b "$USER_CONFIG_BRANCH" --single-branch "$USER_CONFIG_HTTPS_REPO" "$dest"
    ok "已通过 HTTPS 拉取配置到 $dest"
  fi
}

deploy_user_config() {
  info "检查个人 Doom 配置目录: $DOOM_CONFIG_DIR"
  run_cmd mkdir -p "$(dirname "$DOOM_CONFIG_DIR")"

  # 判断脚本自身是否位于已克隆的个人 Doom 配置仓库内
  local script_path script_dir local_repo_dir=""
  script_path="$(realpath_safe "${BASH_SOURCE[0]}")"
  script_dir="$(dirname "$script_path")"
  if is_user_doom_config_dir "$script_dir"; then
    local_repo_dir="$script_dir"
  elif is_user_doom_config_dir "$(dirname "$script_dir")"; then
    local_repo_dir="$(dirname "$script_dir")"
  fi

  local real_target
  real_target="$(realpath_safe "$DOOM_CONFIG_DIR")"

  # 情况 A：脚本就在默认配置目录 ~/.config/doom 内运行
  if [[ -n "$local_repo_dir" && "$(realpath_safe "$local_repo_dir")" == "$real_target" ]]; then
    ok "个人 Doom 配置已在默认目录 $DOOM_CONFIG_DIR 中，无需移动。"
    return 0
  fi

  # 情况 B：默认目录 ~/.config/doom 已存在且就是你的配置仓库
  if is_user_doom_config_dir "$DOOM_CONFIG_DIR" && [[ -d "$DOOM_CONFIG_DIR/.git" ]]; then
    local cur_branch
    cur_branch="$(git -C "$DOOM_CONFIG_DIR" rev-parse --abbrev-ref HEAD 2>/dev/null || true)"
    if [[ "$cur_branch" == "$USER_CONFIG_BRANCH" ]]; then
      ok "默认目录 $DOOM_CONFIG_DIR 已是 '$USER_CONFIG_BRANCH' 分支配置仓库，保留现有配置。"
      return 0
    fi
  fi

  # 若默认目录已存在其它内容（例如 Doom 默认模板），先安全备份
  if [[ -e "$DOOM_CONFIG_DIR" || -L "$DOOM_CONFIG_DIR" ]]; then
    local backup_dir="${DOOM_CONFIG_DIR}.bak.${TIMESTAMP}"
    warn "检测到已有目录 $DOOM_CONFIG_DIR，自动备份至 $backup_dir"
    run_cmd mv "$DOOM_CONFIG_DIR" "$backup_dir"
  fi

  # 情况 C：从本地其它路径的仓库运行脚本 -> 软链接或复制到默认目录
  if [[ -n "$local_repo_dir" ]]; then
    if [[ "$MODE_COPY" -eq 1 ]]; then
      info "正在将本地配置从 $local_repo_dir 复制到 $DOOM_CONFIG_DIR..."
      run_cmd cp -a "$local_repo_dir" "$DOOM_CONFIG_DIR"
      ok "配置已复制到 $DOOM_CONFIG_DIR"
    else
      info "正在创建软链接: $DOOM_CONFIG_DIR -> $local_repo_dir"
      run_cmd ln -s "$local_repo_dir" "$DOOM_CONFIG_DIR"
      ok "已软链接 $DOOM_CONFIG_DIR -> $local_repo_dir"
    fi
  else
    # 情况 D：独立运行脚本 -> 直接从 GitHub 拉取 doom 分支到默认目录
    clone_user_config "$DOOM_CONFIG_DIR"
  fi
}

# -----------------------------
# 5. 安装 / 同步 Doom Emacs
# -----------------------------
sync_doom() {
  if [[ "$SKIP_SYNC" -eq 1 ]]; then
    warn "已指定 --no-sync，跳过 doom install / sync。"
    return 0
  fi

  local doom_bin="$DOOM_EMACS_DIR/bin/doom"
  if [[ "$DRY_RUN" -eq 0 && ! -x "$doom_bin" ]]; then
    err "未找到可执行文件: $doom_bin"
    exit 1
  fi

  if [[ ! -d "$DOOM_EMACS_DIR/.local/straight" ]]; then
    info "首次安装 Doom Emacs（保留个人配置 --no-config）..."
    run_cmd "$doom_bin" install --no-config --no-fonts --force
  fi

  info "正在运行 doom sync 同步模块与第三方插件..."
  run_cmd "$doom_bin" sync
  ok "Doom Emacs 同步完成！"
}

# -----------------------------
# 6. 收尾检查与使用提示
# -----------------------------
post_install_notes() {
  echo ""
  ok "================ 部署完成 ================"
  info "Doom 框架目录 : $DOOM_EMACS_DIR"
  info "个人配置目录  : $DOOM_CONFIG_DIR"

  if [[ ! -f "$DOOM_CONFIG_DIR/lisp/org/calfw-secrets.el" && -f "$DOOM_CONFIG_DIR/lisp/org/calfw-secrets.el.example" ]]; then
    warn "未检测到 Google Calendar 密钥文件，如需日历同步请手动复制并填写："
    echo "  cp \"$DOOM_CONFIG_DIR/lisp/org/calfw-secrets.el.example\" \"$DOOM_CONFIG_DIR/lisp/org/calfw-secrets.el\""
    echo "  chmod 600 \"$DOOM_CONFIG_DIR/lisp/org/calfw-secrets.el\""
  fi

  if ! command -v doom >/dev/null 2>&1; then
    warn "建议将 Doom CLI 加入 shell PATH（例如写入 ~/.zshrc 或 ~/.bashrc）："
    echo "  export PATH=\"$DOOM_EMACS_DIR/bin:\$PATH\""
  fi

  info "首次在图形界面启动后，若图标显示为方框，可在 Emacs 中执行: M-x nerd-icons-install-fonts"
}

# -----------------------------
# 主流程
# -----------------------------
main() {
  check_dependencies
  handle_legacy_emacs_d
  install_doom_framework
  deploy_user_config
  sync_doom
  post_install_notes
}

main "$@"
