;;; init-orderless.el --- Orderless completion style configuration -*- lexical-binding: t; -*-

(use-package orderless
  :ensure t
  :custom
  (completion-styles '(orderless basic))
  (completion-category-defaults nil)
  (completion-category-overrides
   '((file (styles basic partial-completion))))
  (orderless-matching-styles
   '(orderless-literal
     orderless-regexp
     orderless-initialism)))

(provide 'init-orderless)
;;; init-orderless.el ends here
