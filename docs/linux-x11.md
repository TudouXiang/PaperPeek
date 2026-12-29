# PaperPeek · Linux X11

这个便携包适用于 x86-64 的 X11 桌面。二进制文件使用 Ubuntu 24.04 构建，需要 XComposite、XRender、Shape 和 libXdamage。检测到 XDamage 扩展时，静止预览仅在画面有变化或需要恢复时重绘。若系统较旧，请按[项目主页](https://github.com/TudouXiang/PaperPeek#构建与验证)的说明从源码构建。

## 启动

在解压后的 `PaperPeek` 目录打开终端。先运行 `echo "$XDG_SESSION_TYPE"` 确认会话类型。Wayland 用户请查看[支持的桌面和扩展](https://github.com/TudouXiang/PaperPeek#平台与设置)。在 X11 下运行以下命令，保留终端，退出时按 Ctrl + C。

```sh
./bin/paperpeek
```

## 练习一次

1. 打开一个显示示例文字的窗口。在它上面放一个编辑器，输入几个字，让插入点留在原处。
2. 把鼠标移到编辑器内、示例文字所在的位置，按住 **Ctrl + Alt + P**。在预览区或卷边按住左键，向内拉大，向边缘缩小。松开左键保留当前范围。也可从任意一角向内拖动。
3. 按中键或在预览上横向滚动一次，松开快捷键，再输入几个字。固定后可以继续拖动浅色纸背。按 **Esc** 或单击预览收起。未固定时松开快捷键即可恢复。

下方有多扇窗口时，按原有层级一起显示。小窗口周围能看到更深一层，空隙用深色填充。竖向滚动每次掀开或放回一层。遇到排除项停止向下查找。

X11 预览版 8 修复了长按快捷键时，系统按键重复使固定的预览提前收起或让已关闭的预览重新打开的问题。固定后请松开整组快捷键再打字。再次按下快捷键也能收起固定预览。

## 设置和隐私

首次正常启动会创建配置文件。默认位置为 `~/.config/paperpeek/settings.ini`。指定 `XDG_CONFIG_HOME` 时，使用其下的 `paperpeek/settings.ini`。保存后自动重新加载。快捷键冲突时查看终端提示。

```ini
hotkey=Ctrl+Alt+P
restore_ms=200
exclude=
```

恢复时长可设为 150 至 250 毫秒。`exclude` 接受以英文逗号分隔的窗口类名。运行 `xprop WM_CLASS`，再点选目标窗口，可查看其类名。

预览只在本地合成。X11 缺少通用的禁止捕获信号，请先排除敏感应用。最小化、被隐藏或停止刷新的窗口可能没有实时内容。无合成器时阴影会简化。

[发布页及校验文件](https://github.com/TudouXiang/PaperPeek/releases) · [测试记录和复验方法](https://github.com/TudouXiang/PaperPeek/blob/main/docs/acceptance.md#x11-应用和拖动)
