#include "monitor_ddc.h"

#include "ddc_caps.h"
#include "display_config.h"
#include "sdr_log.h"

#include <highlevelmonitorconfigurationapi.h>
#include <lowlevelmonitorconfigurationapi.h>
#include <physicalmonitorenumerationapi.h>

#pragma comment(lib, "dxva2.lib")

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <cwctype>

namespace
{
    constexpr const wchar_t* kStoreRoot = L"Software\\SdrBrightnessTray";
    constexpr const wchar_t* kBackupRoot = L"Software\\SdrBrightnessTray\\MonitorBackup";
    constexpr const wchar_t* kProfileRoot = L"Software\\SdrBrightnessTray\\MonitorProfile";
    constexpr int kReadAttempts = 2;
    constexpr int kWriteAttempts = 3;

    bool IsWritableCode(BYTE code)
    {
        switch (code)
        {
        case kDdcBrightness:
        case kDdcContrast:
        case kDdcColorPreset:
        case kDdcRedGain:
        case kDdcGreenGain:
        case kDdcBlueGain:
        case kDdcInputSource:
        case kDdcVendorDc:
            return true;
        default:
            return false;
        }
    }

    bool IsChoiceCode(BYTE code)
    {
        return code == kDdcColorPreset || code == kDdcInputSource || code == kDdcVendorDc;
    }

    DWORD DefaultMaximum(BYTE code)
    {
        switch (code)
        {
        case kDdcBrightness:
        case kDdcContrast:
        case kDdcRedGain:
        case kDdcGreenGain:
        case kDdcBlueGain:
            return 100;
        case kDdcVendorDc:
            return 255;
        default:
            return 0;
        }
    }

    std::wstring FormatHex(BYTE value)
    {
        wchar_t buffer[8]{};
        swprintf_s(buffer, L"0x%02X", value);
        return buffer;
    }

    std::wstring BackupSubKey(const std::wstring& monitorKey)
    {
        std::wstring path = kBackupRoot;
        path += L"\\";
        path += monitorKey;
        return path;
    }

    std::wstring ProfileSubKey(const std::wstring& monitorKey)
    {
        std::wstring path = kProfileRoot;
        path += L"\\";
        path += monitorKey;
        return path;
    }

    std::wstring BackupValueName(BYTE code)
    {
        wchar_t buffer[16]{};
        swprintf_s(buffer, L"Vcp%02X", code);
        return buffer;
    }

    bool ReadRegString(HKEY key, const wchar_t* name, std::wstring& value)
    {
        DWORD type = 0;
        DWORD size = 0;
        if (RegQueryValueExW(key, name, nullptr, &type, nullptr, &size) != ERROR_SUCCESS ||
            (type != REG_SZ && type != REG_EXPAND_SZ) || size < sizeof(wchar_t))
        {
            return false;
        }

        std::vector<wchar_t> buffer(size / sizeof(wchar_t) + 1, L'\0');
        if (RegQueryValueExW(
                key,
                name,
                nullptr,
                &type,
                reinterpret_cast<BYTE*>(buffer.data()),
                &size) != ERROR_SUCCESS)
        {
            return false;
        }
        value = buffer.data();
        return true;
    }

    bool ReadRegDword(HKEY key, const wchar_t* name, DWORD& value)
    {
        DWORD type = 0;
        DWORD size = sizeof(value);
        return RegQueryValueExW(
                   key,
                   name,
                   nullptr,
                   &type,
                   reinterpret_cast<BYTE*>(&value),
                   &size) == ERROR_SUCCESS &&
               type == REG_DWORD;
    }

    bool WriteRegString(HKEY key, const wchar_t* name, const std::wstring& value)
    {
        return RegSetValueExW(
                   key,
                   name,
                   0,
                   REG_SZ,
                   reinterpret_cast<const BYTE*>(value.c_str()),
                   static_cast<DWORD>((value.size() + 1) * sizeof(wchar_t))) == ERROR_SUCCESS;
    }

    bool WriteRegDword(HKEY key, const wchar_t* name, DWORD value)
    {
        return RegSetValueExW(
                   key,
                   name,
                   0,
                   REG_DWORD,
                   reinterpret_cast<const BYTE*>(&value),
                   sizeof(value)) == ERROR_SUCCESS;
    }

    bool ReadVcpRaw(HANDLE monitor, BYTE code, DWORD& value, DWORD& maximum)
    {
        for (int attempt = 0; attempt < kReadAttempts; ++attempt)
        {
            MC_VCP_CODE_TYPE type = MC_MOMENTARY;
            DWORD current = 0;
            DWORD maxValue = 0;
            if (GetVCPFeatureAndVCPFeatureReply(
                    monitor,
                    code,
                    &type,
                    &current,
                    &maxValue))
            {
                value = current;
                maximum = maxValue;
                return true;
            }
            Sleep(80);
        }
        return false;
    }

