#pragma once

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
