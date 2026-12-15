#pragma once

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif

#include <windows.h>

// 轻量诊断日志：默认写入 %LOCALAPPDATA%\SdrBrightnessTray\SdrTray.log，
// 单文件超过 512 KB 自动轮换为 SdrTray.log.1。线程安全。
// 设置环境变量 SDRTRAY_NO_LOG=1 可完全关闭。
namespace sdr::log
{
    void Info(const wchar_t* format, ...);
    void Warn(const wchar_t* format, ...);
    void Error(const wchar_t* format, ...);

    // 测试/自检用：重定向日志文件路径（需在首次写日志前调用）。
    void SetLogFileForTesting(const wchar_t* path);
}
