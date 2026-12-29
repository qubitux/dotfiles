;;; $DOOMDIR/packages.el -*- lexical-binding: t; no-byte-compile: t -*-

;; 仅声明不与 Doom 内置模块冲突的第三方扩展包。
;; 修改本文件后请运行 `~/.config/emacs/bin/doom sync` 并重启 Emacs。

;; 主题（迁移备用，当前默认使用 Doom 内置的 `doom-gruvbox'）
(package! gruvbox-theme)

;; 编辑器增强（Doom 内置模块未包含）
(package! move-text)
(package! terminal-here)

;; 中文输入法基础词库（Doom `:input chinese' 未包含 `pyim-basedict'）
(package! pyim-basedict)

;; Org 生态扩展（Doom 25.04 已移除 `+hugo'；`org-tidy' 与 `org-roam-ui' 非内置）
(package! ox-hugo)
(package! org-tidy)
(package! org-roam-ui)

;; 日历扩展（Doom `:app calendar' 含 calfw/calfw-org/calfw-ical/org-gcal，不含 `calfw-gcal'）
(package! calfw-gcal)

;; agent-shell 启动本地agnet cli
(package! agent-shell)
