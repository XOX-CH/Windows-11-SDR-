#pragma once

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif

#include <windows.h>

#include <atomic>
#include <condition_variable>
#include <cstdint>
#include <map>
#include <mutex>
#include <set>
#include <string>
#include <thread>
#include <vector>

// 可写白名单。0x04/0x05/0x08 等恢复出厂命令永远不会进入任何写入路径。
inline constexpr BYTE kDdcBrightness = 0x10;
inline constexpr BYTE kDdcContrast = 0x12;
inline constexpr BYTE kDdcColorPreset = 0x14;
inline constexpr BYTE kDdcRedGain = 0x16;
inline constexpr BYTE kDdcGreenGain = 0x18;
inline constexpr BYTE kDdcBlueGain = 0x1A;
inline constexpr BYTE kDdcInputSource = 0x60;
inline constexpr BYTE kDdcVendorDc = 0xDC;

inline constexpr BYTE kDdcHorizontalFrequency = 0xAC;
inline constexpr BYTE kDdcVerticalFrequency = 0xAE;
inline constexpr BYTE kDdcSubPixelLayout = 0xB2;
inline constexpr BYTE kDdcTechnology = 0xB6;
inline constexpr BYTE kDdcFirmware = 0xC9;

enum class DdcControlKind
{
    Continuous,
    Choice,
    ReadOnly
};

struct DdcControl
{
    BYTE code = 0;
    std::wstring name;
    DdcControlKind kind = DdcControlKind::ReadOnly;
    DWORD minValue = 0;
    DWORD maxValue = 0;
    DWORD value = 0;
    bool valueKnown = false;
    bool declared = false;
    bool writable = false;
    bool isVendor = false;
    bool readFailed = false;
    bool writeFailed = false;
    std::vector<DWORD> allowedValues;
};

struct DdcMonitor
{
    std::wstring key;
    std::wstring devicePath;
    std::wstring gdiName;
    std::wstring friendlyName;
    int displayNumber = 0;
    bool primary = false;
    bool hdr = false;
    bool ddcAvailable = false;
    bool backupExists = false;
    std::wstring status;
    std::vector<DdcControl> controls;

    DdcControl* Find(BYTE code);
    const DdcControl* Find(BYTE code) const;
};

std::wstring DdcControlName(BYTE code);
std::wstring DdcChoiceLabel(BYTE code, DWORD value);

enum class DdcResultKind
{
    Session,
    Read,
    Write,
    Backup,
    Restore,
    Error
};

struct DdcResult
{
    DdcResultKind kind = DdcResultKind::Error;
    std::wstring monitorKey;
    BYTE code = 0;
    DWORD value = 0;
    bool ok = false;
    bool verified = false;
    bool backupSaved = false;
    int successCount = 0;
    int failCount = 0;
    unsigned generation = 0;
    std::wstring message;
};

// DDC/CI 后端：枚举显示器、解析 MCCS 能力串、读写 VCP、自动备份与还原。
// 所有 DDC I/O 都在内部工作线程执行，结果通过 PostMessage 回到 UI 线程。
class DdcService
{
public:
    bool Start(HWND notifyWindow, UINT resultMessage);
    void Stop();

    // 打开/关闭面板会话：OpenSession 会重新枚举并读取全部控件，首次自动备份。
    void OpenSession();
    void CloseSession();
    void InvalidateSession();

    void RequestReadAll();
    void RequestRead(BYTE code);
    void RequestWrite(const std::wstring& monitorKey, BYTE code, DWORD value, bool urgent, unsigned generation);
    void RequestRestore(const std::wstring& monitorKey);
    // 开机/显示器重新连接后，把用户上次在面板里调好的值重新写回显示器。
    void ApplySavedProfiles();
    void CancelPendingWrites();

    bool TakeResult(DdcResult& out);
    void Snapshot(std::vector<DdcMonitor>& out) const;
    bool HasSession() const;

    static std::wstring MakeStableKey(const std::wstring& devicePath);

private:
    struct PendingWrite
    {
        DWORD value = 0;
        bool urgent = false;
        unsigned generation = 0;
    };

    struct WriteKey
    {
        std::wstring monitorKey;
        BYTE code = 0;

        bool operator<(const WriteKey& other) const
        {
            if (monitorKey != other.monitorKey)
            {
                return monitorKey < other.monitorKey;
            }
            return code < other.code;
        }
    };

    void WorkerLoop();
    void EnumerateSession();
    void ReadAllControls();
    void ReadControl(const std::wstring& monitorKey, BYTE code);
    void WriteControl(const WriteKey& key, const PendingWrite& write);
    void RestoreBackup(const std::wstring& monitorKey);
    void ApplyProfiles();

    bool SaveBackupIfAbsent(DdcMonitor& monitor);
    bool LoadBackupValues(const std::wstring& key, std::map<BYTE, DWORD>& values) const;
    bool SaveProfileValue(const std::wstring& monitorKey, BYTE code, DWORD value);
    bool LoadProfileValues(const std::wstring& monitorKey, std::map<BYTE, DWORD>& values) const;
    void SaveProfileSnapshot(const std::wstring& monitorKey);

    void PostResult(const DdcResult& result);
    void UpdateControlValue(const std::wstring& monitorKey, BYTE code, DWORD value, bool writeFailed);
    HANDLE OpenMonitorHandle(const std::wstring& gdiName) const;
    HANDLE OpenMonitorHandleOnce(const std::wstring& gdiName) const;
    std::wstring GdiNameForKey(const std::wstring& monitorKey) const;

    HWND notifyWindow_ = nullptr;
    UINT resultMessage_ = 0;

    std::thread worker_;
    mutable std::mutex mutex_;
    std::condition_variable cv_;
    bool stop_ = false;
    std::atomic<bool> workerExited_{false};

    bool sessionRequested_ = false;
    bool closeRequested_ = false;
    bool invalidateRequested_ = false;
    bool readAllRequested_ = false;
    std::set<BYTE> readRequests_;
    std::map<WriteKey, PendingWrite> writeRequests_;
    bool restoreRequested_ = false;
    std::wstring restoreKey_;
    bool applyProfileRequested_ = false;

    std::vector<DdcMonitor> monitors_;
    std::vector<DdcResult> results_;
    std::atomic<bool> resultPosted_{false};
    bool hasSession_ = false;
};