    // 写入并尽可能回读校验。返回 false 表示 SetVCPFeature 全部失败；
    // 返回 true 但 verified=false 表示命令已发送、显示器回读不一致（HDR 下常见）。
    bool WriteVcpVerified(
        HANDLE monitor,
        BYTE code,
        DWORD value,
        DWORD& readBack,
        bool& verified,
        int& attempts)
    {
        readBack = 0;
        verified = false;
        attempts = 0;
        bool sent = false;
        const int waitMs = (code == kDdcColorPreset || code == kDdcInputSource) ? 250 : 100;

        for (int attempt = 0; attempt < kWriteAttempts; ++attempt)
        {
            ++attempts;
            if (!SetVCPFeature(monitor, code, value))
            {
                Sleep(120);
                continue;
            }
            sent = true;
            Sleep(waitMs);

            DWORD maximum = 0;
            if (ReadVcpRaw(monitor, code, readBack, maximum))
            {
                const DWORD tolerance = IsChoiceCode(code) ? 0 : 1;
                if ((readBack >= value ? readBack - value : value - readBack) <= tolerance)
                {
                    verified = true;
                    return true;
                }
            }
            Sleep(120);
        }

        DWORD maximum = 0;
        ReadVcpRaw(monitor, code, readBack, maximum);
        return sent;
    }
}

DdcControl* DdcMonitor::Find(BYTE code)
{
    for (DdcControl& control : controls)
    {
        if (control.code == code)
        {
            return &control;
        }
    }
    return nullptr;
}

const DdcControl* DdcMonitor::Find(BYTE code) const
{
    for (const DdcControl& control : controls)
    {
        if (control.code == code)
        {
            return &control;
        }
    }
    return nullptr;
}

std::wstring DdcControlName(BYTE code)
{
    switch (code)
    {
    case kDdcBrightness:
        return L"亮度";
    case kDdcContrast:
        return L"对比度";
    case kDdcColorPreset:
        return L"色彩预设";
    case kDdcRedGain:
        return L"红色增益";
    case kDdcGreenGain:
        return L"绿色增益";
    case kDdcBlueGain:
        return L"蓝色增益";
    case kDdcInputSource:
        return L"输入源";
    case kDdcVendorDc:
        return L"厂商项 0xDC";
    case kDdcHorizontalFrequency:
        return L"行频";
    case kDdcVerticalFrequency:
        return L"场频";
    case kDdcSubPixelLayout:
        return L"子像素布局";
    case kDdcTechnology:
        return L"显示技术";
    case kDdcFirmware:
        return L"固件版本";
    default:
        return L"VCP " + FormatHex(code);
    }
}

std::wstring DdcChoiceLabel(BYTE code, DWORD value)
{
    if (code == kDdcColorPreset)
    {
        switch (value)
        {
        case 0x05:
            return L"6500K";
        case 0x08:
            return L"9300K";
        case 0x0B:
            return L"用户 1";
        case 0x0C:
            return L"用户 2";
        default:
            break;
        }
    }
    else if (code == kDdcInputSource)
    {
        switch (value)
        {
        case 0x0F:
            return L"DP-1";
        case 0x10:
            return L"DP-2";
        case 0x11:
            return L"HDMI-1";
        default:
            break;
        }
    }

    return FormatHex(static_cast<BYTE>(value & 0xFF));
}

std::wstring DdcService::MakeStableKey(const std::wstring& devicePath)
{
    // FNV-1a 64 位：设备路径含反斜杠，不能直接作为注册表子键。
    uint64_t hash = 1469598103934665603ull;
    for (wchar_t ch : devicePath)
    {
        hash ^= static_cast<uint64_t>(static_cast<unsigned>(ch));
        hash *= 1099511628211ull;
    }

    wchar_t buffer[24]{};
    swprintf_s(buffer, L"K%016llX", static_cast<unsigned long long>(hash));
    return buffer;
}

bool DdcService::Start(HWND notifyWindow, UINT resultMessage)
{
    if (worker_.joinable())
    {
        return true;
    }

    notifyWindow_ = notifyWindow;
    resultMessage_ = resultMessage;
    stop_ = false;
    workerExited_ = false;
    worker_ = std::thread(&DdcService::WorkerLoop, this);
    return true;
}

void DdcService::Stop()
{
    {
        std::lock_guard<std::mutex> lock(mutex_);
        stop_ = true;
    }
    cv_.notify_all();

    for (int i = 0; i < 40 && !workerExited_.load(); ++i)
    {
        Sleep(50);
    }

    if (worker_.joinable())
    {
        if (workerExited_.load())
        {
            worker_.join();
        }
        else
        {
            // 进程正在退出，DDC 调用无法抢占式中断；分离线程避免界面卡死。
            worker_.detach();
        }
    }
}

void DdcService::OpenSession()
{
    {
        std::lock_guard<std::mutex> lock(mutex_);
        sessionRequested_ = true;
        closeRequested_ = false;
        invalidateRequested_ = false;
        writeRequests_.clear();
        readRequests_.clear();
    }
    cv_.notify_all();
}

void DdcService::CloseSession()
{
    {
        std::lock_guard<std::mutex> lock(mutex_);
        closeRequested_ = true;
        writeRequests_.clear();
        readRequests_.clear();
        hasSession_ = false;
    }
    cv_.notify_all();
}

void DdcService::InvalidateSession()
{
    {
        std::lock_guard<std::mutex> lock(mutex_);
        invalidateRequested_ = true;
        writeRequests_.clear();
        readRequests_.clear();
        hasSession_ = false;
    }
    cv_.notify_all();
}

