#pragma once

#include <aether/core/Assert.h>
#include <aether/core/Types.h>

#include <functional>
#include <vector>

namespace aether
{

// Typed, generation-checked handle into a HandlePool. 0 is never a valid handle, so a default-constructed
// handle is "null". The low 20 bits are the slot index, the high 12 bits the slot's generation, which
// changes every time the slot is reused: a stale handle to a freed slot is detected instead of silently
// pointing at whatever was allocated there next.
template<typename Tag>
struct Handle
{
    static constexpr u32 kIndexBits = 20;
    static constexpr u32 kIndexMask = (1u << kIndexBits) - 1u;
    static constexpr u32 kGenerationMask = (1u << (32u - kIndexBits)) - 1u;
    static constexpr u32 kMaxIndex = kIndexMask - 1u;

    u32 value = 0;

    constexpr Handle() = default;
    constexpr explicit Handle(u32 raw)
        : value(raw)
    {
    }

    static constexpr Handle Make(u32 index, u32 generation)
    {
        return Handle(((generation & kGenerationMask) << kIndexBits) | ((index + 1u) & kIndexMask));
    }

    constexpr bool IsValid() const { return value != 0; }
    constexpr explicit operator bool() const { return IsValid(); }
    constexpr u32 GetIndex() const { return (value & kIndexMask) - 1u; }
    constexpr u32 GetGeneration() const { return value >> kIndexBits; }

    friend constexpr bool operator==(Handle, Handle) = default;
};

// Dense storage addressed by Handle<Tag>. Freed slots are recycled with a bumped generation.
// Not thread-safe: guard it yourself when several threads allocate.
template<typename T, typename Tag>
class HandlePool
{
public:
    using HandleType = Handle<Tag>;

    template<typename... Args>
    HandleType Allocate(Args&&... args)
    {
        u32 index;
        if (!m_freeList.empty())
        {
            index = m_freeList.back();
            m_freeList.pop_back();
        }
        else
        {
            AE_ASSERT_MSG(m_slots.size() < HandleType::kMaxIndex, "HandlePool is full");
            index = static_cast<u32>(m_slots.size());
            m_slots.emplace_back();
        }
        Slot& slot = m_slots[index];
        slot.value = T(std::forward<Args>(args)...);
        slot.alive = true;
        ++m_count;
        return HandleType::Make(index, slot.generation);
    }

    bool Free(HandleType handle)
    {
        if (!IsAlive(handle))
        {
            return false;
        }
        Slot& slot = m_slots[handle.GetIndex()];
        slot.value = T{};
        slot.alive = false;
        slot.generation = (slot.generation + 1u) & HandleType::kGenerationMask;
        m_freeList.push_back(handle.GetIndex());
        --m_count;
        return true;
    }

    bool IsAlive(HandleType handle) const
    {
        if (!handle.IsValid())
        {
            return false;
        }
        const u32 index = handle.GetIndex();
        return index < m_slots.size() && m_slots[index].alive &&
               m_slots[index].generation == handle.GetGeneration();
    }

    // Returns nullptr for null, freed or stale handles.
    T* Get(HandleType handle) { return IsAlive(handle) ? &m_slots[handle.GetIndex()].value : nullptr; }
    const T* Get(HandleType handle) const
    {
        return IsAlive(handle) ? &m_slots[handle.GetIndex()].value : nullptr;
    }

    u32 Count() const { return m_count; }

    // Calls fn(handle, value) for every live entry.
    template<typename Fn>
    void ForEach(Fn&& fn)
    {
        for (u32 i = 0; i < m_slots.size(); ++i)
        {
            if (m_slots[i].alive)
            {
                fn(HandleType::Make(i, m_slots[i].generation), m_slots[i].value);
            }
        }
    }

    template<typename Fn>
    void ForEach(Fn&& fn) const
    {
        for (u32 i = 0; i < m_slots.size(); ++i)
        {
            if (m_slots[i].alive)
            {
                fn(HandleType::Make(i, m_slots[i].generation), m_slots[i].value);
            }
        }
    }

    // One past the highest slot index ever used: size per-handle side tables with it.
    u32 Capacity() const { return static_cast<u32>(m_slots.size()); }

private:
    struct Slot
    {
        T value{};
        u32 generation = 0;
        bool alive = false;
    };

    std::vector<Slot> m_slots;
    std::vector<u32> m_freeList;
    u32 m_count = 0;
};

} // namespace aether

template<typename Tag>
struct std::hash<aether::Handle<Tag>>
{
    size_t operator()(aether::Handle<Tag> handle) const noexcept
    {
        return std::hash<aether::u32>{}(handle.value);
    }
};
