#include "night_light.h"

namespace
{
    struct BondReader
    {
        const std::vector<BYTE>& data;
        size_t pos = 0;
        bool ok = true;

        int Byte()
        {
            if (!ok || pos >= data.size())
            {
                ok = false;
                return 0;
            }
            return data[pos++];
        }

        uint64_t Varint()
        {
            uint64_t value = 0;
            int shift = 0;
            for (int i = 0; i < 10; ++i)
            {
                const int byte = Byte();
                if (!ok)
                {
                    return 0;
                }
                value |= static_cast<uint64_t>(byte & 0x7F) << shift;
                if ((byte & 0x80) == 0)
                {
                    return value;
                }
                shift += 7;
            }
            ok = false;
            return 0;
        }

        void SkipBytes(size_t count)
        {
            if (!ok || pos + count > data.size())
            {
                ok = false;
                return;
            }
            pos += count;
        }

        // 返回 false 表示字段结束；用 ok 区分“正常结束”和“解析失败”。
        bool ReadField(uint16_t& id, int& type)
        {
            const int raw = Byte();
            if (!ok)
            {
                return false;
            }

            type = raw & 0x1F;
            const int idBits = raw >> 5;
            if (type == 0 || type == 1 || type < 2 || type > 18)
            {
                return false;
            }

            if (idBits == 7)
            {
                const int low = Byte();
                const int high = Byte();
                id = static_cast<uint16_t>(low | (high << 8));
            }
            else if (idBits == 6)
            {
                id = static_cast<uint16_t>(Byte());
            }
            else
            {
                id = static_cast<uint16_t>(idBits);
            }
            return ok;
        }

        bool SkipValue(int type, int depth)
        {
            if (depth > 32)
            {
                ok = false;
                return false;
            }

            switch (type)
            {
            case 2:
            case 3:
            case 14:
                Byte();
                break;
            case 4:
            case 5:
            case 6:
            case 15:
            case 16:
            case 17:
                Varint();
                break;
            case 7:
                SkipBytes(4);
                break;
            case 8:
                SkipBytes(8);
                break;
            case 9:
            {
                const uint64_t length = Varint();
                if (ok && length <= data.size())
                {
                    SkipBytes(static_cast<size_t>(length));
                }
                break;
            }
            case 18:
            {
                const uint64_t units = Varint();
                if (ok && units <= data.size())
                {
                    SkipBytes(static_cast<size_t>(units) * 2);
                }
                break;
            }
            case 10:
                for (;;)
                {
                    uint16_t id = 0;
                    int fieldType = 0;
                    if (!ReadField(id, fieldType))
                    {
                        break;
                    }
                    if (!SkipValue(fieldType, depth + 1))
                    {
                        break;
                    }
                }
                break;
            case 11:
            case 12:
            {
                const int elementType = Byte() & 0x1F;
                const uint64_t count = Varint();
                for (uint64_t i = 0; i < count && ok; ++i)
                {
                    SkipValue(elementType, depth + 1);
                }
                break;
            }
            case 13:
            {
                const int keyType = Byte() & 0x1F;
                const int valueType = Byte() & 0x1F;
                const uint64_t count = Varint();
                for (uint64_t i = 0; i < count && ok; ++i)
                {
                    SkipValue(keyType, depth + 1);
                    SkipValue(valueType, depth + 1);
                }
                break;
            }
            default:
                ok = false;
                break;
            }
            return ok;
        }
    };
}

namespace sdr::night_light
{
    void WriteBondVarint(std::vector<BYTE>& out, uint64_t value)
    {
        do
        {
            BYTE byte = static_cast<BYTE>(value & 0x7F);
            value >>= 7;
            if (value != 0)
            {
                byte |= 0x80;
            }
            out.push_back(byte);
        } while (value != 0);
    }

    State Parse(const std::vector<BYTE>& data)
    {
        State state;
        BondReader reader{data};
        if (reader.Byte() != 0x43 || reader.Byte() != 0x42 ||
            reader.Byte() != 0x01 || reader.Byte() != 0x00)
        {
            return state;
        }

        uint16_t id = 0;
        int type = 0;
        while (reader.ReadField(id, type))
        {
            if (id != 1 || type != 10)
            {
                if (!reader.SkipValue(type, 0))
                {
                    return state;
                }
                continue;
            }

            uint16_t containerId = 0;
            int containerType = 0;
            while (reader.ReadField(containerId, containerType))
            {
                if (containerId == 0 && containerType == 6)
                {
                    state.modifiedValueBegin = reader.pos;
                    state.modified = reader.Varint();
                    state.modifiedValueEnd = reader.pos;
                    continue;
                }

                if (containerId != 1 || containerType != 10)
                {
                    if (!reader.SkipValue(containerType, 0))
                    {
                        return state;
                    }
                    continue;
                }

                uint16_t wrapperId = 0;
                int wrapperType = 0;
                while (reader.ReadField(wrapperId, wrapperType))
                {
                    if (wrapperId != 1 || wrapperType != 11)
                    {
                        if (!reader.SkipValue(wrapperType, 0))
                        {
                            return state;
                        }
                        continue;
                    }

                    const int elementType = reader.Byte() & 0x1F;
                    if (elementType != 14)
                    {
                        return state;
                    }
                    state.countBegin = reader.pos;
                    state.payloadCount = reader.Varint();
                    state.payloadBegin = reader.pos;
                    if (!reader.ok || state.payloadCount > data.size())
                    {
                        return state;
                    }
                    state.payloadEnd = state.payloadBegin + static_cast<size_t>(state.payloadCount);
                    if (state.payloadEnd > data.size())
                    {
                        return state;
                    }
                    reader.pos = state.payloadEnd;
                }
            }
            break;
        }

        if (!reader.ok || state.payloadBegin == 0)
        {
            return state;
        }

        BondReader payload{data};
        payload.pos = state.payloadBegin;
        if (payload.Byte() != 0x43 || payload.Byte() != 0x42 ||
            payload.Byte() != 0x01 || payload.Byte() != 0x00)
        {
            return state;
        }

        uint16_t payloadId = 0;
        int payloadType = 0;
        if (payload.ReadField(payloadId, payloadType) &&
            payloadId == 0 && payloadType == 16)
        {
            state.active = true;
            state.statusBegin = state.payloadBegin + 4;
            payload.Varint();
            state.statusEnd = payload.pos;
        }
        else if (!payload.ok)
        {
            return state;
        }

        state.parsed = true;
        return state;
    }

    bool BuildDisabledState(const std::vector<BYTE>& data, uint64_t now, std::vector<BYTE>& output)
    {
        const State state = Parse(data);
        if (!state.parsed || !state.active)
        {
            return false;
        }

        const size_t removed = state.statusEnd - state.statusBegin;
        if (removed == 0 || removed > state.payloadCount)
        {
            return false;
        }

        uint64_t modified = state.modified + 2;
        if (now > modified)
        {
            modified = now;
        }

        output.clear();
        output.reserve(data.size() - removed + 2);
        output.insert(output.end(), data.begin(), data.begin() + state.modifiedValueBegin);
        WriteBondVarint(output, modified);
        output.insert(output.end(), data.begin() + state.modifiedValueEnd, data.begin() + state.countBegin);
        WriteBondVarint(output, state.payloadCount - removed);
        output.insert(output.end(), data.begin() + state.payloadBegin, data.begin() + state.statusBegin);
        output.insert(output.end(), data.begin() + state.statusEnd, data.begin() + state.payloadEnd);
        output.insert(output.end(), data.begin() + state.payloadEnd, data.end());
        return true;
    }
}
