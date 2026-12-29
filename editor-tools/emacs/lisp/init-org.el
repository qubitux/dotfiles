;;; -*- lexical-binding: t; -*-
;;; 配合hugo 使用org-id导出org格式的引用
(require 'org-id)
(setq org-id-method 'ts)
(setq org-id-ts-format "%Y%m%dT%H%M%S")
;; org-id-extra-files 的登记与「ID -> 文件」索引重建已移至
;; lisp/org-package/hugo-export-md-by-org-id.el：打开 CPP_LEARNING 下任意
;; org 文件时自动执行（org-mode-hook），不再依赖启动时一次性算死的静态列表。
;; 注意：load-path 必须是绝对路径。相对路径按 default-directory（emacs
;; 启动时所在目录）解析，从别的目录启动就会 require 失败。
;; 这里用 load-file-name（本文件的绝对路径）定位 lisp/ 目录，
;; 再拼出 org-package 的绝对路径 —— 换机器、换主目录都不用改。
(add-to-list 'load-path
             (expand-file-name "org-package"
                               (file-name-directory (or load-file-name buffer-file-name))))
(require 'init-calfw)
(require 'hugo-export-md-by-org-id)
(require 'org-export-with-hugo)
(require 'use-package)
;; ==========================
(org-babel-do-load-languages 'org-babel-load-languages
			     '((C . t)
			       (python . t)))
;; ==============================================
;; org-modern make Org-mode & Org-agenda UI perfect
;; ==============================================
(use-package org-modern
  :ensure t
  :custom
  (org-modern-table nil)
  (org-modern-todo nil)                 ; 不使用背景胶囊，保持纯文字高亮
  (org-modern-label-border 0.2)
  (org-modern-todo-faces
   '(("TODO"  :foreground "#ea6962" :weight bold)
     ("DOING" :foreground "#fabd2f" :weight bold)
     ("WAIT"  :foreground "#82aaff" :weight bold)
     ("DONE"  :foreground "#a9b665" :weight bold)
     ("CANC"  :foreground "#928374" :strike-through t)))
  (org-modern-priority-faces
   '((?A :foreground "#ea6962" :weight bold)
     (?B :foreground "#fabd2f" :weight bold)
     (?C :foreground "#7daea3" :weight bold)))
  :config
  (set-face-attribute 'org-modern-label nil :height 0.85)
  :hook
  (org-mode . org-modern-mode)
  (org-agenda-finalize . org-modern-agenda))

;; ==============================================
;; Org 渲染 & 美化 独立配置（优化版）
;; 依赖：org-modern, emacs 内置 org
;; ==============================================

;; 行内实时渲染 Org（所见即所得）
(use-package org-appear
  :ensure t
  :hook (org-mode . org-appear-mode)
  :config
  ;; 自动渲染：加粗、斜体、下划线、删除线、链接、图片、公式
  (setq org-appear-autolinks t)
  (setq org-appear-autosubmarkers t)
  (setq org-appear-autoemphasis t)
  (setq org-appear-autotags t)

   ;;公式行内渲染（光标离开就显示）
  (setq org-preview-latex-default-density 2.0)
  (setq org-startup-with-latex-preview t)

   ;;标题缩进美化
  (setq org-startup-indented t)
  (setq org-hide-emphasis-markers t) ; 隐藏 * = / 等标记

  ;; 默认折叠隐藏所有抽屉（PROPERTIES、LOGBOOK、org-gcal 等）
  (setq org-cycle-hide-drawer-startup t)
  ;; 在通过 TAB 展开标题节点时，保持抽屉处于折叠状态
  (add-hook 'org-cycle-hook #'org-cycle-hide-drawers))

;; 彻底隐藏 Org 抽屉与繁琐属性（如 Google 日历 ID、ETag、Roam ID 等）
(use-package org-tidy
  :ensure t
  :after org
  :hook (org-mode . org-tidy-mode)
  :config
  ;; 抽屉隐藏后在标题末尾显示的淡雅小标记（如设为 "" 则完全无痕隐藏）
  (setq org-tidy-properties-inline-symbol " ♯"))

;; ------------------------------
;; ox-hugo configuratio n
;; ------------------------------
(use-package ox-hugo
  :ensure t
  :after ox
  :config
  (setq org-hugo-base-dir
      (cond
       ;; 判断 WSL：/proc/version 包含 Microsoft
       ((and (eq system-type 'gnu/linux)
             (string-match-p "Microsoft\\|WSL"
                            (with-temp-buffer
                              (insert-file-contents "/proc/version")
                              (buffer-string))))
        "/mnt/d/MyAPP/hugo-blogs-contents")
       
       ;; 判断 wsl-Arch（根据 hostname）
       ((string= (system-name) "xiaoqu")
        (expand-file-name "~/Blogs/hugo-blogs-contents"))

       ;; 判断 Arch home 主机（根据 hostname）
       ((string= (system-name) "xiaoqu-archhome")
        (expand-file-name "~/Blogs/hugo-blogs-contents"))

       ;; 判断 vmware Arch home 主机（根据 hostname）
       ((string= (system-name) "arch-q")
        (expand-file-name "~/Blogs/hugo-blogs-contents"))

       ;; 兜底
       (t (expand-file-name "~/hugo")))))
  ;;配置导出yaml格式
  (setq org-hugo-front-matter-format "yaml")

(with-eval-after-load 'ox-hugo
  (setq org-hugo-paired-shortcodes
        (string-trim
         (concat org-hugo-paired-shortcodes
                 " note tip important warning caution error callout"))))




;; ------------------------------
;; org-roam configration
;; ------------------------------ 
(use-package org-roam
  :ensure t
  :init
  (setq org-roam-v2-ack t)
  :config
  (org-roam-setup))

(use-package org-roam-ui
  :ensure t
  :after org-roam
  :config
  (setq org-roam-ui-sync-theme t
	org-roam-ui-follow t
	org-roam-ui-update-on-save t))

;; 符号美化（内置 prettify-symbols-mode）
(add-hook 'org-mode-hook #'prettify-symbols-mode)
(add-hook 'org-mode-hook
	  (lambda()
	    (setq-local prettify-symbols-alist
			'(("#+begin_src" . "~")
			  ("#+end_src" . "~")
			  ("#+begin_quote" . ">")
			  ("#+end_quote" . "<")))
	    (prettify-symbols-mode 1)))

;; ------------------------------
;; org-babel
;; -----------------------------
;;(use-package mermaid-mode
;;  :ensure t)
;;(use-package ob-mermaid
;;  :ensure t
;;  :config
;;  (org-babel-do-load-languages
;;   'org-babel-load-languages
;;   '((mermaid . t))))
(org-babel-do-load-languages
 'org-babel-load-languages
 '((C . t)))



;; ------------------------------
;; org template
;; ------------------------------
(require 'org-tempo)

;; ------------------------------
;; org-download
;; ------------------------------
(use-package org-download
	:ensure t
	:after org
	:bind (:map org-mode-map
		    ("C-M-y" . org-download-clipboard))
	:custom
	;; 所有图片统一放这里
	(org-download-image-dir "./images")
	;; 不按标题建目录
	(org-download-heading-lvl nil))
;;	:config
;;	(setq org-download-screenshot-method
;;        "powershell.exe -Command \"(Get-Clipboard -Format image).Save('$(wslpath -w %s)')\""))
;;(with-eval-after-load 'org
;;  (define-key org-mode-map (kbd "C-M-y")
;;              #'org-download-clipboard))


;; ------------------------------
;; org 
;; ------------------------------
(setq org-src-fontify-natively t)
(setq org-src-tab-acts-natively t)
;;(setq org-src-block-faces '#777777)

(add-hook 'org-mode-hook 'variable-pitch-mode)
(add-hook 'org-mode-hook (lambda () (face-remap-add-relative 'fixed-pitch :family "JetBrains Mono")))
;; 代码块保持等宽


;; ------------------------------
;; 自定义 TODO 状态与配色
;; ------------------------------
(setq org-todo-keywords
      '((sequence
         "TODO(t)"
         "DOING(i)"
         "WAIT(w)"
         "DONE(d)"
         "CANC(c@)")))

(setq org-todo-keyword-faces
      '(("TODO"  . (:foreground "#ea6962" :weight bold))
        ("DOING" . (:foreground "#fabd2f" :weight bold))
        ("WAIT"  . (:foreground "#82aaff" :weight bold))
        ("DONE"  . (:foreground "#a9b665" :weight bold))
        ("CANC"  . (:foreground "#928374" :strike-through t))))

;; ------------------------------
;; Org Agenda 排版与显示美化
;; ------------------------------
(setq org-agenda-prefix-format
      '((agenda . " %i %-12:c%?-12t% s")
        (todo   . " %i %-12:c ")
        (tags   . " %i %-12:c ")
        (search . " %i %-12:c ")))
(setq org-agenda-block-separator ?─)
(setq org-agenda-tags-column -80)
(setq org-agenda-window-setup 'current-window)
(setq org-agenda-restore-windows-after-quit t)

;; ------------------------------
;; 代码块渲染增强
;; ------------------------------
(setq org-src-preserve-indentation t)

;; ------------------------------
;; 图片 & LaTeX 公式实时预览
;; ------------------------------
;;(setq org-startup-with-inline-images t
;;      org-image-actual-width 650
;;      org-image-max-width 900)

;; LaTeX 高清矢量预览
;;(setq org-startup-with-latex-preview t
;;      org-latex-preview-default-scale 1.3
;;      org-latex-preview-dvisvgm-extra-args '("-b" "white"))

;; ------------------------------
;; 导出优化
;; ------------------------------
;; HTML 导出暗黑风格
;;(setq org-html-head-extra
;;      "<link rel='stylesheet' href='https://cdn.jsdelivr.net/npm/github-markdown-css/github-markdown-dark.min.css'>
;;<style>
;;.markdown-body { max-width: 920px; margin: 0 auto; padding: 2rem; }
;;</style>")
;;(setq org-html-htmlize-output-type 'css)

;; PDF 用 XeLaTeX 编译（中文支持）
;;(setq org-latex-pdf-process
;;      '("xelatex -interaction nonstopmode %f"
;;        "xelatex -interaction nonstopmode %f"))

;; ==============================================
;; 让 Org 模式拥有完整、漂亮的语法高亮
;; ==============================================

;;;; 1. 开启代码块原生语法高亮（必须）
;;(setq org-src-fontify-natively t)
;;
;;;; 2. 开启 Org 模式自身的全部语法高亮（标题、列表、链接、表格等）
;;;;(setq org-highlight-latex-and-related '(native script entities))
;;(setq org-fontify-done-headline t)      ; 已完成任务高亮
;;(setq org-fontify-quote-and-verse-blocks t) ; 引用块高亮
;;(setq org-fontify-whole-heading-line t)  ; 整行标题高亮
;;(setq org-hide-emphasis-markers t)      ; 隐藏 * / = 标记，只显示高亮效果
;;
;;;; 3. 表格、链接、标签高亮增强
;;(setq org-table-fontify-face t)
;;(setq org-link-fontify-middle t)
;;
;;;; 4. 标题层级自动上色（1级~8级标题不同颜色）
;;(custom-set-faces
;; '(org-level-1 ((t (:inherit bold :foreground "#ff6b6b" :height 1.3))))
;; '(org-level-2 ((t (:inherit bold :foreground "#4ecdc4" :height 1.2))))
;; '(org-level-3 ((t (:inherit bold :foreground "#45b7d1" :height 1.1))))
;; '(org-level-4 ((t (:inherit bold :foreground "#96ceb4" :height 1.0))))
;; '(org-level-5 ((t (:inherit bold :foreground "#feca57" :height 1.0))))
;; '(org-level-6 ((t (:inherit bold :foreground "#ff9ff3" :height 1.0))))
;; '(org-level-7 ((t (:inherit bold :foreground "#a29bfe" :height 1.0))))
;; '(org-level-8 ((t (:inherit bold :foreground "#fd79a8" :height 1.0))))
;;
;; ;; 代码块背景高亮
;; '(org-block ((t (:background "#f9f9f9" :inherit fixed-pitch))))
;; '(org-code ((t (:foreground "#d63031" :weight bold))))
;;
;; ;; 链接高亮
;; '(org-link ((t (:foreground "#0984e3" :underline t))))
;;
;; ;; 表格高亮
;; '(org-table ((t (:foreground "#2d3436" :background "#f8f9fa"))))
;;
;; ;; TODO / 关键字高亮
;; '(org-todo ((t (:foreground "#e17055" :weight bold))))
;; '(org-ne ((t (:foreground "#00b894" :weight bold))))
;;
;; ;; 标签高亮
;; '(org-tag ((t (:foreground "#555" :background "#eee" :box t :height 0.9))))
;; )
;;
;; 自动换行，更像现代编辑器
(defun start-yas-wrap ()
  (visual-line-mode 1)
  (org-modern-mode 1)
  (yas-global-mode 1)
  )
(add-hook 'org-mode-hook #'start-yas-wrap)
;; fold PEOPERTIES attribution
(setq org-startup-folded t)

  ;; 你所有文本块的清单 —— 记住块类型就靠它
(defvar my/org-block-types
  '("warning" "error" "note" "tip" "important" "caution")
  "可用的 special block 类型列表。")

(defun my/org-insert-special-block (type)
  "插入一对 #+begin_TYPE / #+end_TYPE 块，TYPE 通过补全选择。"
  (interactive
   (list (completing-read "Block type: " my/org-block-types nil t)))
  (insert (format "#+begin_%s\n\n#+end_%s" type type))
  (forward-line -1)          ; 光标停在块内部空行
  (end-of-line))

(global-set-key (kbd "C-c b") #'my/org-insert-special-block)


;;;; ------------------------------
;; 配置提供
;; ------------------------------
(provide 'init-org)