void DdcService::RequestReadAll()
{
    {
        std::lock_guard<std::mutex> lock(mutex_);
        readAllRequested_ = true;
    }
    cv_.notify_all();
}

void DdcService::RequestRead(BYTE code)
{
    {
        std::lock_guard<std::mutex> lock(mutex_);
        readRequests_.insert(code);
    }
    cv_.notify_all();
}

void DdcService::RequestWrite(
    const std::wstring& monitorKey,
    BYTE code,
    DWORD value,
    bool urgent,
    unsigned generation)
{
    if (!IsWritableCode(code))
    {
        return;
    }

    {
        std::lock_guard<std::mutex> lock(mutex_);
        WriteKey key{monitorKey, code};
        PendingWrite& pending = writeRequests_[key];
        pending.value = value;
        pending.urgent = urgent || pending.urgent;
        pending.generation = generation;
    }
    cv_.notify_all();
}

void DdcService::RequestRestore(const std::wstring& monitorKey)
{
    {
        std::lock_guard<std::mutex> lock(mutex_);
        restoreRequested_ = true;
        restoreKey_ = monitorKey;
        writeRequests_.clear();
    }
    cv_.notify_all();
}

void DdcService::ApplySavedProfiles()
{
    {
        std::lock_guard<std::mutex> lock(mutex_);
        applyProfileRequested_ = true;
    }
    cv_.notify_all();
}

void DdcService::CancelPendingWrites()
{
    std::lock_guard<std::mutex> lock(mutex_);
    writeRequests_.clear();
    restoreRequested_ = false;
    applyProfileRequested_ = false;
}

bool DdcService::TakeResult(DdcResult& out)
{
    std::lock_guard<std::mutex> lock(mutex_);
    if (results_.empty())
    {
        resultPosted_ = false;
        return false;
    }

    out = std::move(results_.front());
    results_.erase(results_.begin());
    if (results_.empty())
    {
        resultPosted_ = false;
    }
    return true;
}

void DdcService::Snapshot(std::vector<DdcMonitor>& out) const
{
    std::lock_guard<std::mutex> lock(mutex_);
    out = monitors_;
}

bool DdcService::HasSession() const
{
    std::lock_guard<std::mutex> lock(mutex_);
    return hasSession_;
}

void DdcService::PostResult(const DdcResult& result)
{
    std::lock_guard<std::mutex> lock(mutex_);
    results_.push_back(result);
    if (!resultPosted_.exchange(true))
    {
        if (notifyWindow_ && resultMessage_)
        {
            PostMessageW(notifyWindow_, resultMessage_, 0, 0);
        }
    }
}

HANDLE DdcService::OpenMonitorHandle(const std::wstring& gdiName) const
{
    // DDC/CI 枚举偶发失败（显示器忙或驱动未就绪），重试几次再放弃。
    for (int attempt = 0; attempt < 5; ++attempt)
    {
        const HANDLE handle = OpenMonitorHandleOnce(gdiName);
        if (handle)
        {
            return handle;
        }
        Sleep(200);
    }
    return nullptr;
}

HANDLE DdcService::OpenMonitorHandleOnce(const std::wstring& gdiName) const
{
    if (gdiName.empty())
    {
        return nullptr;
    }

    struct Search
    {
        const std::wstring* target = nullptr;
        HANDLE handle = nullptr;
    } search;
    search.target = &gdiName;

    EnumDisplayMonitors(
        nullptr,
        nullptr,
        [](HMONITOR monitor, HDC, LPRECT, LPARAM context) -> BOOL
        {
            auto* search = reinterpret_cast<Search*>(context);
            MONITORINFOEXW info{};
            info.cbSize = sizeof(info);
            if (!GetMonitorInfoW(monitor, &info) ||
                _wcsicmp(info.szDevice, search->target->c_str()) != 0)
            {
                return TRUE;
            }

            DWORD count = 0;
            if (!GetNumberOfPhysicalMonitorsFromHMONITOR(monitor, &count) || count == 0)
            {
                return FALSE;
            }

            std::vector<PHYSICAL_MONITOR> physical(count);
            if (!GetPhysicalMonitorsFromHMONITOR(monitor, count, physical.data()))
            {
                return FALSE;
            }

            search->handle = physical[0].hPhysicalMonitor;
            for (DWORD i = 1; i < count; ++i)
            {
                DestroyPhysicalMonitor(physical[i].hPhysicalMonitor);
            }
            return FALSE;
        },
        reinterpret_cast<LPARAM>(&search));

    return search.handle;
}

std::wstring DdcService::GdiNameForKey(const std::wstring& monitorKey) const
{
    std::lock_guard<std::mutex> lock(mutex_);
    for (const DdcMonitor& monitor : monitors_)
    {
        if (monitor.key == monitorKey)
        {
            return monitor.gdiName;
        }
    }
    return L"";
}

