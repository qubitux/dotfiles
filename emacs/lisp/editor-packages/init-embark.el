;;; init-embark.el --- Embark context actions configuration -*- lexical-binding: t; -*-

(use-package embark
  :ensure t
  :bind
  (("C-c e" . embark-act)	;; 触发当前目标的上下文动作菜单
   ("C-c d" . embark-dwim)        ;; 执行当前目标的默认动作
   ("C-h B" . embark-bindings)) ;; 查看当前上下文可用的快捷键与动作
  :custom
  (embark-cycle-key ".")
  (embark-help-key "?")
  ;; 使用 minibuffer 展示 Embark 动作列表，避免额外弹窗割裂交互
  (embark-indicators
   '(embark-minimal-indicator
     embark-highlight-indicator
     embark-isearch-highlight-indicator))
  :init
  ;; 用 Embark 增强 describe-bindings（C-h b）输出
  (setq prefix-help-command #'embark-prefix-help-command))

;; 若已安装 consult，启用 embark-consult 导出与跳转联动
(use-package embark-consult
  :ensure t
  :after (embark consult)
  :hook
  (embark-collect-mode . consult-preview-at-point-mode))

(provide 'init-embark)
;;; init-embark.el ends here
