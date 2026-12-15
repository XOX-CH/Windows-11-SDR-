#include "ddc_caps.h"

#include <cstring>

namespace sdr::ddc
{
    bool ParseCapabilities(const char* caps, std::map<BYTE, std::vector<DWORD>>& declared)
    {
        if (!caps)
        {
            return false;
        }

        const char* cursor = std::strstr(caps, "vcp(");
        if (!cursor)
        {
            return false;
        }
        cursor += 4;

        auto hexValue = [](char c) -> int
        {
            if (c >= '0' && c <= '9')
            {
                return c - '0';
            }
            if (c >= 'a' && c <= 'f')
            {
                return 10 + c - 'a';
            }
            if (c >= 'A' && c <= 'F')
            {
                return 10 + c - 'A';
            }
            return -1;
        };

        while (*cursor && *cursor != ')')
        {
            while (*cursor == ' ' || *cursor == '\t' || *cursor == '\r' || *cursor == '\n')
            {
                ++cursor;
            }
            const int high = hexValue(cursor[0]);
            const int low = hexValue(cursor[1]);
            if (high < 0 || low < 0)
            {
                if (*cursor && *cursor != ')')
                {
                    ++cursor;
                    continue;
                }
                break;
            }

            const BYTE code = static_cast<BYTE>((high << 4) | low);
            cursor += 2;

            std::vector<DWORD> values;
            if (*cursor == '(')
            {
                ++cursor;
                while (*cursor && *cursor != ')')
                {
                    while (*cursor == ' ' || *cursor == '\t')
                    {
                        ++cursor;
                    }
                    const int valueHigh = hexValue(cursor[0]);
                    const int valueLow = hexValue(cursor[1]);
                    if (valueHigh >= 0 && valueLow >= 0)
                    {
                        values.push_back(static_cast<DWORD>((valueHigh << 4) | valueLow));
                        cursor += 2;
                    }
                    else if (*cursor && *cursor != ')')
                    {
                        ++cursor;
                    }
                }
                if (*cursor == ')')
                {
                    ++cursor;
                }
            }

            declared[code] = std::move(values);
        }

        return !declared.empty();
    }
}
