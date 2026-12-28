# PaperPeek · macOS 14 及以上

通用程序支持 Apple 芯片和 Intel。此开发预览版只有临时签名，未经 Apple 公证，系统可能阻止启动。请从[项目发布页](https://github.com/TudouXiang/PaperPeek/releases)下载。在终端运行 `shasum -a 256 PaperPeek-macos-universal.zip`，与同一版本的 `SHA256SUMS.txt` 对照。

## 启动和授权

退出旧版，解压后将 `PaperPeek.app` 放入「应用程序」。打开后从菜单栏的双页图标选择「检查预览权限」。屏幕录制用于显示指定窗口，辅助功能用于拦截预览内的鼠标操作。可在「系统设置 → 隐私与安全性」中管理这两项授权，按系统提示重新打开程序。

## 试用

1. 用不含敏感信息的窗口显示几行文字。在它上方打开文本编辑器，输入几个字，保留插入点。下层窗口不可最小化。
2. 将鼠标移到文字上方，按住 **Control + Option + P**。要自己控制折角，按住快捷键，从任一角按住左键向内拖。松开组合键即可恢复。
3. 在露出的区域双指横滑一次或按鼠标中键固定。松开所有快捷键，继续在编辑器中输入。将指针留在预览上，用滚轮或双指纵向滚动逐层查看。按 **Esc** 或单击预览收起。

在菜单栏的「快捷键与设置」中，Ctrl 代表 Control，Alt 代表 Option。排除名单使用应用的 bundle ID，以英文逗号分隔。需要退出时使用菜单栏的「退出 PaperPeek」。

程序只在本地显示预览，待机不采集，不保存或上传画面。系统提供的禁止捕获信号因版本和应用而异，请主动排除敏感应用。构建机只做不需授权的检查，真机授权和桌面交互仍需验证。

[项目主页](https://github.com/TudouXiang/PaperPeek) · [验收记录](https://github.com/TudouXiang/PaperPeek/blob/main/docs/acceptance.md)
