# 公共路径链接工具函数：根据 dotfiles.mutable 自动选择 out-of-store 软链或 Nix store 链接。
{ config, dotfilesRoot ? ../. }:

let
  cfg = config.dotfiles;
in
{
  # 单个文件链接
  mkLink = relPath:
    if cfg.mutable then
      config.lib.file.mkOutOfStoreSymlink "${cfg.path}/${relPath}"
    else
      dotfilesRoot + "/${relPath}";

  # 目录链接：
  # - mutable = true：整目录软链至 ~/dotfiles/<relPath>（可写、自动追踪新文件）
  # - mutable = false：recursive = true 从 /nix/store 逐文件链接
  mkDirEntry = relPath:
    if cfg.mutable then
      {
        source = config.lib.file.mkOutOfStoreSymlink "${cfg.path}/${relPath}";
      }
    else
      {
        source = dotfilesRoot + "/${relPath}";
        recursive = true;
      };

  # 可执行脚本链接（mutable 模式下保留仓库内 +x 权限；immutable 模式下显式声明 executable = true）
  mkExecEntry = relPath:
    if cfg.mutable then
      {
        source = config.lib.file.mkOutOfStoreSymlink "${cfg.path}/${relPath}";
      }
    else
      {
        source = dotfilesRoot + "/${relPath}";
        executable = true;
      };
}
