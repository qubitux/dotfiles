(with-eval-after-load 'org
  (require 'org-tempo)
  ;; 还可以按需添加自定义缩写，例如输入 <el + Tab 生成 emacs-lisp 代码块
  (dolist (item '(("tip" . "tip")
		  ("warn" . "warning")
		  ("note" . "note")
		  ("impo" . "important")
		  ("caut" . "caution")
		  ("err" . "error")))
    (add-to-list 'org-structure-template-alist item))
  ;; 2. 定义需要自动追加 #+attr_shortcode 的块类型列表
  (defvar my/org-shortcode-blocks '("tip" "warning" "note" "caution" "error" "important"))

  ;; 3. 在 org-tempo 展开后检查并插入属性行
  (defun my/org-tempo-add-attr-shortcode (&rest _)
    (save-excursion
      ;; 展开后光标默认在 #+begin_*** 的下一行（正文行），先回到 #+begin_*** 所在行
      (forward-line -1)
      (when (looking-at "^[ \t]*#\\+begin_\\([a-zA-Z0-9_-]+\\)")
        (let ((block-type (match-string 1)))
          (when (member (downcase block-type) my/org-shortcode-blocks)
            (beginning-of-line)
            (insert "#+attr_shortcode: \"title\"\n"))))))

  (advice-add 'org-tempo-complete-tag :after #'my/org-tempo-add-attr-shortcode))

(provide 'init-tempo)
