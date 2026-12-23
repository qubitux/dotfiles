#!/usr/bin/env bash
# apply.sh — 通过软链接将本仓库配置应用到 $HOME（零外部依赖，修改即生效）
set -euo pipefail

REPO_ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
DRY_RUN=0
TIMESTAMP="$(date +%Y%m%d_%H%M%S)"

# 配置映射表："模块名|仓库内路径|目标路径(相对于 $HOME)"
# 新增配置只需在此追加一行
LINKS=(
  "git|git/gitconfig|.gitconfig"
  "zsh|zsh/zshrc|.zshrc"
  "zsh|zsh/starship.toml|.config/starship.toml"
  "zsh|zsh/sheldon.toml|.config/sheldon/plugins.toml"
  "tmux|tmux/tmux.conf|.config/tmux/tmux.conf"
  "lazygit|lazygit/config.yml|.config/lazygit/config.yml"
  "nvim|nvim|.config/nvim"
  "doom|doom|.config/doom"
  "emacs|emacs/init.el|.emacs.d/init.el"
  "emacs|emacs/lisp|.emacs.d/lisp"
  "emacs|emacs/snippets|.emacs.d/snippets"
  "kitty|kitty/kitty.conf|.config/kitty/kitty.conf"
  "kitty|kitty/Gruvbox Dark Soft.conf|.config/kitty/Gruvbox Dark Soft.conf"
  "niri|niri/niri/config.kdl|.config/niri/config.kdl"
  "niri|niri/niri/dms|.config/niri/dms"
  "hypr|hypr/hyprland.conf|.config/hypr/hyprland.conf"
  "waybar|waybar/config|.config/waybar/config"
  "waybar|waybar/config-autohide.json|.config/waybar/config-autohide.json"
  "waybar|waybar/style.css|.config/waybar/style.css"
  "waybar|waybar/menus|.config/waybar/menus"
  "waybar|waybar/calendar|.config/waybar/calendar"
  "waybar|waybar/themes|.config/waybar/themes"
  "waybar|waybar/scripts|.config/waybar/scripts"
  "rofi|waybar/rofi/config.rasi|.config/rofi/config.rasi"
  "rofi|waybar/rofi/launcher.rasi|.config/rofi/launcher.rasi"
  "rofi|waybar/rofi/scripts|.config/rofi/scripts"
  "fuzzel|waybar/fuzzel/fuzzel.ini|.config/fuzzel/fuzzel.ini"
  "mako|mako/config|.config/mako/config"
  "swayidle|swayidle/config|.config/swayidle/config"
  "swaylock|swaylock/config|.config/swaylock/config"
  "udiskie|udiskie/config.yml|.config/udiskie/config.yml"
  "gammastep|gammastep/config.ini|.config/gammastep/config.ini"
  "systemd|gammastep/gammastep.service|.config/systemd/user/gammastep.service"
  "systemd|mako/mako.service|.config/systemd/user/mako.service"
  "systemd|swaybg/swaybg.service|.config/systemd/user/swaybg.service"
  "systemd|swayidle/swayidle.service|.config/systemd/user/swayidle.service"
  "systemd|udiskie/udiskie.service|.config/systemd/user/udiskie.service"
  "systemd|waybar/services/waybar-theme.service|.config/systemd/user/waybar-theme.service"
  "systemd|waybar/services/waybar-theme.timer|.config/systemd/user/waybar-theme.timer"
  "systemd|waybar/services/waybar-autohide-restore.service|.config/systemd/user/waybar-autohide-restore.service"
  "systemd|waybar/services/waybar-calendar-daemon.service|.config/systemd/user/waybar-calendar-daemon.service"
)

# 常用分组（waybar 自动包含配套的 rofi 与 fuzzel；all 默认启用 doom，不含冲突的 emacs 与可选的 systemd）
WAYBAR_MODULES=(waybar rofi fuzzel)
CLI_MODULES=(git zsh tmux lazygit nvim doom)
ALL_MODULES=(git zsh tmux lazygit nvim doom kitty niri hypr waybar rofi fuzzel mako swayidle swaylock udiskie gammastep)

