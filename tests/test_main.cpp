#include <windows.h>

#include <cmath>
#include <cstdio>
#include <map>
#include <string>
#include <vector>

#include "color_temp.h"
#include "ddc_caps.h"
#include "display_config.h"
#include "night_light.h"
#include "sdr_log.h"

namespace
{
    int g_checks = 0;
    int g_failures = 0;

    void ReportFailure(const char* file, int line, const char* expression)
    {
        ++g_failures;
        std::printf("  FAIL %s:%d  %s\n", file, line, expression);
    }

#define CHECK(expr) \
    do { ++g_checks; if (!(expr)) { ReportFailure(__FILE__, __LINE__, #expr); } } while (0)

    bool Near(double a, double b, double eps = 1e-6)
    {
        return std::fabs(a - b) <= eps;
    }

    void TestDisplayConversions()
    {
        std::printf("- display conversions\n");
        CHECK(SdrDisplayService::WhiteLevelToPercent(1000) == 0);
        CHECK(SdrDisplayService::WhiteLevelToPercent(1050) == 1);
        CHECK(SdrDisplayService::WhiteLevelToPercent(3500) == 50);
        CHECK(SdrDisplayService::WhiteLevelToPercent(6000) == 100);
        CHECK(SdrDisplayService::WhiteLevelToPercent(9000) == 100);

        CHECK(SdrDisplayService::PercentToWhiteLevel(0) == 1000);
        CHECK(SdrDisplayService::PercentToWhiteLevel(50) == 3500);
        CHECK(SdrDisplayService::PercentToWhiteLevel(100) == 6000);
        CHECK(SdrDisplayService::PercentToWhiteLevel(-10) == 1000);
        CHECK(SdrDisplayService::PercentToWhiteLevel(150) == 6000);

        for (int percent = 0; percent <= 100; ++percent)
        {
            CHECK(SdrDisplayService::WhiteLevelToPercent(
                      SdrDisplayService::PercentToWhiteLevel(percent)) == percent);
        }

        CHECK(Near(SdrDisplayService::WhiteLevelToNits(1000), 80.0));
        CHECK(Near(SdrDisplayService::WhiteLevelToNits(6000), 480.0));
        CHECK(SdrDisplayService::PercentToNits(0) == 80);
        CHECK(SdrDisplayService::PercentToNits(50) == 280);
        CHECK(SdrDisplayService::PercentToNits(100) == 480);
        CHECK(SdrDisplayService::PercentToNits(250) == 480);
    }

    void TestColorTemperature()
    {
        std::printf("- color temperature and gamma ramp\n");

        const double samples[] = {0.0, 0.02, 0.04045, 0.2, 0.5, 0.8, 1.0};
        for (double value : samples)
        {
            CHECK(Near(
                sdr::color::LinearToSrgb(sdr::color::SrgbToLinear(value)),
                value,
                1e-6));
        }

        CHECK(Near(sdr::color::KelvinForLevel(0.0), 6500.0, 1e-6));
        CHECK(Near(sdr::color::KelvinForLevel(100.0), 3400.0, 1e-6));
        CHECK(Near(sdr::color::KelvinForLevel(-20.0), 6500.0, 1e-6));
        CHECK(Near(sdr::color::KelvinForLevel(200.0), 3400.0, 1e-6));
        CHECK(sdr::color::KelvinForLevel(25) > sdr::color::KelvinForLevel(50));
        CHECK(sdr::color::KelvinForLevel(50) > sdr::color::KelvinForLevel(75));

        double neutral[3] = {0.0, 0.0, 0.0};
        sdr::color::KelvinLinearGains(6500.0, neutral);
        CHECK(Near(neutral[0], 1.0));
        CHECK(Near(neutral[1], 1.0));
        CHECK(Near(neutral[2], 1.0));

        double warm[3] = {0.0, 0.0, 0.0};
        sdr::color::KelvinLinearGains(3400.0, warm);
        CHECK(Near(warm[0], 1.0, 1e-9));
        CHECK(warm[2] < warm[1] && warm[1] < warm[0]);
        CHECK(warm[2] < 0.75);

        // level=0 时不应改变任何通道：直接还原为 16 位线性 Ramp。
        WORD identity[3][256]{};
        sdr::color::BuildWarmRamp(nullptr, 0.0, false, identity);
        for (int channel = 0; channel < 3; ++channel)
        {
            for (int i = 0; i < 256; ++i)
            {
                CHECK(identity[channel][i] == static_cast<WORD>(i * 257));
            }
        }

        WORD warmRamp[3][256]{};
        sdr::color::BuildWarmRamp(nullptr, 100.0, false, warmRamp);
        for (int channel = 0; channel < 3; ++channel)
        {
            CHECK(warmRamp[channel][0] == 0);
            for (int i = 1; i < 256; ++i)
            {
                CHECK(warmRamp[channel][i] >= warmRamp[channel][i - 1]);
            }
        }
        CHECK(warmRamp[0][255] >= 65534);
        CHECK(warmRamp[2][255] < warmRamp[0][255]);

        // 抖动不能破坏单调性。
        WORD ditherRamp[3][256]{};
        sdr::color::BuildWarmRamp(nullptr, 60.0, true, ditherRamp);
        for (int channel = 0; channel < 3; ++channel)
        {
            for (int i = 1; i < 256; ++i)
            {
                CHECK(ditherRamp[channel][i] >= ditherRamp[channel][i - 1]);
            }
        }

        // 开启抖动后应至少有一个节点与关闭时不同。
        WORD plainRamp[3][256]{};
        sdr::color::BuildWarmRamp(nullptr, 60.0, false, plainRamp);
        bool differs = false;
        for (int channel = 0; channel < 3 && !differs; ++channel)
        {
            for (int i = 0; i < 256; ++i)
            {
                if (ditherRamp[channel][i] != plainRamp[channel][i])
                {
                    differs = true;
                    break;
                }
            }
        }
        CHECK(differs);
    }

    std::vector<BYTE> MakeActiveNightLightBlob()
    {
        // 手工构造一个处于“开启”状态的 Bond 数据：
        //   header(43 42 01 00)
        //   outer field id=1 type=10 (container)
        //     container field id=0 type=6 : modified=15
        //     container field id=1 type=10 (container)
        //       wrapper field id=1 type=11 (array), element type=14, count=6
        //       payload: Bond header + field id=0 type=16 value=1 (active)
        //     0x00 结束 wrapper 字段；0x00 结束 container 字段
        return std::vector<BYTE>{
            0x43, 0x42, 0x01, 0x00,
            0x2A,
            0x06, 0x0F,
            0x2A,
            0x2B, 0x0E, 0x06,
            0x43, 0x42, 0x01, 0x00, 0x10, 0x01,
            0x00, 0x00};
    }

    void TestNightLight()
    {
        std::printf("- night light bond state\n");

        std::vector<BYTE> encoded;
        sdr::night_light::WriteBondVarint(encoded, 0);
        CHECK(encoded == std::vector<BYTE>({0x00}));
        encoded.clear();
        sdr::night_light::WriteBondVarint(encoded, 127);
        CHECK(encoded == std::vector<BYTE>({0x7F}));
        encoded.clear();
        sdr::night_light::WriteBondVarint(encoded, 128);
        CHECK(encoded == std::vector<BYTE>({0x80, 0x01}));
        encoded.clear();
        sdr::night_light::WriteBondVarint(encoded, 300);
        CHECK(encoded == std::vector<BYTE>({0xAC, 0x02}));
        encoded.clear();
        sdr::night_light::WriteBondVarint(encoded, 16384);
        CHECK(encoded == std::vector<BYTE>({0x80, 0x80, 0x01}));

        const std::vector<BYTE> empty;
        CHECK(!sdr::night_light::Parse(empty).parsed);

        std::vector<BYTE> badMagic = MakeActiveNightLightBlob();
        badMagic[2] = 0x02;
        CHECK(!sdr::night_light::Parse(badMagic).parsed);

        const std::vector<BYTE> blob = MakeActiveNightLightBlob();
        const sdr::night_light::State state = sdr::night_light::Parse(blob);
        CHECK(state.parsed);
        CHECK(state.active);
        CHECK(state.modified == 15);
        CHECK(state.payloadCount == 6);

        std::vector<BYTE> truncated = blob;
        truncated.resize(15);
        CHECK(!sdr::night_light::Parse(truncated).parsed);

        std::vector<BYTE> output;
        CHECK(sdr::night_light::BuildDisabledState(blob, 1000, output));
        const sdr::night_light::State disabled = sdr::night_light::Parse(output);
        CHECK(disabled.parsed);
        CHECK(!disabled.active);
        CHECK(disabled.modified == 1000);
        CHECK(disabled.payloadCount == 4);

        std::vector<BYTE> untouched;
        CHECK(!sdr::night_light::BuildDisabledState(output, 2000, untouched));
        CHECK(!sdr::night_light::BuildDisabledState(empty, 2000, untouched));
    }

    void TestDdcCapabilities()
    {
        std::printf("- DDC capabilities parsing\n");

        const char* caps =
            "mccs(monitor(0),vcp(10 12 14(05 08 0B) 16 18 1A 20 60(0F 11) AC AE B2 B6 C9 DC))";
        std::map<BYTE, std::vector<DWORD>> declared;
        CHECK(sdr::ddc::ParseCapabilities(caps, declared));
        CHECK(declared.size() == 14);
        CHECK(declared.count(0x10) == 1 && declared[0x10].empty());
        CHECK(declared.count(0x14) == 1);
        CHECK(declared[0x14] == std::vector<DWORD>({0x05, 0x08, 0x0B}));
        CHECK(declared[0x60] == std::vector<DWORD>({0x0F, 0x11}));
        CHECK(declared.count(0xDC) == 1 && declared[0xDC].empty());

        std::map<BYTE, std::vector<DWORD>> lower;
        CHECK(sdr::ddc::ParseCapabilities("vcp(dc(0a 0b))", lower));
        CHECK(lower.size() == 1);
        CHECK(lower[0xDC] == std::vector<DWORD>({0x0A, 0x0B}));

        std::map<BYTE, std::vector<DWORD>> junk;
        CHECK(sdr::ddc::ParseCapabilities("vcp(zz 10)", junk));
        CHECK(junk.size() == 1);
        CHECK(junk.count(0x10) == 1 && junk[0x10].empty());

        std::map<BYTE, std::vector<DWORD>> missing;
        CHECK(!sdr::ddc::ParseCapabilities(nullptr, missing));
        CHECK(!sdr::ddc::ParseCapabilities("mccs(10)", missing));
        CHECK(!sdr::ddc::ParseCapabilities("vcp()", missing));
        CHECK(missing.empty());
    }

    std::vector<BYTE> ReadWholeFile(const std::wstring& path)
    {
        std::vector<BYTE> bytes;
        HANDLE file = CreateFileW(
            path.c_str(),
            GENERIC_READ,
            FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
            nullptr,
            OPEN_EXISTING,
            FILE_ATTRIBUTE_NORMAL,
            nullptr);
        if (file == INVALID_HANDLE_VALUE)
        {
            return bytes;
        }
        BYTE buffer[4096]{};
        DWORD read = 0;
        while (ReadFile(file, buffer, sizeof(buffer), &read, nullptr) && read > 0)
        {
            bytes.insert(bytes.end(), buffer, buffer + read);
        }
        CloseHandle(file);
        return bytes;
    }

    void TestLogger()
    {
        std::printf("- diagnostic logger\n");

        wchar_t tempDir[MAX_PATH]{};
        const DWORD length = GetTempPathW(MAX_PATH, tempDir);
        if (length == 0 || length >= MAX_PATH)
        {
            CHECK(false);
            return;
        }
        std::wstring path = tempDir;
        path += L"SdrTrayTests_" + std::to_wstring(GetCurrentProcessId()) + L".log";
        DeleteFileW(path.c_str());

        sdr::log::SetLogFileForTesting(path.c_str());
        sdr::log::Info(L"单元测试消息 value=%d", 42);
        sdr::log::Warn(L"警告消息 %ls", L"中文");

        const std::vector<BYTE> bytes = ReadWholeFile(path);
        const std::string text(bytes.begin(), bytes.end());
        CHECK(!bytes.empty());
        CHECK(bytes.size() >= 3 && bytes[0] == 0xEF && bytes[1] == 0xBB && bytes[2] == 0xBF);
        CHECK(text.find("单元测试消息 value=42") != std::string::npos);
        CHECK(text.find("警告消息 中文") != std::string::npos);
        CHECK(text.find("[pid=") != std::string::npos);
        CHECK(text.find("[I]") != std::string::npos);
        CHECK(text.find("[W]") != std::string::npos);

        DeleteFileW(path.c_str());
    }
}

int main()
{
    std::printf("SdrTray unit tests\n");
    TestDisplayConversions();
    TestColorTemperature();
    TestNightLight();
    TestDdcCapabilities();
    TestLogger();
    std::printf("%d checks, %d failures\n", g_checks, g_failures);
    return g_failures == 0 ? 0 : 1;
}
