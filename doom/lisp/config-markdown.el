;;; $DOOMDIR/lisp/config-markdown.el --- Markdown Typora/Obsidian-like rendering -*- lexical-binding: t; -*-

;;; Commentary:
;; 基于 Doom `:lang markdown' 叠加类似 Obsidian / Typora 的所见即所得渲染效果：
;; 1. 隐藏 markdown 标记符（`、**、*、~~、# 等）
;; 2. 行内代码背景高亮徽章
;; 3. 多行代码块原生语法高亮
;; 4. 标题按层级缩放并加粗
;; 5. 列表项、引用块排版符号替换
;; 6. 本地及网络图片内联渲染 + visual-line-mode 自然折行

;;; Code:

(setq-default markdown-hide-markup t)

(after! markdown-mode
  (setq markdown-hide-markup t
        markdown-fontify-code-blocks-natively t
        markdown-hide-urls nil
        markdown-header-scaling t
        markdown-display-remote-images t
        markdown-max-image-size '(800 . 600)
        markdown-list-item-bullets '("•" "◦" "◆" "◇")
        markdown-blockquote-display-char '("▎" "▌" "┃")
        markdown-enable-math t)

  (map! :map markdown-mode-map
        "C-c C-m" #'markdown-toggle-markup-hiding))

;; 标题分级缩放与行内代码徽章美化
(custom-set-faces!
  '(markdown-header-face-1 :inherit (outline-1 bold) :height 1.4)
  '(markdown-header-face-2 :inherit (outline-2 bold) :height 1.3)
  '(markdown-header-face-3 :inherit (outline-3 bold) :height 1.2)
  '(markdown-header-face-4 :inherit (outline-4 bold) :height 1.1)
  '(markdown-header-face-5 :inherit (outline-5 bold) :height 1.05)
  '(markdown-header-face-6 :inherit (outline-6 bold) :height 1.0)
  '(markdown-inline-code-face
    (((background dark))
     (:inherit fixed-pitch
      :background "#32302f"
      :foreground "#fabd2f"))
    (((background light))
     (:inherit fixed-pitch
      :background "#ebdbb2"
      :foreground "#b57614"))
    (t
     (:inherit fixed-pitch
      :background "#3c3836"
      :foreground "#ebdbb2"))))

(add-hook! 'markdown-mode-hook
  (defun my/markdown-mode-setup-h ()
    (setq-local markdown-hide-markup t)
    (add-to-invisibility-spec 'markdown-markup)
    (visual-line-mode 1)
    (when (display-images-p)
      (markdown-display-inline-images))))

;;; config-markdown.el ends here
