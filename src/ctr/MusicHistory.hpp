#pragma once

#include <cstdio>
#include <cstring>

namespace MusicHistory
{
// The BGM filename is stable across languages. TH07_13b has its own entry.
inline unsigned SongBit(const char *path)
{
    const char *name = std::strrchr(path, '/');
    name = name ? name + 1 : path;
    unsigned number;
    char suffix;
    if (std::sscanf(name, "th07_%2u%c", &number, &suffix) != 2 || !number || number > 19)
        return 0;
    if (number == 13 && suffix == 'b')
        return 1u << 19;
    return 1u << (number - 1);
}

inline unsigned Load()
{
    unsigned mask = 0;
    if (auto *file = std::fopen("music-heard.dat", "rb"))
    {
        if (std::fread(&mask, sizeof(mask), 1, file) != 1)
            mask = 0;
        std::fclose(file);
    }
    return mask | 1u;
}

inline unsigned &History()
{
    static unsigned mask = Load();
    return mask;
}

inline bool Heard(const char *path)
{
    return (History() & SongBit(path)) != 0;
}

inline void Encounter(const char *path)
{
    const unsigned bit = SongBit(path);
    auto &mask = History();
    if (!bit || (mask & bit))
        return;
    mask |= bit;
    if (auto *file = std::fopen("music-heard.dat", "wb"))
    {
        std::fwrite(&mask, sizeof(mask), 1, file);
        std::fclose(file);
    }
}
}