usage() {
  cat <<'EOF'
用法:
  ./apply.sh [选项] <模块... | cli | all>   应用指定配置（创建软链接，已有文件自动备份）
  ./apply.sh [选项] unlink <模块... | all>  取消软链接（仅移除指向本仓库的软链）
  ./apply.sh status [模块...]               查看当前链接状态
  ./apply.sh list                           列出所有模块与映射路径

选项:
  -n, --dry-run   仅预览操作，不修改任何文件
  -h, --help      显示帮助

示例:
  ./apply.sh git zsh tmux nvim              # 仅应用指定模块
  ./apply.sh cli                            # 应用终端与编辑器配置
  ./apply.sh all                            # 应用全部常规配置（默认 Doom Emacs）
  ./apply.sh emacs                          # 单独应用原生 Emacs (~/.emacs.d)
  ./apply.sh systemd                        # 单独应用 gammastep/swayidle 用户服务
  ./apply.sh --dry-run all                  # 预览将执行的操作
EOF
}

run_cmd() {
  if [[ "$DRY_RUN" -eq 1 ]]; then
    printf '[DRY-RUN] %s\n' "$*"
  else
    "$@"
  fi
}

is_same_target() {
  local dst="$1" src="$2"
  [[ -L "$dst" ]] || return 1
  local raw
  raw="$(readlink "$dst")"
  [[ "$raw" == "$src" ]] && return 0
  [[ "$(readlink -f "$dst" 2>/dev/null || true)" == "$(readlink -f "$src" 2>/dev/null || true)" ]]
}

module_exists() {
  local target="$1" entry mod
  for entry in "${LINKS[@]}"; do
    IFS='|' read -r mod _ _ <<< "$entry"
    [[ "$mod" == "$target" ]] && return 0
  done
  return 1
}

expand_modules() {
  local -a out=()
  local -A seen=()
  local arg mod
  for arg in "$@"; do
    case "$arg" in
      waybar)
        for mod in "${WAYBAR_MODULES[@]}"; do
          if [[ -z "${seen[$mod]+x}" ]]; then seen["$mod"]=1; out+=("$mod"); fi
        done
        ;;
      cli)
        for mod in "${CLI_MODULES[@]}"; do
          if [[ -z "${seen[$mod]+x}" ]]; then seen["$mod"]=1; out+=("$mod"); fi
        done
        ;;
      all)
        for mod in "${ALL_MODULES[@]}"; do
          if [[ -z "${seen[$mod]+x}" ]]; then seen["$mod"]=1; out+=("$mod"); fi
        done
        ;;
      *)
        if ! module_exists "$arg"; then
          echo "[ERROR] 未知模块: $arg（运行 ./apply.sh list 查看可用模块）" >&2
          exit 1
        fi
        if [[ -z "${seen[$arg]+x}" ]]; then seen["$arg"]=1; out+=("$arg"); fi
        ;;
    esac
  done
  printf '%s\n' "${out[@]}"
}

cmd_list() {
  printf '%-10s %-32s %s\n' "MODULE" "SOURCE" "TARGET"
  printf '%-10s %-32s %s\n' "------" "------" "------"
  local entry mod src_rel dst_rel
  for entry in "${LINKS[@]}"; do
    IFS='|' read -r mod src_rel dst_rel <<< "$entry"
    printf '%-10s %-32s ~/%s\n' "$mod" "$src_rel" "$dst_rel"
  done
  echo
  echo "分组:"
  echo "  waybar: ${WAYBAR_MODULES[*]}（应用 waybar 时自动一并应用配套启动器，也可单独指定 rofi / fuzzel）"
  echo "  cli   : ${CLI_MODULES[*]}"
  echo "  all   : ${ALL_MODULES[*]}"
  echo "  额外  : emacs（原生 ~/.emacs.d，与 doom 互斥）, systemd（用户服务）"
}