void DdcService::WorkerLoop()
{
    sdr::log::Info(L"DDC 工作线程启动");
    for (;;)
    {
        bool doSession = false;
        bool doClose = false;
        bool doInvalidate = false;
        bool doReadAll = false;
        bool doRestore = false;
        bool doApplyProfile = false;
        std::wstring restoreKey;
        std::set<BYTE> reads;
        std::map<WriteKey, PendingWrite> writes;

        {
            std::unique_lock<std::mutex> lock(mutex_);
            cv_.wait(lock, [this]
            {
                return stop_ || sessionRequested_ || closeRequested_ ||
                       invalidateRequested_ || readAllRequested_ ||
                       !readRequests_.empty() || !writeRequests_.empty() ||
                       restoreRequested_ || applyProfileRequested_;
            });
            if (stop_)
            {
                break;
            }

            doSession = sessionRequested_;
            sessionRequested_ = false;
            doClose = closeRequested_;
            closeRequested_ = false;
            doInvalidate = invalidateRequested_;
            invalidateRequested_ = false;
            doReadAll = readAllRequested_;
            readAllRequested_ = false;
            reads.swap(readRequests_);
            writes.swap(writeRequests_);
            doRestore = restoreRequested_;
            restoreRequested_ = false;
            restoreKey = restoreKey_;
            doApplyProfile = applyProfileRequested_;
            applyProfileRequested_ = false;
        }

        if (doInvalidate)
        {
            std::lock_guard<std::mutex> lock(mutex_);
            monitors_.clear();
            hasSession_ = false;
        }
        if (doSession)
        {
            EnumerateSession();
        }
        if (doReadAll)
        {
            ReadAllControls();
        }

        for (auto& write : writes)
        {
            if (write.second.urgent)
            {
                WriteControl(write.first, write.second);
            }
        }
        for (auto& write : writes)
        {
            if (!write.second.urgent)
            {
                WriteControl(write.first, write.second);
            }
        }

        for (BYTE code : reads)
        {
            std::vector<DdcMonitor> snapshot;
            Snapshot(snapshot);
            for (const DdcMonitor& monitor : snapshot)
            {
                ReadControl(monitor.key, code);
            }
        }

        if (doRestore)
        {
            RestoreBackup(restoreKey);
        }

        if (doApplyProfile)
        {
            ApplyProfiles();
        }
    }

    sdr::log::Info(L"DDC 工作线程退出");
    workerExited_ = true;
}

void DdcService::EnumerateSession()
{
    SdrDisplayService displayService;
    const std::vector<SdrDisplay> displays = displayService.GetAllDisplays();

    std::vector<DdcMonitor> monitors;
    monitors.reserve(displays.size());
    bool backupSaved = false;
    sdr::log::Info(
        L"DDC 枚举开始：活动显示器 %llu 个",
        static_cast<unsigned long long>(displays.size()));

    for (const SdrDisplay& display : displays)
    {
        DdcMonitor monitor;
        monitor.gdiName = display.gdiName;
        monitor.devicePath = display.devicePath;
        monitor.friendlyName = display.friendlyName;
        monitor.displayNumber = display.displayNumber;
        monitor.primary = display.isPrimary;
        monitor.hdr = display.hdr;
        monitor.key = MakeStableKey(
            !display.devicePath.empty() ? display.devicePath
                                        : display.gdiName + display.friendlyName);
        std::map<BYTE, DWORD> existingBackup;
        monitor.backupExists = LoadBackupValues(monitor.key, existingBackup);

        const HANDLE handle = OpenMonitorHandle(display.gdiName);
        if (!handle)
        {
            monitor.status = L"未找到物理显示器句柄";
            sdr::log::Warn(L"DDC 枚举：显示器 %ls 未找到物理句柄", monitor.friendlyName.c_str());
            monitors.push_back(std::move(monitor));
            continue;
        }

        DWORD capsLength = 0;
        std::map<BYTE, std::vector<DWORD>> declared;
        bool capsOk = false;
        if (GetCapabilitiesStringLength(handle, &capsLength) &&
            capsLength > 0 && capsLength < 65536)
        {
            std::vector<char> caps(capsLength + 1, '\0');
            if (CapabilitiesRequestAndCapabilitiesReply(
                    handle,
                    caps.data(),
                    static_cast<DWORD>(caps.size())))
            {
                capsOk = sdr::ddc::ParseCapabilities(caps.data(), declared);
            }
        }

        if (!capsOk)
        {
            monitor.status = L"DDC 能力读取失败";
            sdr::log::Warn(L"DDC 枚举：显示器 %ls 能力串读取或解析失败", monitor.friendlyName.c_str());
            DestroyPhysicalMonitor(handle);
            monitors.push_back(std::move(monitor));
            continue;
        }

        monitor.ddcAvailable = true;
        sdr::log::Info(
            L"DDC 可用：%ls（能力项 %llu 个）",
            monitor.friendlyName.c_str(),
            static_cast<unsigned long long>(declared.size()));

        const BYTE writable[] = {
            kDdcBrightness,
            kDdcContrast,
            kDdcColorPreset,
            kDdcRedGain,
            kDdcGreenGain,
            kDdcBlueGain};
        for (BYTE code : writable)
        {
            const auto declaredIt = declared.find(code);
            if (declaredIt == declared.end())
            {
                continue;
            }

            DdcControl control;
            control.code = code;
            control.name = DdcControlName(code);
            control.declared = true;
            control.writable = true;
            control.isVendor = code == kDdcVendorDc;
            control.allowedValues = declaredIt->second;
            control.kind = IsChoiceCode(code) ? DdcControlKind::Choice : DdcControlKind::Continuous;

            if (control.kind == DdcControlKind::Choice && control.allowedValues.empty())
            {
                // 没有离散值列表就无法安全写入，跳过该项。
                continue;
            }

            DWORD value = 0;
            DWORD maximum = 0;
            if (ReadVcpRaw(handle, code, value, maximum))
            {
                control.value = value;
                control.maxValue = maximum != 0 ? maximum : DefaultMaximum(code);
                control.valueKnown = true;
                if (!IsChoiceCode(code) && control.maxValue == 0)
                {
                    control.maxValue = DefaultMaximum(code);
                }
            }
            else
            {
                control.readFailed = true;
                control.maxValue = DefaultMaximum(code);
            }

            monitor.controls.push_back(std::move(control));
        }

        const BYTE infoCodes[] = {
            kDdcHorizontalFrequency,
            kDdcVerticalFrequency,
            kDdcSubPixelLayout,
            kDdcTechnology,
            kDdcFirmware};
        for (BYTE code : infoCodes)
        {
            if (declared.find(code) == declared.end())
            {
                continue;
            }

            DdcControl control;
            control.code = code;
            control.name = DdcControlName(code);
            control.kind = DdcControlKind::ReadOnly;
            control.declared = true;
            control.writable = false;

            DWORD value = 0;
            DWORD maximum = 0;
            if (ReadVcpRaw(handle, code, value, maximum))
            {
                control.value = value;
                control.maxValue = maximum;
                control.valueKnown = true;
            }
            else
            {
                control.readFailed = true;
            }

            monitor.controls.push_back(std::move(control));
        }

        if (SaveBackupIfAbsent(monitor))
        {
            backupSaved = true;
            sdr::log::Info(L"DDC 已自动备份 %ls 的当前设置", monitor.friendlyName.c_str());
        }

        DestroyPhysicalMonitor(handle);
        monitors.push_back(std::move(monitor));
    }

    {
        std::lock_guard<std::mutex> lock(mutex_);
        monitors_ = std::move(monitors);
        hasSession_ = true;
    }

    DdcResult session;
    session.kind = DdcResultKind::Session;
    session.ok = true;
    session.message = displays.empty() ? L"未发现活动显示器" : L"已连接";
    PostResult(session);

    if (backupSaved)
    {
        DdcResult backup;
        backup.kind = DdcResultKind::Backup;
        backup.ok = true;
        backup.backupSaved = true;
        backup.message = L"已自动备份当前显示器设置";
        PostResult(backup);
    }
}

