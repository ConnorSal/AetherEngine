#pragma once

#include <aether/core/Types.h>
#include <aether/math/Quat.h>
#include <aether/math/Vec.h>
#include <aether/reflection/AssetRef.h>

#include <cstring>
#include <span>
#include <string>
#include <string_view>
#include <type_traits>
#include <vector>

// Little-endian binary writing and bounds-checked reading for artifacts and cache entries.
namespace aether::assets::detail
{

class BinaryWriter
{
public:
    std::vector<u8>& Bytes() { return m_bytes; }

    template<typename T>
        requires std::is_trivially_copyable_v<T>
    void Write(const T& value)
    {
        const auto* bytes = reinterpret_cast<const u8*>(&value);
        m_bytes.insert(m_bytes.end(), bytes, bytes + sizeof(T));
    }
    void WriteBytes(std::span<const u8> data)
    {
        Write(static_cast<u64>(data.size()));
        m_bytes.insert(m_bytes.end(), data.begin(), data.end());
    }
    void WriteString(std::string_view text)
    {
        WriteBytes({reinterpret_cast<const u8*>(text.data()), text.size()});
    }
    void WriteGuid(const AssetGuid& guid)
    {
        Write(guid.hi);
        Write(guid.lo);
    }
    template<typename T>
        requires std::is_trivially_copyable_v<T>
    void WriteArray(const std::vector<T>& values)
    {
        Write(static_cast<u64>(values.size()));
        const auto* bytes = reinterpret_cast<const u8*>(values.data());
        m_bytes.insert(m_bytes.end(), bytes, bytes + values.size() * sizeof(T));
    }

private:
    std::vector<u8> m_bytes;
};

// Every read checks the remaining size; after a failed read, Ok() is false and later reads return zeros.
class BinaryReader
{
public:
    explicit BinaryReader(std::span<const u8> data)
        : m_data(data)
    {
    }

    bool Ok() const { return m_ok; }
    bool AtEnd() const { return m_offset == m_data.size(); }

    template<typename T>
        requires std::is_trivially_copyable_v<T>
    T Read()
    {
        T value{};
        if (Need(sizeof(T)))
        {
            std::memcpy(&value, m_data.data() + m_offset, sizeof(T));
            m_offset += sizeof(T);
        }
        return value;
    }
    std::span<const u8> ReadBytes()
    {
        const u64 size = Read<u64>();
        if (!Need(size))
        {
            return {};
        }
        const std::span<const u8> bytes = m_data.subspan(m_offset, static_cast<usize>(size));
        m_offset += static_cast<usize>(size);
        return bytes;
    }
    std::string ReadString()
    {
        const std::span<const u8> bytes = ReadBytes();
        return std::string(reinterpret_cast<const char*>(bytes.data()), bytes.size());
    }
    AssetGuid ReadGuid()
    {
        AssetGuid guid;
        guid.hi = Read<u64>();
        guid.lo = Read<u64>();
        return guid;
    }
    template<typename T>
        requires std::is_trivially_copyable_v<T>
    bool ReadArray(std::vector<T>& values)
    {
        const u64 count = Read<u64>();
        if (!m_ok || count > (m_data.size() - m_offset) / sizeof(T))
        {
            m_ok = false;
            return false;
        }
        values.resize(static_cast<usize>(count));
        std::memcpy(values.data(), m_data.data() + m_offset, static_cast<usize>(count) * sizeof(T));
        m_offset += static_cast<usize>(count) * sizeof(T);
        return true;
    }
    // A count of items that each take at least `minBytes`, refused when the data can't hold that many.
    u64 ReadCount(usize minBytes)
    {
        const u64 count = Read<u64>();
        if (!m_ok || (minBytes > 0 && count > (m_data.size() - m_offset) / minBytes))
        {
            m_ok = false;
            return 0;
        }
        return count;
    }

private:
    bool Need(u64 size)
    {
        if (!m_ok || size > m_data.size() - m_offset)
        {
            m_ok = false;
            return false;
        }
        return true;
    }

    std::span<const u8> m_data;
    usize m_offset = 0;
    bool m_ok = true;
};

} // namespace aether::assets::detail
