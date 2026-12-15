#pragma once
#include "AssetRoot.hpp"
#include "inttypes.hpp"
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <vector>

namespace Ctr
{
class AssetPack
{
    struct Entry
    {
        char name[32];
        u32 offset;
        u32 size;
    };

    FILE *file = nullptr;
    std::vector<Entry> entries;

  public:
    explicit AssetPack(const char *path)
    {
        file = fopen(path, "rb");
        if (!file)
        {
            return;
        }
        char magic[4];
        u32 count;
        if (fread(magic, 1, 4, file) != 4 || memcmp(magic, "PCB1", 4) ||
            fread(&count, sizeof(count), 1, file) != 1 || count > 4096)
        {
            return;
        }
        entries.resize(count);
        if (fread(entries.data(), sizeof(Entry), count, file) != count)
        {
            entries.clear();
        }
    }

    ~AssetPack()
    {
        if (file)
        {
            fclose(file);
        }
    }

    u8 *Read(const char *name, u32 &size)
    {
        for (const auto &entry : entries)
        {
            if (strncmp(entry.name, name, sizeof(entry.name)) != 0)
            {
                continue;
            }
            auto *bytes = static_cast<u8 *>(malloc(entry.size));
            if (!bytes || fseek(file, entry.offset, SEEK_SET) ||
                fread(bytes, 1, entry.size, file) != entry.size)
            {
                free(bytes);
                return nullptr;
            }
            size = entry.size;
            return bytes;
        }
        return nullptr;
    }
};
} // namespace Ctr