void DdcService::ReadAllControls()
{
    std::vector<std::pair<std::wstring, BYTE>> requests;
    {
        std::lock_guard<std::mutex> lock(mutex_);
        for (const DdcMonitor& monitor : monitors_)
        {
            for (const DdcControl& control : monitor.controls)
            {
                requests.emplace_back(monitor.key, control.code);
            }
        }
    }

    for (const auto& request : requests)
    {
        ReadControl(request.first, request.second);
    }
}

void DdcService::ReadControl(const std::wstring& monitorKey, BYTE code)
{
    const HANDLE handle = OpenMonitorHandle(GdiNameForKey(monitorKey));
    if (!handle)
    {
        sdr::log::Warn(
            L"DDC 读取失败：monitor=%ls code=%ls（显示器句柄不可用）",
            monitorKey.c_str(),
            FormatHex(code).c_str());
        return;
    }

    DWORD maxValue = 0;
    DWORD value = 0;
    const bool ok = ReadVcpRaw(handle, code, value, maxValue);
    DestroyPhysicalMonitor(handle);
    if (!ok)
    {
        sdr::log::Warn(
            L"DDC 读取失败：monitor=%ls code=%ls",
            monitorKey.c_str(),
            FormatHex(code).c_str());
    }

    {
        std::lock_guard<std::mutex> lock(mutex_);
        for (DdcMonitor& monitor : monitors_)
        {
            if (monitor.key != monitorKey)
            {
                continue;
            }
            DdcControl* control = monitor.Find(code);
            if (!control)
            {
                break;
            }
            if (ok)
            {
                control->value = value;
                control->valueKnown = true;
                control->readFailed = false;
                if (maxValue != 0)
                {
                    control->maxValue = maxValue;
                }
            }
            else
            {
                control->readFailed = true;
            }
            break;
        }
    }

    DdcResult result;
    result.kind = DdcResultKind::Read;
    result.monitorKey = monitorKey;
    result.code = code;
    result.value = value;
    result.ok = ok;
    result.message = ok ? L"" : L"读取失败";
    PostResult(result);
}

