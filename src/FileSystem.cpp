#include "ctr/AssetRoot.hpp"
#include "FileSystem.hpp"
#include "ctr/AssetPack.hpp"
#include "ctr/Menu.hpp"

#include <cstdio>
#include <optional>

#include "GameErrorContext.hpp"
#include "Supervisor.hpp"
#include "pbg4/Pbg4Archive.hpp"

u32 g_LastFileSize;

namespace
{
std::optional<Ctr::AssetPack> basePack;
std::optional<Ctr::AssetPack> englishPack;
}

void FileSystem::CloseAssetPacks()
{
    // SDL unmounts RomFS before C++ static destructors run.
    englishPack.reset();
    basePack.reset();
}

u8 *FileSystem::OpenFile(const char *filepath, i32 isExternalResource)
{
    SDL_IOStream *file;
    u8 *buf;
    i64 fsize;
    const char *filename;

    if (!isExternalResource)
    {
        filename = strrchr(filepath, '\\');
        if (!filename)
        {
            filename = filepath;
        }
        else
        {
            filename++;
        }

        filename = strrchr(filename, '/');
        if (!filename)
        {
            filename = filepath;
        }
        else
        {
            filename++;
        }
        // Resolve player art at load time, retaining the base archive as fallback.
        if (!strncmp(filename, "player0", 7) && filename[7] >= '0' && filename[7] <= '2' &&
            !strcmp(filename + 8, ".anm"))
        {
            static const char *characters[] = {"reimu", "marisa", "sakuya"};
            char variant[128];
            snprintf(variant, sizeof(variant), TH07_ASSET_ROOT "variants/%s-%s/textures/%s",
                     characters[filename[7] - '0'], Ctr::EffectiveSettings().newSprites ? "new" : "old", filename);
            if (auto *asset = OpenFile(variant, 1))
                return asset;
        }
        if (Ctr::EffectiveSettings().english)
        {
            if (!englishPack)
                englishPack.emplace(TH07_ASSET_ROOT "en/th07.pack");
            if (auto *asset = englishPack->Read(filename, g_LastFileSize))
                return asset;
        }
        if (!basePack)
            basePack.emplace(TH07_ASSET_ROOT "th07.pack");
        g_LastFileSize = 0;
        return basePack->Read(filename, g_LastFileSize);
    }
    Supervisor::DebugPrint("%s Load ... \n", filepath);
    file = SDL_IOFromFile(filepath, "rb");
    if (!file)
    {
        Supervisor::DebugPrint("error : %s is not found.\n", filepath);
        return NULL;
    }

    SDL_SeekIO(file, 0, SDL_IO_SEEK_END);
    fsize = SDL_TellIO(file);
    buf = (u8 *)malloc(fsize);
    if (!buf)
    {
        SDL_CloseIO(file);
        return NULL;
    }

    SDL_SeekIO(file, 0, SDL_IO_SEEK_SET);
    if (SDL_ReadIO(file, buf, fsize) != fsize)
    {
        SDL_CloseIO(file);
        return NULL;
    }
    g_LastFileSize = fsize;
    SDL_CloseIO(file);
    return buf;
}

i32 FileSystem::CheckFileExists(const char *file)
{
    SDL_IOStream *fp;

    fp = SDL_IOFromFile(FileSystem::GetPrefPath(file).c_str(), "rb");
    if (fp)
    {
        SDL_CloseIO(fp);
        return true;
    }
    return false;
}

i32 FileSystem::WriteDataToFile(const char *filename, const void *out, u32 bytesToWrite)
{
    SDL_IOStream *file;
    u32 bytesWritten;

    file = SDL_IOFromFile(FileSystem::GetPrefPath(filename).c_str(), "wb");
    if (!file)
    {
        Supervisor::DebugPrint("error : %s write error\n", filename);
        return -1;
    }

    bytesWritten = SDL_WriteIO(file, out, bytesToWrite);
    if (bytesToWrite != bytesWritten)
    {
        SDL_CloseIO(file);
        Supervisor::DebugPrint("error : %s write error\n", filename);
        return -2;
    }
    SDL_CloseIO(file);
    Supervisor::DebugPrint("%s write ...\n", filename);
    return 0;
}

std::string FileSystem::GetBasePath(const char *filename)
{
    const char *basePath = TH07_ASSET_ROOT;
    if (basePath)
    {
        return std::string(basePath) + filename;
    }
    return std::string(filename);
}

std::string FileSystem::GetPrefPath(const char *filename)
{
    return std::string(filename);
}
