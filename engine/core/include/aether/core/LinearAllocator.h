#pragma once

#include <aether/core/Assert.h>
#include <aether/core/Types.h>

#include <algorithm>
#include <cstddef>
#include <memory>
#include <new>
#include <vector>

namespace aether
{

// Bump allocator for per-frame data. Memory comes from fixed-size blocks that are kept across Reset(), so
// a frame that needs no more than the previous ones never touches the heap. Objects placed in it are not
// destroyed by Reset(): only put trivially destructible data in it, or destroy objects yourself.
class LinearAllocator
{
public:
    explicit LinearAllocator(usize blockSize = 64 * 1024)
        : m_blockSize(blockSize)
    {
    }
    LinearAllocator(const LinearAllocator&) = delete;
    LinearAllocator& operator=(const LinearAllocator&) = delete;
    LinearAllocator(LinearAllocator&&) = default;
    LinearAllocator& operator=(LinearAllocator&&) = default;

    void* Allocate(usize size, usize alignment = alignof(std::max_align_t))
    {
        AE_ASSERT_MSG(alignment != 0 && (alignment & (alignment - 1)) == 0,
                      "alignment must be a power of two");
        while (true)
        {
            if (m_current < m_blocks.size())
            {
                Block& block = m_blocks[m_current];
                const usize base = reinterpret_cast<usize>(block.data.get());
                const usize aligned = (base + m_offset + alignment - 1) & ~(alignment - 1);
                const usize end = aligned - base + size;
                if (end <= block.size)
                {
                    m_offset = end;
                    m_bytesUsed += size;
                    return reinterpret_cast<void*>(aligned);
                }
                if (m_offset == 0 && size + alignment > block.size)
                {
                    // Oversized request: give it a dedicated block placed right here.
                    m_blocks.insert(m_blocks.begin() + static_cast<std::ptrdiff_t>(m_current),
                                    MakeBlock(size + alignment));
                    continue;
                }
                ++m_current;
                m_offset = 0;
                continue;
            }
            m_blocks.push_back(MakeBlock(std::max(m_blockSize, size + alignment)));
        }
    }

    template<typename T, typename... Args>
    T* New(Args&&... args)
    {
        return new (Allocate(sizeof(T), alignof(T))) T(std::forward<Args>(args)...);
    }

    // Makes all memory available again. Keeps the blocks.
    void Reset()
    {
        m_current = 0;
        m_offset = 0;
        m_bytesUsed = 0;
    }

    usize GetBytesUsed() const { return m_bytesUsed; }
    usize GetBlockCount() const { return m_blocks.size(); }

private:
    struct Block
    {
        std::unique_ptr<std::byte[]> data;
        usize size = 0;
    };

    static Block MakeBlock(usize size) { return {std::make_unique<std::byte[]>(size), size}; }

    std::vector<Block> m_blocks;
    usize m_blockSize;
    usize m_current = 0;
    usize m_offset = 0;
    usize m_bytesUsed = 0;
};

} // namespace aether