void DdcService::WriteControl(const WriteKey& key, const PendingWrite& write)
{
    if (!IsWritableCode(key.code))
    {
        return;
    }

    DWORD target = write.value;
    DWORD maxValue = 0;
    bool writable = false;
    bool exists = false;
    std::vector<DWORD> allowed;
    {
        std::lock_guard<std::mutex> lock(mutex_);
        for (const DdcMonitor& monitor : monitors_)
        {
            if (monitor.key != key.monitorKey)
            {
                continue;
            }
            const DdcControl* control = monitor.Find(key.code);
            if (control)
            {
                exists = true;
                writable = control->writable && control->declared;
                maxValue = control->maxValue;
                allowed = control->allowedValues;
            }
            break;
        }
    }

    if (!exists || !writable)
    {
        return;
    }

    if (IsChoiceCode(key.code))
    {
        if (std::find(allowed.begin(), allowed.end(), target) == allowed.end())
        {
            return;
        }
    }
    else if (maxValue > 0)
    {
        target = std::min<DWORD>(target, maxValue);
    }

    const HANDLE handle = OpenMonitorHandle(GdiNameForKey(key.monitorKey));
    if (!handle)
    {
        DdcResult result;
        result.kind = DdcResultKind::Write;
        result.monitorKey = key.monitorKey;
        result.code = key.code;
        result.ok = false;
        result.generation = write.generation;
        result.message = L"显示器句柄已失效";
        sdr::log::Warn(
            L"DDC 写入失败：monitor=%ls code=%ls target=%lu（显示器句柄已失效）",
            key.monitorKey.c_str(),
            FormatHex(key.code).c_str(),
            target);
        PostResult(result);
        return;
    }

    DWORD readBack = 0;
    bool verified = false;
    int attempts = 0;
    const bool sent = WriteVcpVerified(handle, key.code, target, readBack, verified, attempts);
    DestroyPhysicalMonitor(handle);
    if (!sent)
    {
        sdr::log::Error(
            L"DDC 写入失败：monitor=%ls code=%ls target=%lu attempts=%d",
            key.monitorKey.c_str(),
            FormatHex(key.code).c_str(),
            target,
            attempts);
    }
    else if (!verified)
    {
        sdr::log::Warn(
            L"DDC 写入回读不一致：monitor=%ls code=%ls target=%lu readBack=%lu attempts=%d",
            key.monitorKey.c_str(),
            FormatHex(key.code).c_str(),
            target,
            readBack,
            attempts);
    }

    DdcResult result;
    result.kind = DdcResultKind::Write;
    result.monitorKey = key.monitorKey;
    result.code = key.code;
    result.value = verified ? target : readBack;
    result.ok = sent;
    result.verified = verified;
    result.generation = write.generation;
    if (!sent)
    {
        result.message = L"写入失败";
    }
    else if (!verified)
    {
        result.message = L"已写入，但回读不一致";
    }
    PostResult(result);

    if (verified)
    {
        UpdateControlValue(key.monitorKey, key.code, target, false);
        SaveProfileSnapshot(key.monitorKey);
    }
    else if (sent)
    {
        UpdateControlValue(key.monitorKey, key.code, readBack, true);
    }

    if (verified && (key.code == kDdcColorPreset || key.code == kDdcInputSource))
    {
        ReadAllControls();
    }
}

void DdcService::UpdateControlValue(
    const std::wstring& monitorKey,
    BYTE code,
    DWORD value,
    bool writeFailed)
{
    std::lock_guard<std::mutex> lock(mutex_);
    for (DdcMonitor& monitor : monitors_)
    {
        if (monitor.key != monitorKey)
        {
            continue;
        }
        DdcControl* control = monitor.Find(code);
        if (control)
        {
            control->value = value;
            control->valueKnown = true;
            control->writeFailed = writeFailed;
        }
        break;
    }
}

bool DdcService::SaveBackupIfAbsent(DdcMonitor& monitor)
{
    monitor.backupExists = false;

    HKEY key = nullptr;
    if (RegCreateKeyExW(
            HKEY_CURRENT_USER,
            BackupSubKey(monitor.key).c_str(),
            0,
            nullptr,
            0,
            KEY_READ | KEY_WRITE,
            nullptr,
            &key,
            nullptr) != ERROR_SUCCESS)
    {
        return false;
    }

    std::wstring created;
    if (ReadRegString(key, L"Created", created))
    {
        monitor.backupExists = true;
        RegCloseKey(key);
        return false;
    }

    const BYTE required[] = {
        kDdcBrightness,
        kDdcContrast,
        kDdcColorPreset,
        kDdcRedGain,
        kDdcGreenGain,
        kDdcBlueGain};
    std::map<BYTE, DWORD> values;
    for (BYTE code : required)
    {
        const DdcControl* control = monitor.Find(code);
        if (!control || !control->valueKnown)
        {
            RegCloseKey(key);
            monitor.status = L"部分项目读取失败，未自动备份";
            sdr::log::Warn(
                L"DDC 自动备份跳过：%ls 部分项目读取失败",
                monitor.friendlyName.c_str());
            return false;
        }
        values[code] = control->value;
    }

    SYSTEMTIME now{};
    GetLocalTime(&now);
    wchar_t createdText[64]{};
    swprintf_s(
        createdText,
        L"%04u-%02u-%02u %02u:%02u:%02u",
        now.wYear,
        now.wMonth,
        now.wDay,
        now.wHour,
        now.wMinute,
        now.wSecond);

    bool ok = WriteRegString(key, L"Created", createdText);
    ok = WriteRegString(key, L"FriendlyName", monitor.friendlyName) && ok;
    ok = WriteRegString(key, L"DevicePath", monitor.devicePath) && ok;
    for (const auto& entry : values)
    {
        ok = WriteRegDword(key, BackupValueName(entry.first).c_str(), entry.second) && ok;
    }

    RegCloseKey(key);
    if (!ok)
    {
        sdr::log::Warn(L"DDC 自动备份写入注册表失败：%ls", monitor.friendlyName.c_str());
    }
    monitor.backupExists = ok;
    return ok;
}

