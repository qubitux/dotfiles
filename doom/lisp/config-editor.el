;;; $DOOMDIR/lisp/config-editor.el --- Editor, clipboard, input, and treemacs -*- lexical-binding: t; -*-

;;; Auto-save & Backup

(auto-save-visited-mode 1)
(setq auto-save-visited-interval 5
      make-backup-files t)

(let ((backup-dir (expand-file-name "backup/" doom-cache-dir)))
  (make-directory backup-dir t)
  (setq backup-directory-alist `(("." . ,backup-dir))))

;;; Shared System Clipboard (GUI + Wayland TTY + SSH OSC52)

;; 1. GUI 及通用剪贴板同步
(setq select-enable-clipboard t              ; 启用系统剪贴板同步
      select-enable-primary t                ; 同步 Linux 鼠标中键主选区
      save-interprogram-paste-before-kill t) ; 剪切前先保留系统剪贴板内容到 kill-ring

;; 2. 本地 Wayland 终端（emacs -nw）下通过 wl-copy / wl-paste 实现双向剪贴板共享；
;;    SSH / 非 Wayland 终端下自动回退给 Doom 内置 `:os (tty +osc)' 的 clipetty (OSC52)。
(defun my/tty-wayland-clipboard-setup-h ()
  "在本地 Wayland 终端 Emacs 中启用 wl-copy / wl-paste 双向系统剪贴板同步。"
  (when (and (not (display-graphic-p))
             (getenv "WAYLAND_DISPLAY")
             (executable-find "wl-copy")
             (executable-find "wl-paste"))
    (setq interprogram-cut-function
          (lambda (text)
            (let ((process-connection-type nil))
              (let ((proc (start-process "wl-copy" nil "wl-copy" "-f" "-n")))
                (process-send-string proc text)
                (process-send-eof proc))))
          interprogram-paste-function
          (lambda ()
            (let ((clip (shell-command-to-string "wl-paste -n 2>/dev/null")))
              (unless (string-empty-p clip) clip))))))

(add-hook 'tty-setup-hook #'my/tty-wayland-clipboard-setup-h)

;;; Move Text (非 Doom 内置包)

(use-package! move-text
  :commands (move-text-up move-text-down)
  :init
  (map! "M-p" #'move-text-up
        "M-n" #'move-text-down))

;;; Avy & Which-key (Doom 内置，仅叠加个人偏好)

(after! avy
  (setq avy-timeout-seconds 1))
(map! "C-c j" #'avy-goto-char-timer)

(after! which-key
  (setq which-key-idle-delay 0.3))

;;; Chinese Input: pyim (Doom `:input chinese') + pyim-basedict (外部词库)

(after! pyim
  (setq default-input-method "pyim")
  ;; 中文输入法环境下自动处理半角标点
  (setq-default pyim-punctuation-translate-p '(auto no yes))
  ;; 使用自然码双拼
  (pyim-default-scheme 'ziranma-shuangpin))

(map! "C-\\" #'toggle-input-method)

(use-package! pyim-basedict
  :after pyim
  :config
  (pyim-basedict-enable))

;;; Treemacs (Doom `:ui (treemacs +lsp)'，融入 SPC which-key 菜单)

(defun my/treemacs-open-directory ()
  "在左侧的 treemacs 侧边栏中显示当前 dired 缓冲区对应的目录。"
  (interactive)
  (require 'treemacs)
  (let* ((dir (file-name-as-directory default-directory))
         (path (treemacs-canonical-path dir))
         (name (file-name-nondirectory (directory-file-name path))))
    ;; treemacs 会把焦点抢到侧边栏；save-selected-window 把它还原回 dired 窗口，
    ;; 否则 find-file 收尾时 switch-to-buffer 会把 dired 缓冲区显示到侧边栏里。
    (save-selected-window
      (if (fboundp 'treemacs--show-single-project)
          (treemacs--show-single-project path name)
        (treemacs-add-project-to-workspace path name)
        (treemacs-select-window)))))

(add-hook 'dired-mode-hook #'my/treemacs-open-directory)

;; 融入 Doom 的 SPC leader / which-key 菜单：SPC e 切换 Treemacs 侧边栏
(map! :leader
      :desc "Toggle Treemacs sidebar" "e" #'+treemacs/toggle)

(after! treemacs
  (setq treemacs-follow-after-init t
        treemacs-width 30
        treemacs-position 'left))

;;; config-editor.el ends here
