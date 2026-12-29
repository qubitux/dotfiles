;;; $DOOMDIR/lisp/config-org-hugo.el --- ox-hugo and batch/org-id export helpers -*- lexical-binding: t; -*-

;;; ox-hugo (非 Doom 内置包：Doom 25.04 已移除 +hugo flag)

(use-package! ox-hugo
  :after ox
  :config
  (setq org-hugo-base-dir
        (cond
         ;; 判断 WSL：/proc/version 包含 Microsoft 或 WSL
         ((and (eq system-type 'gnu/linux)
               (file-readable-p "/proc/version")
               (string-match-p "Microsoft\\|WSL"
                               (with-temp-buffer
                                 (insert-file-contents "/proc/version")
                                 (buffer-string))))
          "/mnt/d/MyAPP/hugo-blogs-contents")

         ;; 本机及常见 Linux 主机（已修复原配置中 nixos-vmware 括号嵌套错误）
         ((member (system-name) '("xiaoqu" "xiaoqu-archhome" "arch-q" "nixos-vmware"))
          (expand-file-name "~/Blogs/hugo-blogs-contents"))

         ;; 兜底目录
         (t (expand-file-name "~/hugo"))))

  ;; 配置导出 YAML front-matter 格式
  (setq org-hugo-front-matter-format "yaml")

  ;; 注册成对 Hugo shortcodes
  (setq org-hugo-paired-shortcodes
        (string-trim
         (concat org-hugo-paired-shortcodes
                 " note tip important warning caution error callout"))))

;;; 自动维护 org-id 索引 & 目录批量导出 Hugo Markdown
(load! "org/hugo-export-md-by-org-id")
(load! "org/org-export-with-hugo")

;;; config-org-hugo.el ends here