bool DdcService::LoadBackupValues(const std::wstring& monitorKey, std::map<BYTE, DWORD>& values) const
{
    values.clear();

    HKEY key = nullptr;
    if (RegOpenKeyExW(
            HKEY_CURRENT_USER,
            BackupSubKey(monitorKey).c_str(),
            0,
            KEY_READ,
            &key) != ERROR_SUCCESS)
    {
        return false;
    }

    std::wstring created;
    const bool exists = ReadRegString(key, L"Created", created);
    if (exists)
    {
        const BYTE codes[] = {
            kDdcBrightness,
            kDdcContrast,
            kDdcColorPreset,
            kDdcRedGain,
            kDdcGreenGain,
            kDdcBlueGain};
        for (BYTE code : codes)
        {
            DWORD value = 0;
            if (ReadRegDword(key, BackupValueName(code).c_str(), value))
            {
                values[code] = value;
            }
        }
    }

    RegCloseKey(key);
    return exists && !values.empty();
}

bool DdcService::SaveProfileValue(
    const std::wstring& monitorKey,
    BYTE code,
    DWORD value)
{
    if (!IsWritableCode(code))
    {
        return false;
    }

    HKEY key = nullptr;
    if (RegCreateKeyExW(
            HKEY_CURRENT_USER,
            ProfileSubKey(monitorKey).c_str(),
            0,
            nullptr,
            0,
            KEY_WRITE,
            nullptr,
            &key,
            nullptr) != ERROR_SUCCESS)
    {
        return false;
    }

    const bool ok = WriteRegDword(key, BackupValueName(code).c_str(), value);
    RegCloseKey(key);
    return ok;
}

bool DdcService::LoadProfileValues(
    const std::wstring& monitorKey,
    std::map<BYTE, DWORD>& values) const
{
    values.clear();

    HKEY key = nullptr;
    if (RegOpenKeyExW(
            HKEY_CURRENT_USER,
            ProfileSubKey(monitorKey).c_str(),
            0,
            KEY_READ,
            &key) != ERROR_SUCCESS)
    {
        return false;
    }

    const BYTE codes[] = {
        kDdcBrightness,
        kDdcContrast,
        kDdcColorPreset,
        kDdcRedGain,
        kDdcGreenGain,
        kDdcBlueGain};
    for (BYTE code : codes)
    {
        DWORD value = 0;
        if (ReadRegDword(key, BackupValueName(code).c_str(), value))
        {
            values[code] = value;
        }
    }

    RegCloseKey(key);
    return !values.empty();
}

void DdcService::SaveProfileSnapshot(const std::wstring& monitorKey)
{
    // 用户在面板里改动任意一项时，把当前全部可写项的读数一起存下来，
    // 这样显示器断电重置后能恢复整套设置，而不只是最后动过的那一项。
    std::vector<std::pair<BYTE, DWORD>> values;
    {
        std::lock_guard<std::mutex> lock(mutex_);
        for (const DdcMonitor& monitor : monitors_)
        {
            if (monitor.key != monitorKey)
            {
                continue;
            }
            for (const DdcControl& control : monitor.controls)
            {
                if (control.writable && control.valueKnown && IsWritableCode(control.code))
                {
                    values.emplace_back(control.code, control.value);
                }
            }
            break;
        }
    }

    for (const auto& entry : values)
    {
        SaveProfileValue(monitorKey, entry.first, entry.second);
    }
}

void DdcService::ApplyProfiles()
{
    SdrDisplayService displayService;
    const std::vector<SdrDisplay> displays = displayService.GetAllDisplays();

    for (const SdrDisplay& display : displays)
    {
        const std::wstring monitorKey = MakeStableKey(
            !display.devicePath.empty() ? display.devicePath
                                        : display.gdiName + display.friendlyName);
        std::map<BYTE, DWORD> values;
        if (!LoadProfileValues(monitorKey, values))
        {
            continue;
        }

        const HANDLE handle = OpenMonitorHandle(display.gdiName);
        if (!handle)
        {
            sdr::log::Warn(
                L"开机恢复设置跳过：%ls 显示器句柄不可用",
                display.friendlyName.c_str());
            continue;
        }
        sdr::log::Info(
            L"开机恢复设置：%ls（%llu 项）",
            display.friendlyName.c_str(),
            static_cast<unsigned long long>(values.size()));

        std::map<BYTE, std::vector<DWORD>> declared;
        DWORD capsLength = 0;
        if (GetCapabilitiesStringLength(handle, &capsLength) &&
            capsLength > 0 && capsLength < 65536)
        {
            std::vector<char> caps(capsLength + 1, '\0');
            if (CapabilitiesRequestAndCapabilitiesReply(
                    handle,
                    caps.data(),
                    static_cast<DWORD>(caps.size())))
            {
                sdr::ddc::ParseCapabilities(caps.data(), declared);
            }
        }

        const BYTE order[] = {
            kDdcColorPreset,
            kDdcRedGain,
            kDdcGreenGain,
            kDdcBlueGain,
            kDdcContrast,
            kDdcBrightness};

        for (BYTE code : order)
        {
            const auto valueIt = values.find(code);
            if (valueIt == values.end())
            {
                continue;
            }

            DWORD target = valueIt->second;
            if (code == kDdcColorPreset)
            {
                const auto allowedIt = declared.find(code);
                if (allowedIt == declared.end() ||
                    std::find(
                        allowedIt->second.begin(),
                        allowedIt->second.end(),
                        target) == allowedIt->second.end())
                {
                    continue;
                }
            }
            else
            {
                target = std::min<DWORD>(target, 100);
            }

            DWORD readBack = 0;
            bool verified = false;
            int attempts = 0;
            DWORD current = 0;
            DWORD currentMax = 0;
            if (ReadVcpRaw(handle, code, current, currentMax) && current == target)
            {
                continue;
            }
            WriteVcpVerified(handle, code, target, readBack, verified, attempts);
            if (!verified)
            {
                sdr::log::Warn(
                    L"开机恢复设置写入未通过回读校验：%ls code=%ls target=%lu",
                    display.friendlyName.c_str(),
                    FormatHex(code).c_str(),
                    target);
            }
        }

        DestroyPhysicalMonitor(handle);
    }
}

