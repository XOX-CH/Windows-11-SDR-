#pragma once

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif

#include <windows.h>

#include <cstddef>
#include <cstdint>
#include <vector>

// 系统夜间模式（Night Light）状态的 Bond 二进制解析与改写（纯函数）。
// 状态存放在 CloudStore 的 Bond 二进制值里；开启护眼模式时把它关掉，避免两套暖色叠加。
namespace sdr::night_light
{
    struct State
    {
        bool parsed = false;
        bool active = false;
        uint64_t modified = 0;
        size_t modifiedValueBegin = 0;
        size_t modifiedValueEnd = 0;
        size_t countBegin = 0;
        size_t payloadBegin = 0;
        size_t payloadEnd = 0;
        size_t statusBegin = 0;
        size_t statusEnd = 0;
        uint64_t payloadCount = 0;
    };

    void WriteBondVarint(std::vector<BYTE>& out, uint64_t value);
    State Parse(const std::vector<BYTE>& data);

    // 把“开启”状态改写为“关闭”：移除 payload 里的激活字段并更新 modified 时间戳。
    // 输入需能解析为 active 状态；成功返回 true 并写入 output。
    bool BuildDisabledState(const std::vector<BYTE>& data, uint64_t now, std::vector<BYTE>& output);
}
