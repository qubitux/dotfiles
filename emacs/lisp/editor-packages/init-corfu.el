;;; init-corfu.el --- Corfu in-buffer completion configuration -*- lexical-binding: t; -*-

(use-package corfu
  :ensure t
  :custom
  (corfu-cycle t)                ;; 到达列表首尾时循环
  (corfu-auto t)                 ;; 输入时自动弹出补全框
  (corfu-auto-delay 0.15)        ;; 触发延迟（秒）
  (corfu-auto-prefix 2)          ;; 输入至少 2 个字符后自动弹出
  (corfu-quit-no-match 'separator)
  (corfu-preview-current nil)    ;; 不自动将当前候选项插入 Buffer
  :bind
  (:map corfu-map
        ("TAB" . corfu-next)
        ([tab] . corfu-next)
        ("S-TAB" . corfu-previous)
        ([backtab] . corfu-previous))
  :init
  (global-corfu-mode 1))

;; 终端环境下补充 TTY 渲染支持（GUI 下不影响）
(unless (display-graphic-p)
  (use-package corfu-terminal
    :ensure t
    :after corfu
    :config
    (corfu-terminal-mode 1)))

(provide 'init-corfu)
;;; init-corfu.el ends here)
