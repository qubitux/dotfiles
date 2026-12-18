;;; $DOOMDIR/lisp/config-term.el --- Terminal configuration (ghostel & terminal-here) -*- lexical-binding: t; -*-

;;; Shell & Ghostel (Doom `:term ghostel')
;; 动态查找 zsh（兼容 NixOS 等非 /bin/zsh 环境）
(when-let* ((shell-path (or (executable-find "zsh")
                            (executable-find "bash"))))
  (setq shell-file-name shell-path
        explicit-shell-file-name shell-path)
  (after! ghostel
    (setq ghostel-shell shell-path)))

;;; External Terminal: terminal-here (非 Doom 内置包)

(use-package! terminal-here
  :commands (terminal-here terminal-here-launch terminal-here-project-launch)
  :init
  (map! "C-x T" #'terminal-here))

;;; config-term.el ends here
