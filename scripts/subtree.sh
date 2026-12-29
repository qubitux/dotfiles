#!/usr/bin/env bash
# scripts/subtree.sh — 封装 git subtree 常用同步操作（pull / push / add / list）
set -euo pipefail

REPO_ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
cd "$REPO_ROOT"

# 默认注册的子仓库：name -> "prefix|remote_name|default_url|default_branch"
declare -A SUBTREES=(
  [niri]="windows-manager/niri|niri|git@github.com:qubitux/niri-config.git|main"
  [nvim]="editor-tools/nvim|nvim|git@github.com:qubitux/MyLazyVim.git|main"
  [doom]="editor-tools/doom|emacs|git@github.com:qubitux/MyEmacs.git|doom"
  [emacs]="editor-tools/emacs|emacs|git@github.com:qubitux/MyEmacs.git|main"
)

usage() {
  cat <<'EOF'
用法:
  ./scripts/subtree.sh list
  ./scripts/subtree.sh pull <name|all> [branch]
  ./scripts/subtree.sh push <name> [branch]
  ./scripts/subtree.sh add <prefix> <repo-url> [branch]

示例:
  ./scripts/subtree.sh list
  ./scripts/subtree.sh pull niri
  ./scripts/subtree.sh pull all
  ./scripts/subtree.sh push nvim main
  ./scripts/subtree.sh add editor-tools/foo git@github.com:user/foo.git main
EOF
}

ensure_remote() {
  local remote="$1"
  local url="$2"
  if ! git remote get-url "$remote" >/dev/null 2>&1; then
    echo "Adding remote '$remote' -> $url"
    git remote add "$remote" "$url"
  fi
}

cmd_list() {
  printf "%-8s %-24s %-8s %-8s %s\n" "NAME" "PREFIX" "REMOTE" "BRANCH" "URL"
  printf "%-8s %-24s %-8s %-8s %s\n" "----" "------" "------" "------" "---"
  for name in $(printf '%s\n' "${!SUBTREES[@]}" | sort); do
    IFS='|' read -r prefix remote default_url branch <<< "${SUBTREES[$name]}"
    local url
    url="$(git remote get-url "$remote" 2>/dev/null || echo "$default_url (not configured)")"
    printf "%-8s %-24s %-8s %-8s %s\n" "$name" "$prefix" "$remote" "$branch" "$url"
  done
}

cmd_pull_one() {
  local name="$1"
  local branch_override="${2:-}"
  if [[ -z "${SUBTREES[$name]+x}" ]]; then
    echo "error: unknown subtree '$name'. Run '$0 list' to see registered subtrees." >&2
    exit 1
  fi
  IFS='|' read -r prefix remote default_url default_branch <<< "${SUBTREES[$name]}"
  local branch="${branch_override:-$default_branch}"
  ensure_remote "$remote" "$default_url"
  echo "==> Pulling subtree '$name' ($prefix) from $remote/$branch ..."
  git fetch "$remote" "$branch"
  git subtree pull --prefix="$prefix" "$remote" "$branch" -m "chore($name): pull upstream subtree ($branch)"
}

cmd_push() {
  local name="$1"
  local branch_override="${2:-}"
  if [[ -z "${SUBTREES[$name]+x}" ]]; then
    echo "error: unknown subtree '$name'. Run '$0 list' to see registered subtrees." >&2
    exit 1
  fi
  IFS='|' read -r prefix remote default_url default_branch <<< "${SUBTREES[$name]}"
  local branch="${branch_override:-$default_branch}"
  ensure_remote "$remote" "$default_url"
  echo "==> Pushing subtree '$name' ($prefix) to $remote/$branch ..."
  git subtree push --prefix="$prefix" "$remote" "$branch"
}

cmd_add() {
  local prefix="$1"
  local url="$2"
  local branch="${3:-main}"
  local name
  name="$(basename "$prefix")"
  if [[ -e "$REPO_ROOT/$prefix" ]]; then
    echo "error: prefix '$prefix' already exists" >&2
    exit 1
  fi
  ensure_remote "$name" "$url"
  git fetch "$name" "$branch"
  git subtree add --prefix="$prefix" "$name" "$branch"
  echo "Done. Remember to register [$name]=\"$prefix|$name|$url|$branch\" in scripts/subtree.sh if you want it in 'list'/'pull all'."
}

case "${1:-}" in
  list)
    cmd_list
    ;;
  pull)
    [[ $# -ge 2 ]] || { usage; exit 1; }
    if [[ "$2" == "all" ]]; then
      for name in $(printf '%s\n' "${!SUBTREES[@]}" | sort); do
        cmd_pull_one "$name" "${3:-}"
      done
    else
      cmd_pull_one "$2" "${3:-}"
    fi
    ;;
  push)
    [[ $# -ge 2 ]] || { usage; exit 1; }
    cmd_push "$2" "${3:-}"
    ;;
  add)
    [[ $# -ge 3 ]] || { usage; exit 1; }
    cmd_add "$2" "$3" "${4:-main}"
    ;;
  -h|--help|"")
    usage
    ;;
  *)
    echo "error: unknown command '$1'" >&2
    usage
    exit 1
    ;;
esac
