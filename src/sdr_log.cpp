#include "sdr_log.h"

#include <cstdarg>
#include <cstdio>
#include <cwchar>
#include <mutex>
#include <string>

namespace
{
    constexpr ULONGLONG kMaxLogBytes = 512 * 1024;
    constexpr size_t kMaxMessageChars = 2048;
    constexpr size_t kMaxLineChars = kMaxMessageChars + 128;
    constexpr size_t kMaxUtf8Bytes = kMaxLineChars * 3;

    std::mutex g_mutex;
    std::wstring g_overridePath;
    std::wstring g_logPath;
    HANDLE g_file = INVALID_HANDLE_VALUE;
    ULONGLONG g_size = 0;
    bool g_disabled = false;
    bool g_initialized = false;

    std::wstring DefaultLogPath()
    {
        wchar_t base[MAX_PATH]{};
        DWORD length = GetEnvironmentVariableW(L"LOCALAPPDATA", base, MAX_PATH);
        std::wstring dir;
        if (length > 0 && length < MAX_PATH)
        {
            dir.assign(base, length);
            if (!dir.empty() && dir.back() != L'\\')
            {
                dir += L'\\';
            }
            dir += L"SdrBrightnessTray";
        }
        else
        {
            wchar_t temp[MAX_PATH]{};
            const DWORD tempLength = GetTempPathW(MAX_PATH, temp);
            if (tempLength == 0 || tempLength >= MAX_PATH)
            {
                return L"";
            }
            dir.assign(temp, tempLength);
            if (!dir.empty() && dir.back() != L'\\')
            {
                dir += L'\\';
            }
            dir += L"SdrBrightnessTray";
        }
        CreateDirectoryW(dir.c_str(), nullptr);
        return dir + L"\\SdrTray.log";
    }

    void OpenLocked()
    {
        g_file = CreateFileW(
            g_logPath.c_str(),
            FILE_APPEND_DATA,
            FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
            nullptr,
            OPEN_ALWAYS,
            FILE_ATTRIBUTE_NORMAL,
            nullptr);
        g_size = 0;
        if (g_file == INVALID_HANDLE_VALUE)
        {
            g_disabled = true;
            return;
        }

        LARGE_INTEGER size{};
        if (GetFileSizeEx(g_file, &size) && size.QuadPart > 0)
        {
            g_size = static_cast<ULONGLONG>(size.QuadPart);
        }
        else
        {
            // 新建文件时写入 UTF-8 BOM，保证旧版记事本也能正确显示中文。
            const BYTE bom[3] = {0xEF, 0xBB, 0xBF};
            DWORD written = 0;
            WriteFile(g_file, bom, sizeof(bom), &written, nullptr);
            g_size = written;
        }
    }

    void EnsureOpenLocked()
    {
        if (g_file != INVALID_HANDLE_VALUE || g_disabled)
        {
            return;
        }
        if (!g_initialized)
        {
            g_initialized = true;
            wchar_t flag[8]{};
            const DWORD flagLength = GetEnvironmentVariableW(L"SDRTRAY_NO_LOG", flag, 8);
            if (flagLength > 0 && flag[0] == L'1')
            {
                g_disabled = true;
                return;
            }
        }

        g_logPath = g_overridePath.empty() ? DefaultLogPath() : g_overridePath;
        if (g_logPath.empty())
        {
            g_disabled = true;
            return;
        }
        OpenLocked();
    }

    void RotateLocked()
    {
        CloseHandle(g_file);
        g_file = INVALID_HANDLE_VALUE;
        if (!g_logPath.empty())
        {
            const std::wstring archive = g_logPath + L".1";
            MoveFileExW(g_logPath.c_str(), archive.c_str(), MOVEFILE_REPLACE_EXISTING);
        }
        OpenLocked();
    }

    void WriteLine(const wchar_t* level, const wchar_t* format, va_list args)
    {
        std::lock_guard<std::mutex> lock(g_mutex);
        EnsureOpenLocked();
        if (g_disabled || g_file == INVALID_HANDLE_VALUE)
        {
            return;
        }
        if (g_size >= kMaxLogBytes)
        {
            RotateLocked();
            if (g_disabled || g_file == INVALID_HANDLE_VALUE)
            {
                return;
            }
        }

        SYSTEMTIME now{};
        GetLocalTime(&now);

        wchar_t message[kMaxMessageChars]{};
        _vsnwprintf_s(message, kMaxMessageChars, _TRUNCATE, format, args);

        wchar_t line[kMaxLineChars]{};
        const int length = swprintf_s(
            line,
            L"[%04u-%02u-%02u %02u:%02u:%02u.%03u] [%ls] [pid=%lu tid=%lu] %ls\r\n",
            now.wYear,
            now.wMonth,
            now.wDay,
            now.wHour,
            now.wMinute,
            now.wSecond,
            now.wMilliseconds,
            level,
            GetCurrentProcessId(),
            GetCurrentThreadId(),
            message);
        if (length <= 0)
        {
            return;
        }

        char utf8[kMaxUtf8Bytes]{};
        const int utf8Length = WideCharToMultiByte(
            CP_UTF8,
            0,
            line,
            length,
            utf8,
            static_cast<int>(sizeof(utf8)),
            nullptr,
            nullptr);
        if (utf8Length <= 0)
        {
            return;
        }

        DWORD written = 0;
        if (WriteFile(g_file, utf8, static_cast<DWORD>(utf8Length), &written, nullptr))
        {
            g_size += written;
        }
    }
}

namespace sdr::log
{
    void Info(const wchar_t* format, ...)
    {
        va_list args;
        va_start(args, format);
        WriteLine(L"I", format, args);
        va_end(args);
    }

    void Warn(const wchar_t* format, ...)
    {
        va_list args;
        va_start(args, format);
        WriteLine(L"W", format, args);
        va_end(args);
    }

    void Error(const wchar_t* format, ...)
    {
        va_list args;
        va_start(args, format);
        WriteLine(L"E", format, args);
        va_end(args);
    }

    void SetLogFileForTesting(const wchar_t* path)
    {
        std::lock_guard<std::mutex> lock(g_mutex);
        if (g_file != INVALID_HANDLE_VALUE)
        {
            CloseHandle(g_file);
            g_file = INVALID_HANDLE_VALUE;
        }
        g_overridePath = path ? path : L"";
        g_initialized = false;
        g_disabled = false;
        g_size = 0;
    }
}
