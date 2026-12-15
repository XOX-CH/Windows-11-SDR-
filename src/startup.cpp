// 开机自启：计划任务与 Run 键回退。
#include "app_internal.h"

namespace sdr::app
{

    bool RunHiddenCommand(const std::wstring& commandLine)
    {
        std::wstring command = commandLine;
        STARTUPINFOW startup{};
        startup.cb = sizeof(startup);
        PROCESS_INFORMATION process{};
        if (!CreateProcessW(
                nullptr,
                command.data(),
                nullptr,
                nullptr,
                FALSE,
                CREATE_NO_WINDOW,
                nullptr,
                nullptr,
                &startup,
                &process))
        {
            return false;
        }

        const DWORD wait = WaitForSingleObject(process.hProcess, 15000);
        DWORD exitCode = 1;
        GetExitCodeProcess(process.hProcess, &exitCode);
        CloseHandle(process.hThread);
        CloseHandle(process.hProcess);
        return wait == WAIT_OBJECT_0 && exitCode == 0;
    }


    // 任务计划把任务以 XML 存在 System32\Tasks 下，读属性比每次调用 schtasks 快得多。
    bool StartupTaskExists()
    {
        wchar_t windows[MAX_PATH]{};
        if (!GetWindowsDirectoryW(windows, MAX_PATH))
        {
            return false;
        }
        const std::wstring file =
            std::wstring(windows) + L"\\System32\\Tasks\\" + kStartupTaskName;
        return GetFileAttributesW(file.c_str()) != INVALID_FILE_ATTRIBUTES;
    }


    void DeleteStartupTask()
    {
        RunHiddenCommand(
            L"schtasks.exe /Delete /TN \"" + std::wstring(kStartupTaskName) + L"\" /F");
    }


    std::wstring XmlEscape(const std::wstring& text)
    {
        std::wstring escaped;
        escaped.reserve(text.size());
        for (wchar_t ch : text)
        {
            switch (ch)
            {
            case L'&':
                escaped += L"&amp;";
                break;
            case L'<':
                escaped += L"&lt;";
                break;
            case L'>':
                escaped += L"&gt;";
                break;
            default:
                escaped.push_back(ch);
                break;
            }
        }
        return escaped;
    }


    // 用「登录时触发」的计划任务自启：Run 键要等资源管理器就绪后才会执行，
    // 计划任务由任务计划服务在登录时直接拉起，能更早启动。
    bool CreateStartupTask()
    {
        wchar_t executable[MAX_PATH]{};
        if (!GetModuleFileNameW(nullptr, executable, MAX_PATH))
        {
            return false;
        }

        wchar_t computer[64]{};
        DWORD computerLength = 64;
        wchar_t user[256]{};
        DWORD userLength = 256;
        if (!GetComputerNameW(computer, &computerLength) ||
            !GetUserNameW(user, &userLength))
        {
            return false;
        }

        const std::wstring account = XmlEscape(std::wstring(computer) + L"\\" + user);
        const std::wstring command = XmlEscape(executable);

        std::wstring xml =
            L"<?xml version=\"1.0\" encoding=\"UTF-16\"?>\r\n"
            L"<Task version=\"1.2\" xmlns=\"http://schemas.microsoft.com/windows/2004/02/mit/task\">\r\n"
            L"  <RegistrationInfo><Description>SDR 亮度开机自启</Description></RegistrationInfo>\r\n"
            L"  <Triggers><LogonTrigger><Enabled>true</Enabled><UserId>";
        xml += account;
        xml += L"</UserId></LogonTrigger></Triggers>\r\n"
               L"  <Principals><Principal id=\"Author\"><UserId>";
        xml += account;
        xml += L"</UserId><LogonType>InteractiveToken</LogonType>"
               L"<RunLevel>LeastPrivilege</RunLevel></Principal></Principals>\r\n"
               L"  <Settings>\r\n"
               L"    <MultipleInstancesPolicy>IgnoreNew</MultipleInstancesPolicy>\r\n"
               L"    <DisallowStartIfOnBatteries>false</DisallowStartIfOnBatteries>\r\n"
               L"    <StopIfGoingOnBatteries>false</StopIfGoingOnBatteries>\r\n"
               L"    <AllowHardTerminate>true</AllowHardTerminate>\r\n"
               L"    <StartWhenAvailable>true</StartWhenAvailable>\r\n"
               L"    <RunOnlyIfNetworkAvailable>false</RunOnlyIfNetworkAvailable>\r\n"
               L"    <AllowStartOnDemand>true</AllowStartOnDemand>\r\n"
               L"    <Enabled>true</Enabled>\r\n"
               L"    <Hidden>false</Hidden>\r\n"
               L"    <RunOnlyIfIdle>false</RunOnlyIfIdle>\r\n"
               L"    <WakeToRun>false</WakeToRun>\r\n"
               L"    <ExecutionTimeLimit>PT0S</ExecutionTimeLimit>\r\n"
               L"  </Settings>\r\n"
               L"  <Actions Context=\"Author\"><Exec><Command>";
        xml += command;
        xml += L"</Command><Arguments>--background</Arguments></Exec></Actions>\r\n"
               L"</Task>\r\n";

        wchar_t tempPath[MAX_PATH]{};
        if (!GetTempPathW(MAX_PATH, tempPath))
        {
            return false;
        }
        const std::wstring file = std::wstring(tempPath) + L"SdrTrayStartupTask.xml";

        HANDLE handle = CreateFileW(
            file.c_str(),
            GENERIC_WRITE,
            0,
            nullptr,
            CREATE_ALWAYS,
            FILE_ATTRIBUTE_TEMPORARY,
            nullptr);
        if (handle == INVALID_HANDLE_VALUE)
        {
            return false;
        }

        const WORD bom = 0xFEFF;
        DWORD written = 0;
        bool ok = WriteFile(handle, &bom, sizeof(bom), &written, nullptr) != FALSE;
        if (ok)
        {
            ok = WriteFile(
                     handle,
                     xml.c_str(),
                     static_cast<DWORD>(xml.size() * sizeof(wchar_t)),
                     &written,
                     nullptr) != FALSE;
        }
        CloseHandle(handle);

        if (ok)
        {
            ok = RunHiddenCommand(
                L"schtasks.exe /Create /TN \"" + std::wstring(kStartupTaskName) +
                L"\" /XML \"" + file + L"\" /F");
        }
        DeleteFileW(file.c_str());
        return ok;
    }


