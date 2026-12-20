;;; org-export-with-hugo.el --- Batch export Org files to Hugo Markdown -*- lexical-binding: t; -*-

;;; Commentary:
;; 使用 `org-hugo-export-to-md' 递归批量导出目录下的 Org 文件：
;; - `my/export-current-dir-orgs-to-hugo'：递归导出当前 buffer 同级目录及子目录下的所有 Org 文件
;; - `my/export-dir-orgs-to-hugo'：补全输入指定目录并递归导出该目录及子目录下的所有 Org 文件

;;; Code:

(require 'seq)
(declare-function org-hugo-export-to-md "ox-hugo")

(defun my/org-hugo--export-files-in-dir (dir &optional non-recursive)
  "使用 `org-hugo-export-to-md' 递归导出 DIR 及子目录下的所有 Org 文件。
当 NON-RECURSIVE 非 nil 时，仅导出 DIR 当前层级目录，不递归子目录。
自动忽略隐藏目录（如 `.git'）以及以 `.' 或 `#' 开头的隐藏文件、锁文件与自动保存文件。"
  (require 'ox-hugo)
  (let* ((target-dir (expand-file-name dir))
         (org-regexp "\\`[^.#].*\\.org\\'")
         (dir-predicate (lambda (subdir)
                          (not (string-prefix-p "." (file-name-nondirectory subdir)))))
         (files (progn
                  (unless (file-directory-p target-dir)
                    (user-error "目录不存在: %s" target-dir))
                  (seq-filter
                   #'file-regular-p
                   (if non-recursive
                       (directory-files target-dir t org-regexp)
                     (directory-files-recursively target-dir org-regexp nil dir-predicate)))))
         (success-count 0)
         (failed-files nil))
    (if (null files)
        (message "目录 %s 下未找到任何 Org 文件" target-dir)
      (dolist (file files)
        (let* ((existing-buf (find-buffer-visiting file))
               (buf (or existing-buf (find-file-noselect file))))
          (unwind-protect
              (with-current-buffer buf
                (condition-case err
                    (progn
                      (org-hugo-export-to-md)
                      (setq success-count (1+ success-count)))
                  (error
                   (push (cons file (error-message-string err)) failed-files)
                   (message "导出失败 [%s]: %s" file (error-message-string err)))))
            (unless existing-buf
              (when (buffer-live-p buf)
                (kill-buffer buf))))))
      (if failed-files
          (message "Hugo 导出完成：成功 %d 个，失败 %d 个（目录：%s，详见 *Messages*）"
                   success-count (length failed-files) target-dir)
        (message "Hugo 导出完成：成功导出 %d 个 Org 文件（目录：%s）"
                 success-count target-dir)))))

;;;###autoload
(defun my/export-current-dir-orgs-to-hugo (&optional non-recursive)
  "使用 `org-hugo-export-to-md' 递归导出当前 buffer 同级目录及子目录下的所有 Org 文件。
默认递归查找并导出；使用前缀参数 `C-u' 时仅导出当前同级目录。"
  (interactive "P")
  (let ((dir (if buffer-file-name
                 (file-name-directory buffer-file-name)
               default-directory)))
    (unless (and dir (file-directory-p dir))
      (user-error "无法确定当前 buffer 所在目录"))
    (my/org-hugo--export-files-in-dir dir non-recursive)))

;;;###autoload
(defun my/export-dir-orgs-to-hugo (dir &optional non-recursive)
  "补全输入指定目录 DIR，并使用 `org-hugo-export-to-md' 递归导出该目录及子目录下的所有 Org 文件。
默认递归查找并导出；使用前缀参数 `C-u' 时仅导出指定目录当前层级。"
  (interactive
   (list (read-directory-name "选择要导出的 Org 目录: "
                              (if buffer-file-name
                                  (file-name-directory buffer-file-name)
                                default-directory)
                              nil
                              t)
         current-prefix-arg))
  (my/org-hugo--export-files-in-dir dir non-recursive))

;; 快捷键绑定
(global-set-key (kbd "C-c h d") #'my/export-current-dir-orgs-to-hugo)
(global-set-key (kbd "C-c h D") #'my/export-dir-orgs-to-hugo)

(provide 'org-export-with-hugo)
;;; org-export-with-hugo.el ends here
