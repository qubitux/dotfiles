;;; $DOOMDIR/lisp/config-lsp.el --- LSP UI and Corfu completion tuning -*- lexical-binding: t; -*-

;;; LSP UI (Doom `:tools lsp' 内置 lsp-mode / lsp-ui / consult-lsp)

(after! lsp-ui
  ;; --- 1. 保持界面极致干净：关闭所有自动干扰 ---
  (setq lsp-ui-sideline-enable nil          ; 彻底关闭行尾文字提示（防界面杂乱和卡顿）
        lsp-ui-doc-enable t                 ; 启用文档模块（供快捷键调用）
        lsp-ui-doc-show-with-cursor nil     ; 关闭光标停留自动弹窗
        lsp-ui-doc-show-with-mouse nil      ; 关闭鼠标悬停自动弹窗
        lsp-ui-doc-header nil               ; 隐藏顶部冗余的符号标题栏，更紧凑
        lsp-ui-doc-include-signature t      ; 文档内包含完整的函数签名/类型信息
        lsp-ui-doc-max-width 80             ; 限制浮窗最大宽度
        lsp-ui-doc-max-height 20            ; 限制浮窗最大高度
        ;; --- 2. 兼容 GUI 与 Terminal 终端浮窗 ---
        ;; GUI 下用 childframe，Terminal 下自动降级为 overlay 浮窗
        lsp-ui-doc-use-childframe (display-graphic-p)
        ;; 在光标附近弹出（at-point），Terminal 下定位最准确
        lsp-ui-doc-position 'at-point
        lsp-ui-doc-use-webkit nil)

  (map! :map lsp-ui-mode-map
        ;; 手动弹出/关闭文档浮窗（glance 模式：移动光标自动消失）
        "C-c d" #'lsp-ui-doc-glance
        ;; 把焦点切进文档浮窗里滚动阅读、复制代码
        "C-c D" #'lsp-ui-doc-focus-frame
        ;; 原地预览定义与引用（支持终端与 GUI）
        [remap xref-find-definitions] #'lsp-ui-peek-find-definitions
        [remap xref-find-references]  #'lsp-ui-peek-find-references))

;;; Corfu (Doom `:completion (corfu +orderless)')

(after! corfu
  (setq corfu-cycle t                       ; 到达列表首尾时循环
        corfu-auto t                        ; 输入时自动弹出补全框
        corfu-auto-delay 0.15               ; 触发延迟（秒）
        corfu-auto-prefix 2                 ; 输入至少 2 个字符后自动弹出
        corfu-quit-no-match 'separator
        corfu-preview-current nil))         ; 不自动将当前候选项插入 Buffer

;;; config-lsp.el ends here
