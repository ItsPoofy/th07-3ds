#ifdef __3DS__
#include "ctr/AssetRoot.hpp"
#endif
#include "FileSystem.hpp"
#ifdef __3DS__
#include "ctr/AssetPack.hpp"
#include "ctr/Menu.hpp"
#endif

#include <cstdio>

#include "GameErrorContext.hpp"
#include "Supervisor.hpp"
#include "pbg4/Pbg4Archive.hpp"

u32 g_LastFileSize;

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
#ifdef __3DS__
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
            static Ctr::AssetPack english(TH07_ASSET_ROOT "en/th07.pack");
            if (auto *asset = english.Read(filename, g_LastFileSize))
                return asset;
        }
        static Ctr::AssetPack pack(TH07_ASSET_ROOT "th07.pack");
        g_LastFileSize = 0;
        return pack.Read(filename, g_LastFileSize);
#else
        fsize = g_Pbg4Archive.GetEntrySize(filename);
        g_LastFileSize = fsize;
        if (fsize == 0)
        {
            g_GameErrorContext.Fatal("error : %s is not found in arcfile.\n", filename);
            return NULL;
        }
        if (fsize != 0)
        {
            Supervisor::DebugPrint("%s Decode ... \n", filename);
            buf = (u8 *)malloc(fsize);
            if (!buf)
            {
                return NULL;
            }

            g_Pbg4Archive.ReadDecompressEntry(filename, buf);
            return buf;
        }
#endif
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
#if defined(TH_EXTERNAL_ASSETS)
    const char *path = nullptr;
#if defined(__ANDROID__)
    path = SDL_GetAndroidExternalStoragePath();
#elif defined(__APPLE__) && TARGET_OS_IPHONE
    path = SDL_GetUserFolder(SDL_FOLDER_DOCUMENTS);
#endif
    if (path)
    {
        return std::string(path) + '/' + filename;
    }
#endif
#ifdef __3DS__
    const char *basePath = TH07_ASSET_ROOT;
#else
    const char *basePath = SDL_GetBasePath();
#endif
    if (basePath)
    {
        return std::string(basePath) + filename;
    }
    return std::string(filename);
}

std::string FileSystem::GetPrefPath(const char *filename)
{
#if defined(__EMSCRIPTEN__)
    return std::string("/savesth07/") + filename;
#elif defined(TH_EXTERNAL_ASSETS)
    return GetBasePath(filename);
#elif defined(__ANDROID__) || defined(__APPLE__)
    static char *prefPath = SDL_GetPrefPath("TeamShanghaiAlice", "th07");
    if (prefPath)
    {
        return std::string(prefPath) + filename;
    }
    return std::string(filename);
#else
    return std::string(filename);
#endif
}
