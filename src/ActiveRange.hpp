#pragma once

#include <bit>
#include <cstdint>
#include <iterator>

// The pools allocate circularly, but update and draw in slot order. Keep
// holes inside the range so wrapping never changes that order.
struct ActiveRange
{
    unsigned first = 0;
    unsigned end = 0;

    void Include(unsigned index)
    {
        if (!end || index < first)
            first = index;
        if (index >= end)
            end = index + 1;
    }

    template <class Active> void Trim(Active active)
    {
        while (end > first && !active(end - 1))
            --end;
        while (first < end && !active(first))
            ++first;
        if (first == end)
            first = end = 0;
    }
};

// Marks slots that may be live, for pools whose live slots are scattered.
// Spawning marks a slot and a scan that finds it free unmarks it, so loops
// still check each visited slot.
template <unsigned Count> struct SlotMask
{
    static constexpr unsigned Words = (Count + 31) / 32;
    std::uint32_t bits[Words] = {};

    void Include(unsigned index)
    {
        bits[index / 32] |= 1u << (index % 32);
    }
    void Exclude(unsigned index)
    {
        bits[index / 32] &= ~(1u << (index % 32));
    }
    // The first marked slot at or after index, or Count. Loops call this after
    // each visit, so slots marked further on during a loop are still visited.
    unsigned Next(unsigned index) const
    {
        unsigned word = index / 32;
        if (word >= Words)
            return Count;
        if (const std::uint32_t pending = bits[word] >> (index % 32))
            return index + std::countr_zero(pending);
        while (++word < Words)
            if (bits[word])
                return word * 32 + std::countr_zero(bits[word]);
        return Count;
    }
};
