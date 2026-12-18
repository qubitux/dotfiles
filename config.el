;;; $DOOMDIR/config.el -*- lexical-binding: t; -*-

;; Place your private configuration here! Remember, you do not need to run 'doom
;; sync' after modifying this file!

;; 基础字体与主题
;; `gruvbox-theme' 已通过 packages.el 安装备用；当前默认使用 Doom 内置 `doom-gruvbox'
(setq doom-font (font-spec :family "JetBrainsMono Nerd Font" :size 12.0)
      doom-theme 'doom-gruvbox
      ;; doom-theme 'gruvbox-dark-soft
      display-line-numbers-type t
      org-directory "~/org/")

;; 目录级 org-roam 本地安全变量配置示例（配合目录内的 .dir-locals.el 使用）：
;; (setq safe-local-variable-values
;;       '((org-roam-directory . "~/path/to/your-notes/")
;;         (org-roam-db-location . "~/path/to/your-notes/.org-roam.db")))

;; 按功能领域模块化加载个人配置
(load! "lisp/config-ui")
(load! "lisp/config-editor")
(load! "lisp/config-term")
(load! "lisp/config-lsp")
(load! "lisp/config-markdown")
(load! "lisp/config-org")
(load! "lisp/config-org-hugo")
(load! "lisp/config-org-calendar")
