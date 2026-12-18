;;; $DOOMDIR/lisp/config-ui.el --- UI, cursor, and scrolling preferences -*- lexical-binding: t; -*-

;;; Selection, Cursor, and Current Line

;; 启用当前行高亮，禁止下划线
(global-hl-line-mode 1)
(custom-set-faces!
  '(hl-line :underline nil :extend t))

;; 光标样式：当前窗口实心方块，非活动窗口空心方块
(setq-default cursor-type 'box
              cursor-in-non-selected-windows 'hollow)

;;; Fixed Scroll Margins

;; 常规编辑缓冲区保留上下 10 行滚动边距
(setq scroll-margin 10)

;; 终端类缓冲区禁用滚动边距，避免光标贴底抖动
(dolist (hook '(ghostel-mode-hook vterm-mode-hook term-mode-hook eshell-mode-hook))
  (add-hook hook (lambda () (setq-local scroll-margin 0))))

;;; config-ui.el ends here
