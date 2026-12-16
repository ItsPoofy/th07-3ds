#pragma once

#include "GameErrorContext.hpp"
#include "ZunResult.hpp"
#include "inttypes.hpp"

enum AudioOpcode
{
    AUDIO_PRELOAD = 1,
    AUDIO_START = 2,
    AUDIO_STOP = 3,
    AUDIO_SHUTDOWN = 4,
    AUDIO_FADEOUT = 5,
    AUDIO_PAUSE = 6,
    AUDIO_UNPAUSE = 7
};

enum SoundIdx
{
    SOUND_SHOOTING = 0,
    SOUND_PICHUN = 4,
    SOUND_BOMB_SAKUYA_A = 5,
    SOUND_BOMB_REIMARI = 6,
    SOUND_BOMB_MARISA_A_FOCUS = 7,
    SOUND_SELECT = 10,
    SOUND_BACK = 11,
    SOUND_MOVE_MENU = 12,
    SOUND_BOMB_REIMU_A = 13,
    SOUND_BOMB = 14,
    SOUND_ENEMY_SPELLCARD_END = 15,
    SOUND_BOMB_SAKUMARI = 19,
    SOUND_ENEMY_DAMAGED = 20,
    SOUND_ITEM_GET = 21,
    SOUND_DIR_CHANGING = 25,
    SOUND_EXTEND = 28,
    SOUND_LOW_SPELL_TIME_WARNING = 29,
    SOUND_GRAZE = 30,
    SOUND_POWERUP = 31,
    SOUND_BORDER_ACTIVATE = 32,
    SOUND_BORDER_BREAK = 33,
    SOUND_BORDER_ACTIVATE2 = 36,
    SOUND_PAUSED = 37
};

struct ThWaveFormat
{
    u16 wFormatTag;
    u16 nChannels;
    u32 nSamplesPerSec;
    u32 nAvgBytesPerSec;
    u16 nBlockAlign;
    u16 wBitsPerSample;
    u16 cbSize;
};
static_assert(sizeof(ThWaveFormat) == 0x14);

struct ThBgmFormat
{
    char name[16];
    i32 startOffset;
    u32 preloadAllocSize;
    i32 introLength;
    i32 totalLength;
    ThWaveFormat format;
};
static_assert(sizeof(ThBgmFormat) == 0x34);

struct SoundBufferIdxVolume
{
    i32 bufferIdx;
    i16 volume;
    i16 field2_0x6;
};

struct SoundPlayerCommand
{
    i32 opcode;
    i32 arg1;
    i32 arg2;
    char string[256];
};

#define MAX_SOUND_COMMANDS 31

struct SoundPlayer
{
    SoundPlayer();

    i32 GetFmtIndexByName(const char *name);
    ZunResult InitializeSound();
    ZunResult InitSoundBuffers();
    ZunResult LoadBGM(i32 idx);
    ZunResult LoadFmt(const char *path);
    ZunResult LoadSound(i32 idx, const char *path);
    void PlaySoundByIdx(i32 idx, u32 unused);
    ZunResult PreloadBGM(i32 idx, const char *path);
    i32 ProcessQueues();
    void PushCommand(AudioOpcode opcode, i32 arg1, const char *arg2);
    ZunResult Release();
    ZunResult ReopenBGM(const char *name);
    ZunResult StartBGM(const char *path);
    void StopBGM();

    void FadeOut(f32 duration);
    bool MusicPosition(float &seconds, float &duration);
    void SeekMusic(float fraction);
    bool MusicPaused() const;
    i32 curBgmIdx = -1;
    ThBgmFormat *bgmFmtData = nullptr;
    char bgmArchivePath[512]{};
    i32 bgmSeekOffset;
};

extern SoundPlayer g_SoundPlayer;
