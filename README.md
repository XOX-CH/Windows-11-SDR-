# Windows 11 SDR 亮度

一款常驻托盘的 Windows 11 小工具：直接调节 HDR 显示器的 **SDR 内容亮度**，不用再翻系统设置里的多层菜单。

> 本项目由 **DeepSeek** 制作。

## 功能

- 托盘常驻，左键弹出亮度面板，拖动滑块或滚动滚轮即可调节（0–100%）
- 通过 DisplayConfig 直接写入显示器 SDR white level，效果与系统「SDR 内容亮度」设置完全一致
- 多显示器支持：分别调节，或一键同步全部显示器
- 护眼模式：开关 + 0–100% 暖色强度，按开尔文色温建模（6500K–3400K），Gamma 校色实现；开启时自动关闭系统夜间模式；退出程序后暖色保持生效，下次启动直接沿用；可在右键菜单开关 LUT 抖动
- 亮度渐变（右键菜单可开关）：拖动滑块、滚轮 / 快捷键调节亮度时按显示器刷新率逐帧平滑过渡，使用浮点 DWM SDR Boost 逐帧插值并同步连续写入系统白点，不改 Gamma、无阶梯色带
- 全局快捷键：`Ctrl+Alt+B` 显示/隐藏面板，`Ctrl+Alt+↑` / `Ctrl+Alt+↓` 以 5% 步进调节
- 面板背景支持深色 / 浅色 / 跟随系统（右键菜单切换），DWM 亚克力材质、圆角窗口与滑动动画，支持高 DPI
- 界面动效按显示器刷新率同步（DwmFlush 帧驱动，最高跟随 160Hz+）：悬停/按压、护眼开关、Toast、菜单与显示器控制面板滑入、读取转圈；滑条单色圆点 + 对比填充轨；强调色自动匹配系统 AccentPalette 并满足 AA 对比度；支持高对比度主题与远程桌面/节电模式纯色降级
- 显示器控制（DDC/CI）：亮度、对比度、RGB 增益、色彩预设；首次打开自动备份，可一键还原，恢复出厂类命令永不发送
- 开机自启（首次运行自动开启，可在菜单关闭）、单实例运行
- 纯 Win32 + C++20 编写，静态链接，单个 exe 无运行时依赖

## 使用

1. 下载 [bin/SdrTray.exe](bin/SdrTray.exe)，或前往 [Releases](../../releases) 下载最新版
2. 双击运行，托盘出现图标
3. 左键图标打开面板并拖动滑块；右键图标打开菜单（同步所有显示器 / 显示器控制 / 开机时启动 / 打开显示设置 / 退出）

面板只列出已开启 HDR 的显示器 —— SDR 内容亮度是 HDR 模式下的概念，HDR 关闭时没有可调项。

## 从源码构建

需要 Visual Studio 的 MSVC C++ 生成工具与 Windows SDK（x64）。脚本会自动定位工具链，无需手动打开开发者命令行：

```powershell
.\build.ps1
```

产物为 `bin\SdrTray.exe`。加 `-Clean` 可先清理 `obj` 与 `bin` 目录。

运行单元测试（覆盖 SDR 换算、色温与 Gamma Ramp 计算、夜间模式 Bond 解析、DDC 能力串解析与诊断日志）：

```powershell
.\test.ps1
```

代码签名（可选）：设置 `SDR_SIGN_THUMBPRINT`（证书已装入证书存储）或 `SDR_SIGN_PFX` + `SDR_SIGN_PFX_PASSWORD` 后，脚本会用 `signtool` 对产物做 SHA-256 时间戳签名。

开源发布计划通过 [SignPath Foundation](https://signpath.org/) 提供的免费 OV 级签名：`.github/workflows/build-sign.yml` 会在 GitHub 托管代理上构建并提交签名请求。审批通过后配置仓库 Secret `SIGNPATH_API_TOKEN` 与变量 `SIGNPATH_ORGANIZATION_ID` / `SIGNPATH_PROJECT_SLUG` / `SIGNPATH_SIGNING_POLICY_SLUG` 即可启用；未配置时工作流只产出未签名构建。

## 代码结构

- `src/main.cpp`：程序入口、全局状态与显示器亮度读写
- `src/app_internal.h`：UI 模块共享的类型、常量与跨模块声明
- `src/theme.cpp`：设置注册表、配色、字体与亚克力窗口属性
- `src/ui_text.cpp`：GDI 缓冲、背景模糊、抗锯齿绘制与 DirectWrite 文本渲染
- `src/panel.cpp`：主面板布局/绘制/动画、托盘图标、热键与主窗口过程
- `src/menu.cpp`：自绘弹出菜单
- `src/monitor.cpp`：显示器控制（DDC/CI）面板
- `src/eye_care.cpp`：护眼模式（色温 Gamma Ramp、夜间模式联动）
- `src/startup.cpp`：开机自启（计划任务与 Run 键回退）
- `src/color_temp.*`、`src/night_light.*`、`src/ddc_caps.*`、`src/display_config.*`、`src/monitor_ddc.*`、`src/sdr_log.*`：纯逻辑与系统服务模块
- `tests/`：单元测试

## 诊断日志

程序会把关键运行事件写入 `%LOCALAPPDATA%\SdrBrightnessTray\SdrTray.log`（单文件超过 512 KB 自动轮换为 `SdrTray.log.1`），包括启动/退出、亮度写入失败、DDC 读写与还原结果、热键注册失败等。反馈问题时附上该文件即可；设置环境变量 `SDRTRAY_NO_LOG=1` 可关闭日志。

## 环境要求

- Windows 11 64 位（Windows 10 未验证）
- 显示器需开启 HDR

## 许可证

[MIT](LICENSE)