cmd_status() {
  local -a mods=()
  if [[ $# -eq 0 ]]; then
    local entry mod
    local -A seen=()
    for entry in "${LINKS[@]}"; do
      IFS='|' read -r mod _ _ <<< "$entry"
      if [[ -z "${seen[$mod]+x}" ]]; then seen["$mod"]=1; mods+=("$mod"); fi
    done
  else
    mapfile -t mods < <(expand_modules "$@")
  fi

  local mod entry e_mod src_rel dst_rel src dst
  for mod in "${mods[@]}"; do
    for entry in "${LINKS[@]}"; do
      IFS='|' read -r e_mod src_rel dst_rel <<< "$entry"
      [[ "$e_mod" == "$mod" ]] || continue
      src="$REPO_ROOT/$src_rel"
      dst="$HOME/$dst_rel"
      if is_same_target "$dst" "$src"; then
        printf '[ OK ] %-10s ~/%s -> %s\n' "$mod" "$dst_rel" "$src_rel"
      elif [[ -e "$dst" || -L "$dst" ]]; then
        printf '[DIFF] %-10s ~/%s（已存在其他文件或链接）\n' "$mod" "$dst_rel"
      else
        printf '[NONE] %-10s ~/%s\n' "$mod" "$dst_rel"
      fi
    done
  done
}

apply_one() {
  local src_rel="$1" dst_rel="$2"
  local src="$REPO_ROOT/$src_rel"
  local dst="$HOME/$dst_rel"

  if [[ ! -e "$src" ]]; then
    echo "[WARN] 源文件不存在，跳过: $src_rel" >&2
    return
  fi

  if is_same_target "$dst" "$src"; then
    echo "[ OK ] ~/$dst_rel"
    return
  fi

  run_cmd mkdir -p "$(dirname "$dst")"

  if [[ -e "$dst" || -L "$dst" ]]; then
    local bak="${dst}.bak.${TIMESTAMP}"
    echo "[BACK] ~/$dst_rel -> ${bak#"$HOME/"}"
    run_cmd mv "$dst" "$bak"
  fi

  run_cmd ln -s "$src" "$dst"
  echo "[LINK] ~/$dst_rel -> $src_rel"
}

unlink_one() {
  local src_rel="$1" dst_rel="$2"
  local src="$REPO_ROOT/$src_rel"
  local dst="$HOME/$dst_rel"

  if is_same_target "$dst" "$src"; then
    run_cmd rm "$dst"
    echo "[DEL ] ~/$dst_rel"
  elif [[ -e "$dst" || -L "$dst" ]]; then
    echo "[SKIP] ~/$dst_rel（非本仓库软链，保留）"
  fi
}

init_theme_state() {
  local state_dir="${XDG_STATE_HOME:-$HOME/.local/state}/waybar"
  run_cmd mkdir -p "$state_dir"
  local pair src_name dst_name
  for pair in \
    "night.css:theme.css" \
    "fuzzel-night.ini:fuzzel-theme.ini" \
    "rofi-night.rasi:rofi-theme.rasi"; do
    IFS=':' read -r src_name dst_name <<< "$pair"
    if [[ ! -f "$state_dir/$dst_name" && -f "$REPO_ROOT/waybar/themes/$src_name" ]]; then
      run_cmd install -m 644 "$REPO_ROOT/waybar/themes/$src_name" "$state_dir/$dst_name"
      echo "[INIT] ${state_dir#"$HOME/"}/$dst_name"
    fi
  done
}

cmd_apply() {
  local -a mods=()
  mapfile -t mods < <(expand_modules "$@")
  local mod entry e_mod src_rel dst_rel need_theme_init=0
  for mod in "${mods[@]}"; do
    case "$mod" in
      waybar|rofi|fuzzel) need_theme_init=1 ;;
    esac
    for entry in "${LINKS[@]}"; do
      IFS='|' read -r e_mod src_rel dst_rel <<< "$entry"
      [[ "$e_mod" == "$mod" ]] || continue
      apply_one "$src_rel" "$dst_rel"
    done
  done
  if [[ "$need_theme_init" -eq 1 ]]; then
    init_theme_state
  fi
}

cmd_unlink() {
  local -a mods=()
  mapfile -t mods < <(expand_modules "$@")
  local mod entry e_mod src_rel dst_rel
  for mod in "${mods[@]}"; do
    for entry in "${LINKS[@]}"; do
      IFS='|' read -r e_mod src_rel dst_rel <<< "$entry"
      [[ "$e_mod" == "$mod" ]] || continue
      unlink_one "$src_rel" "$dst_rel"
    done
  done
}

# 解析全局选项
ARGS=()
while [[ $# -gt 0 ]]; do
  case "$1" in
    -n|--dry-run) DRY_RUN=1; shift ;;
    -h|--help)    usage; exit 0 ;;
    *)            ARGS+=("$1"); shift ;;
  esac
done

if [[ ${#ARGS[@]} -eq 0 ]]; then
  usage
  exit 0
fi

case "${ARGS[0]}" in
  list)
    cmd_list
    ;;
  status)
    cmd_status "${ARGS[@]:1}"
    ;;
  unlink)
    if [[ ${#ARGS[@]} -lt 2 ]]; then
      echo "[ERROR] 请指定要取消链接的模块或 all" >&2
      exit 1
    fi
    cmd_unlink "${ARGS[@]:1}"
    ;;
  *)
    cmd_apply "${ARGS[@]}"
    ;;
esac