    bool LegacyStartupEntryExists()
    {
        const std::wstring command = ReadString(
            L"Software\\Microsoft\\Windows\\CurrentVersion\\Run",
            L"SdrBrightnessTray");
        if (command.empty())
        {
            return false;
        }

        wchar_t executable[MAX_PATH]{};
        if (!GetModuleFileNameW(nullptr, executable, MAX_PATH))
        {
            return false;
        }

        std::wstring prefix = L"\"" + std::wstring(executable) + L"\"";
        return _wcsnicmp(command.c_str(), prefix.c_str(), prefix.size()) == 0;
    }


    void DeleteStartupRunEntry()
    {
        HKEY key = nullptr;
        if (RegOpenKeyExW(
                HKEY_CURRENT_USER,
                L"Software\\Microsoft\\Windows\\CurrentVersion\\Run",
                0,
                KEY_SET_VALUE,
                &key) == ERROR_SUCCESS)
        {
            RegDeleteValueW(key, L"SdrBrightnessTray");
            RegCloseKey(key);
        }
    }


    bool WriteStartupRunEntry()
    {
        HKEY key = nullptr;
        if (RegCreateKeyExW(
                HKEY_CURRENT_USER,
                L"Software\\Microsoft\\Windows\\CurrentVersion\\Run",
                0,
                nullptr,
                0,
                KEY_SET_VALUE,
                nullptr,
                &key,
                nullptr) != ERROR_SUCCESS)
        {
            return false;
        }

        wchar_t executable[MAX_PATH]{};
        GetModuleFileNameW(nullptr, executable, MAX_PATH);
        const std::wstring command = L"\"" + std::wstring(executable) + L"\" --background";
        const LONG result = RegSetValueExW(
            key,
            L"SdrBrightnessTray",
            0,
            REG_SZ,
            reinterpret_cast<const BYTE*>(command.c_str()),
            static_cast<DWORD>((command.size() + 1) * sizeof(wchar_t)));
        RegCloseKey(key);
        return result == ERROR_SUCCESS;
    }


    bool StartupEnabled()
    {
        return StartupTaskExists() || LegacyStartupEntryExists();
    }


    void SetStartupEnabled(bool enabled)
    {
        if (enabled)
        {
            // 优先用计划任务；创建失败时退回传统的 Run 键。
            if (CreateStartupTask())
            {
                DeleteStartupRunEntry();
            }
            else
            {
                WriteStartupRunEntry();
            }
            return;
        }

        DeleteStartupTask();
        DeleteStartupRunEntry();
    }
}
