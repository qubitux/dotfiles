;;; $DOOMDIR/lisp/config-org.el --- Org-mode personal extensions (built on Doom :lang org +pretty) -*- lexical-binding: t; -*-

;; 注：TODO 关键字/配色、一二级多级大纲美化、org-modern 样式、代码块高亮与缩进
;; 均已由 Doom `:lang (org +pretty)' 原生提供，此处不再覆盖，仅保留个人扩展项。

;;; Pre-load variables (Doom 要求在包加载前设定的路径变量)
(setq org-noter-notes-search-path '("~/org/notes/")
      org-download-image-dir "./images")

;;; Org Core Personal Settings

(after! org
  ;; org-id 使用时间戳格式（配合 ox-hugo 导出 id: 链接）
  (require 'org-id)
  (setq org-id-method 'ts
        org-id-ts-format "%Y%m%dT%H%M%S")

  ;; Org Babel 语言支持
  (org-babel-do-load-languages
   'org-babel-load-languages
   '((C . t)
     (python . t)))

  ;; 抽屉折叠与 LaTeX 公式行内预览
  (setq org-cycle-hide-drawer-startup t
        org-preview-latex-default-density 2.0
        org-startup-with-latex-preview t)

  ;; 在通过 TAB 展开标题节点时，保持抽屉处于折叠状态
  (add-hook 'org-cycle-hook #'org-cycle-hide-drawers))

;; Org buffer 内自动视觉折行
(add-hook 'org-mode-hook #'visual-line-mode)

;;; Org Modern & Org Appear (Doom `:lang (org +pretty)' 已启用)

(after! org-modern
  ;; 在 `org-indent-mode' 启用时，`org-modern-hide-stars' 会被上游自动禁用，
  ;; 导致前导 `*' 仅靠 `org-hide' 同色伪隐藏，在终端/hl-line/solaire 下会显形。
  ;; 用等宽空格替换前导 `*'，既保留 `org-indent-mode' 缩进对齐，又彻底消除可见星号。
  (define-advice org-modern--star (:around (fn) my/hide-leading-stars-in-indent-mode)
    (let ((beg (match-beginning 1))
          (end (match-end 1)))
      (prog1 (funcall fn)
        (when (and (bound-and-true-p org-indent-mode)
                   (< beg end))
          (put-text-property beg end 'display (make-string (- end beg) ?\s)))))))

(after! org-appear
  (setq org-appear-autolinks t
        org-appear-autosubmarkers t
        org-appear-autoemphasis t
        org-appear-autotags t))

;;; Org Tidy (非 Doom 内置包：隐藏抽屉与繁琐属性)

(use-package! org-tidy
  :hook (org-mode . org-tidy-mode)
  :config
  ;; 抽屉隐藏后在标题末尾显示的淡雅小标记（设为 "" 则完全无痕隐藏）
  (setq org-tidy-properties-inline-symbol " ♯"))

;;; Org Download (Doom `:lang (org +dragndrop)')

(after! org-download
  ;; 覆盖 Doom 默认的 'attach 方式，沿用 ./images 目录存放图片
  (setq org-download-method 'directory
        org-download-image-dir "./images"
        org-download-heading-lvl nil))

(after! org
  (map! :map org-mode-map
        "C-M-y" #'org-download-clipboard))

;;; Org Noter (Doom `:lang (org +noter)' + `:tools pdf')

(after! org-noter
  (setq org-noter-notes-search-path '("~/org/notes/")
        org-noter-auto-save-last-location t
        org-noter-notes-window-location 'horizontal-split))

;;; Org Roam UI (非 Doom 内置包，配合 Doom `:lang (org +roam)')

(use-package! org-roam-ui
  :after org-roam
  :commands (org-roam-ui-open org-roam-ui-mode)
  :config
  (setq org-roam-ui-sync-theme t
        org-roam-ui-follow t
        org-roam-ui-update-on-save t))

;;; Custom Special Block Helper (融入 Doom SPC i insert 菜单：SPC i b)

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

(map! :leader
      (:prefix ("i" . "insert")
       :desc "Org special block" "b" #'my/org-insert-special-block))

;;; Org Tempo Extra Templates
(load! "org/org-tempo-extra")

;;; config-org.el ends here