void DdcService::RestoreBackup(const std::wstring& monitorKey)
{
    std::map<BYTE, DWORD> values;
    if (!LoadBackupValues(monitorKey, values))
    {
        DdcResult result;
        result.kind = DdcResultKind::Restore;
        result.monitorKey = monitorKey;
        result.ok = false;
        result.message = L"没有可用的备份";
        sdr::log::Warn(L"DDC 还原失败：monitor=%ls 没有可用的备份", monitorKey.c_str());
        PostResult(result);
        return;
    }

    const HANDLE handle = OpenMonitorHandle(GdiNameForKey(monitorKey));
    if (!handle)
    {
        DdcResult result;
        result.kind = DdcResultKind::Restore;
        result.monitorKey = monitorKey;
        result.ok = false;
        result.message = L"显示器句柄已失效";
        sdr::log::Warn(L"DDC 还原失败：monitor=%ls 显示器句柄已失效", monitorKey.c_str());
        PostResult(result);
        return;
    }

    const BYTE order[] = {
        kDdcColorPreset,
        kDdcRedGain,
        kDdcGreenGain,
        kDdcBlueGain,
        kDdcContrast,
        kDdcBrightness};

    int success = 0;
    int failed = 0;
    std::wstring failures;

    for (BYTE code : order)
    {
        const auto valueIt = values.find(code);
        if (valueIt == values.end())
        {
            continue;
        }

        DWORD target = valueIt->second;
        DWORD maxValue = 0;
        std::vector<DWORD> allowed;
        bool writable = false;
        {
            std::lock_guard<std::mutex> lock(mutex_);
            for (const DdcMonitor& monitor : monitors_)
            {
                if (monitor.key != monitorKey)
                {
                    continue;
                }
                const DdcControl* control = monitor.Find(code);
                if (control)
                {
                    writable = control->writable && control->declared;
                    maxValue = control->maxValue;
                    allowed = control->allowedValues;
                }
                break;
            }
        }

        if (!writable)
        {
            ++failed;
            if (!failures.empty())
            {
                failures += L"、";
            }
            failures += DdcControlName(code);
            continue;
        }

        if (IsChoiceCode(code))
        {
            if (std::find(allowed.begin(), allowed.end(), target) == allowed.end())
            {
                ++failed;
                if (!failures.empty())
                {
                    failures += L"、";
                }
                failures += DdcControlName(code);
                continue;
            }
        }
        else if (maxValue > 0)
        {
            target = std::min<DWORD>(target, maxValue);
        }

        DWORD readBack = 0;
        bool verified = false;
        int attempts = 0;
        const bool sent = WriteVcpVerified(handle, code, target, readBack, verified, attempts);
        if (sent && verified)
        {
            ++success;
            UpdateControlValue(monitorKey, code, target, false);
            SaveProfileValue(monitorKey, code, target);
        }
        else
        {
            ++failed;
            if (!failures.empty())
            {
                failures += L"、";
            }
            failures += DdcControlName(code);
        }
    }

    DestroyPhysicalMonitor(handle);
    if (success > 0)
    {
        SaveProfileSnapshot(monitorKey);
    }
    ReadAllControls();

    DdcResult result;
    result.kind = DdcResultKind::Restore;
    result.monitorKey = monitorKey;
    result.ok = failed == 0;
    result.successCount = success;
    result.failCount = failed;
    result.message = failed == 0
        ? L"还原完成"
        : L"还原完成，失败项：" + failures;
    if (failed == 0)
    {
        sdr::log::Info(
            L"DDC 还原完成：monitor=%ls 成功 %d 项",
            monitorKey.c_str(),
            success);
    }
    else
    {
        sdr::log::Warn(
            L"DDC 还原部分失败：monitor=%ls 成功 %d 项，失败 %d 项（%ls）",
            monitorKey.c_str(),
            success,
            failed,
            failures.c_str());
    }
    PostResult(result);
}
