<p align="center">
  <img src="assets/paperpeek.svg" width="96" height="96" alt="">
</p>
<h1 align="center">PaperPeek</h1>
<p align="center">掀开当前窗口的一角，看一眼下面的内容，继续在原处打字。</p>

[![Desktop builds](https://github.com/TudouXiang/PaperPeek/actions/workflows/desktop.yml/badge.svg)](https://github.com/TudouXiang/PaperPeek/actions/workflows/desktop.yml)
[![Preview 7](https://img.shields.io/badge/PaperPeek-preview%207-006f64)](https://github.com/TudouXiang/PaperPeek/releases/tag/v0.1.0-preview.7)
[![X11 Preview 8](https://img.shields.io/badge/X11-preview%208-255b72)](https://github.com/TudouXiang/PaperPeek/releases/tag/x11-v0.1.0-preview.8)

**开发预览版** · Windows 11、Linux X11、GNOME 48 Wayland、macOS 14+。Windows 版内置练习，可先试着边看消息边填写地址。其他平台请先使用无敏感信息的窗口。

![Windows 练习示意图。左侧保留输入光标，右侧掀开纸张露出下层的示例地址和时钟。](docs/practice.png)

*用 Windows 练习窗口和程序的纸张绘制代码生成的示意图。地址为虚构内容。*

## 下载开发预览版

| 平台 | 安装和运行 |
| --- | --- |
| [Windows 11 x64 便携包](https://github.com/TudouXiang/PaperPeek/releases/download/v0.1.0-preview.7/PaperPeek-windows-x64.zip) | 先从托盘退出旧版。解压，打开 `PaperPeek.exe`，点击「打开练习」。程序未签名。[Windows 使用指南](docs/windows.md) |
| [Linux X11 x64 压缩包](https://github.com/TudouXiang/PaperPeek/releases/download/x11-v0.1.0-preview.8/PaperPeek-linux-x11-x64.tar.gz) | 退出旧版，解压后运行 `./PaperPeek/bin/paperpeek`。基于 Ubuntu 24.04 构建，较老系统建议从源码编译。[X11 使用指南](docs/linux-x11.md) |
| [Linux GNOME 48 Wayland 扩展](https://github.com/TudouXiang/PaperPeek/releases/download/v0.1.0-preview.7/PaperPeek-gnome-48-wayland.zip) | 仅适用于 GNOME Shell 48。保留 ZIP，按下方说明安装。该扩展在桌面合成器内运行。 |
| [macOS 14+ 通用包](https://github.com/TudouXiang/PaperPeek/releases/download/v0.1.0-preview.7/PaperPeek-macos-universal.zip) | 适用于 Apple 芯片和 Intel。将 `PaperPeek.app` 放入「应用程序」。仅有临时签名，未经 Apple 公证，系统可能阻止打开。[macOS 使用指南](docs/macos.md) |

**预览版 7**　按住快捷键后，直接用左键拖动卷边或露出的内容。向内拉大，往边缘缩小。下方有多扇窗口时，较小窗口周围会显示更深一层的内容。详见[多窗口与拖动测试](docs/acceptance.md#预览版-7-多窗口与拖动)。

**X11 预览版 8**　长按快捷键调整范围时，按键自动重复曾使固定的预览提前收起。Linux X11 用户请选用上表的修复版。其他平台继续使用预览版 7。见[三窗口实测对照](docs/acceptance.md#x11-预览版-8-长按固定)。

下载后请按平台校验 SHA-256。使用 [Windows、GNOME 48、macOS 校验文件](https://github.com/TudouXiang/PaperPeek/releases/download/v0.1.0-preview.7/SHA256SUMS.txt)或 [X11 校验文件](https://github.com/TudouXiang/PaperPeek/releases/download/x11-v0.1.0-preview.8/SHA256SUMS.txt)，核对对应文件名所在行。

查看[测试范围、实测数据和复验方法](docs/acceptance.md)，包括 [Word 输入](docs/acceptance.md#word-输入)与 [X11 连续操作](docs/acceptance.md#x11-连续操作)。

## 用半分钟试一遍

在 Windows 上运行 `PaperPeek.exe --demo`，也可以在托盘图标的右键菜单中选择「打开练习」。三个原生窗口会重叠打开。

1. 让光标留在「地址」输入框里，把鼠标移到右侧蓝绿色区域中央。
2. 按住 **Ctrl + Alt + P**，查看下面的收件地址和跳动的时钟。继续按住快捷键，在露出的内容上按住左键，向左拉大，向右缩小。松开左键保留当前范围。
3. 按一下鼠标中键，或在预览上用触控板双指横滑一次。固定后松开所有快捷键。在原输入框直接输入地址。把指针留在预览上，向下滚动查看门牌号，向上滚动返回消息。
4. 按 **Esc** 收起。关闭任意一个练习窗口即可结束练习。内容只在内存中保留。

实际使用时，先在前台文档中定位插入点，将指针移到想看的位置。下层普通窗口按原有位置和层级一起显示。比如消息窗口只占中间一块，上下两侧会显示它后面的应用。没有窗口覆盖的空隙用底色填充，不采集桌面壁纸或图标。最小化、隐藏或自行暂停刷新的应用可能无法提供实时内容。

<details>
<summary>查看三扇窗口重叠时的实测画面</summary>

![左侧寄件单保留输入光标，右侧同时露出蓝色消息窗口和位于其后的绿色便笺](docs/stack-typing.png)

这是在 Linux X11 隔离桌面运行的三扇测试窗口。固定后仍能在左侧原输入框里补上门牌号。所有内容均为虚构数据。

</details>

## 操作

| 动作 | 操作方式 |
| --- | --- |
| 快速查看 | 将鼠标移到当前窗口内，按住快捷键。最近的边缘自动掀起。 |
| 调整预览 | 按住快捷键，在卷边或露出的内容上按住左键。向窗口内拉大，向边缘缩小，可重复拉动。 |
| 自由掀角 | 按住快捷键，从任意一角按住鼠标左键向内拖。 |
| 恢复 | 松开快捷键。默认恢复动画为 200 毫秒。 |
| 固定 | 掀开期间按中键，然后松开快捷键。固定后仍可拖动浅色纸背调整范围。 |
| 查看其他层 | 在预览上向下滚动，逐层掀开下方窗口。向上滚动逐层放回。 |
| 收起固定预览 | 按 Esc 或在预览内单击左键。点击由预览处理。 |

**触控板**　从预览版 3 起，按住快捷键后，在已经露出的区域双指向左或向右横滑一次即可固定。松开快捷键，双指纵向滚动逐层查看。要收起，可以按 Esc，也可以在横向滚动完全停止约半秒后再横滑一次。横向滚轮也可用。预览版 1 和 2 请使用中键固定。

此功能使用系统发送给应用的横向滚动事件。如果设备驱动将手势转换为浏览器前进、后退或其他系统操作，PaperPeek 可能收不到事件。先用练习窗口验证当前设备的行为。

长按收起时先松开鼠标再进行下一次操作。Windows、macOS 和 GNOME 为防止鼠标断开后一直等待，会在收起约 10 秒后强制清理。超长按压时原应用仍可能收到松开事件。

## 平台与设置

- **Windows 11**　首次启动显示中文设置窗口。点击托盘图标可随时更改快捷键、恢复时长及要排除的进程名。右键可退出。配置文件位于 `%LOCALAPPDATA%\PaperPeek\settings.ini`。支持 `--settings`、`--demo` 和 `--background`。
- **Linux X11**　在 X11 会话运行 `paperpeek`。修改 `$XDG_CONFIG_HOME/paperpeek/settings.ini`，默认是 `~/.config/paperpeek/settings.ini`，保存即重新加载。排除项使用 WM_CLASS。终端按 Ctrl + C 退出。详见[启动与设置](docs/linux-x11.md)。
- **Linux GNOME 48 Wayland**　使用独立的 Shell 扩展和中文设置页，排除项使用应用 ID 或窗口类名。仅在 GNOME Shell 48.7 的嵌套 Wayland 桌面实测。KDE Plasma 及其他 Wayland 合成器尚无对应后端。
- **macOS 14+**　通过菜单栏进入设置。Ctrl 对应 Control，Alt 对应 Option。预览需要屏幕录制和辅助功能授权。排除项使用应用的 bundle ID。此后端需要真机交互验证。

Windows 和 X11 的配置示例使用 UTF-8，排除项以英文逗号分隔。

```ini
hotkey=Ctrl+Alt+P
restore_ms=200
exclude=
```

快捷键应含 Ctrl 或 Alt，可选 Shift，搭配英文字母、数字或系统可用功能键。保留 F12 和 Alt + F4。修改时先注册新组合，检测到冲突会保留旧快捷键。系统或应用自己的局部快捷键未必能提前检测。恢复时长可设为 150 至 250 毫秒。

### 安装 GNOME 48 扩展

在下载目录打开终端，确认 `gnome-shell --version` 显示 48.x，且 `echo "$XDG_SESSION_TYPE"` 显示 `wayland`。请先核对下载包，扩展拥有与 GNOME Shell 相同的桌面访问权限。

```sh
gnome-extensions install ./PaperPeek-gnome-48-wayland.zip
```

从早期版本升级时，先停用扩展，再运行 `gnome-extensions install --force ./PaperPeek-gnome-48-wayland.zip`。保存工作后注销并重新登录，使 Shell 识别新扩展。然后运行以下命令，或在「扩展」应用中启用 PaperPeek 并打开设置。

```sh
gnome-extensions enable paperpeek@tudouxiang.github.io
gnome-extensions prefs paperpeek@tudouxiang.github.io
```

需要停用时运行 `gnome-extensions disable paperpeek@tudouxiang.github.io`。停用后可用 `gnome-extensions uninstall paperpeek@tudouxiang.github.io` 卸载。无需同时运行 X11 程序。

## 隐私与边界

PaperPeek 在本机运行。待机时不采集画面，预览结束时释放窗口图像资源。程序没有网络上传、录屏、音频录制或保存预览图片的功能。Windows 练习中输入的内容不会写入配置。

遇到系统报告的捕获限制、已排除的窗口或无效的来源会停止选择或关闭预览。各平台提供的保护信号不同，无法保证识别所有受保护内容。建议把敏感应用加入排除名单。在共享屏幕或直播时，其他人也可能看到预览。

## 构建与验证

三个原生程序需要 CMake 3.20+ 和支持 C++20 的编译器。GNOME 扩展单独打包。

**Windows** 使用 Visual Studio 的「使用 C++ 的桌面开发」工作负载，或安装 MinGW-w64。在项目根目录运行以下命令。使用 MinGW 时可在第一条命令中加 `-G "MinGW Makefiles" -DCMAKE_BUILD_TYPE=Release`。

```powershell
cmake -S . -B build
cmake --build build --config Release --parallel
ctest --test-dir build -C Release --output-on-failure
cmake --install build --config Release --prefix dist
.\dist\PaperPeek.exe --demo
```

**Ubuntu / Debian X11** 需要 XComposite、Render、Shape。建议同时安装 XDamage，静止预览可以按需刷新。Xvfb、xauth 和 libXtst 用于隔离的桌面集成测试。

```sh
sudo apt install build-essential cmake libx11-dev libxcomposite-dev libxdamage-dev libxrender-dev libxext-dev xvfb xauth libxtst-dev
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build --parallel
ctest --test-dir build --output-on-failure
./build/paperpeek
```

**GNOME Shell 48** 在安装了 `gnome-extensions` 和 `glib-compile-schemas` 的环境运行 `sh scripts/pack-gnome.sh`。生成物位于 `dist/`。也可直接在 Linux Docker 中完成打包、安装和[隔离桌面测试](docs/acceptance.md#gnome-48-wayland)。

**macOS** 使用带 macOS 14 或更新 SDK 的 Xcode 工具链。

```sh
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build --parallel
ctest --test-dir build --output-on-failure
open build/PaperPeek.app
```

Windows 的桌面测试会短暂显示小块测试色板，需要可交互桌面。测试只使用专门创建的示例窗口。macOS 的启动自检不请求系统权限。

## 当前范围

本项目处于预览期。已实现快捷键、临时固定、翻层、双指横滑、恢复时长调整和应用排除名单。早期构建已在本机 Word 空白表格中配合模拟消息窗口完成输入验证。预览版 7 在 Windows 原生练习窗口确认了拖动、固定和中文输入。Linux X11 的[隔离桌面复验](docs/acceptance.md#x11-应用和拖动)覆盖 Firefox、终端、视频播放和文件管理器。真实 Word 与微信组合、混合缩放多屏和完整性能指标仍需分平台验收。当前未附开源许可证。

有关覆盖层、输入路由和隐私边界的技术说明，请参阅[实现说明](docs/architecture.md)。
