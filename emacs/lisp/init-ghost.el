(use-package ghostel
  :ensure t)
(setq ghostel-module-directory
      (expand-file-name "tty/ghostel/" user-emacs-directory))
(make-directory ghostel-module-directory t)

(provide 'init-ghost)
