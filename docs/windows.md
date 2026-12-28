# PaperPeek · Windows 11 x64

这是未签名的便携预览版。请从[项目发布页](https://github.com/TudouXiang/PaperPeek/releases)下载，在 PowerShell 中用 `Get-FileHash .\PaperPeek-windows-x64.zip -Algorithm SHA256` 计算摘要，与同一版本的 `SHA256SUMS.txt` 对照。先从托盘退出旧版，再解压运行 `PaperPeek.exe`。无需管理员权限。

## 在练习窗口试用

首次启动时点击「打开练习」。以后可右键单击托盘图标，或运行 `PaperPeek.exe --demo`。

1. 让光标留在「地址」输入框，将鼠标移到右侧蓝绿色区域中央。按住 **Ctrl + Alt + P**，看下层的虚构地址和时钟。
2. 按一下中键，或在露出的区域用触控板双指横滑。固定后松开快捷键，在左侧直接输入。指针留在预览上，向下滚动查看门牌号，向上滚动返回。
3. 按 **Esc** 或单击预览收起。也可以在按住快捷键时从任意一角按住左键向内拖动，松开快捷键恢复。关闭任意练习窗口即可结束练习。

## 使用自己的窗口

让两个窗口在要看的位置重叠，下层窗口保持打开。将插入点放在上层文档中，只移动鼠标，再按快捷键。下层内容会按它原来的位置显示。已最小化、停止刷新、受系统保护或已排除的窗口可能没有可用的预览。

左键单击托盘图标进入设置，修改快捷键、恢复时长和排除名单后保存。按英文逗号分隔进程名，例如 `private.exe, meeting.exe`。配置保存在 `%LOCALAPPDATA%\PaperPeek\settings.ini`。右键菜单中可退出。

程序待机不采集画面，不保存或上传预览。共享屏幕时别人可能看到露出的内容。建议排除敏感应用。请勿在反馈中包含个人地址或真实聊天内容。

[项目主页](https://github.com/TudouXiang/PaperPeek) · [验收记录](https://github.com/TudouXiang/PaperPeek/blob/main/docs/acceptance.md)
