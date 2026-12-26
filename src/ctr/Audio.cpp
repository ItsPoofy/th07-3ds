#include <opendsp.h>
#include "MusicHistory.hpp"
#include "AssetRoot.hpp"
#include "Diagnostics.hpp"
#include "AudioAssetFormat.hpp"
#include <vector>
#include <string>
#include "Display.hpp"
#include "FileSystem.hpp"
#include "Menu.hpp"
#include "SoundData.hpp"
#include "SfxMixer.hpp"
#include "SfxVoices.hpp"
#include "Supervisor.hpp"
#include <3ds.h>
#include <SDL3/SDL.h>
#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <iterator>

SoundPlayer g_SoundPlayer;
SoundPlayer::SoundPlayer() = default;

namespace
{
using namespace CtrAudioAssets;
constexpr int BlockSize = MaximumBlockSamples / AdpcmFrameSamples * AdpcmFrameBytes;
static_assert(CtrSfxMixer::EffectCount == std::size(SOUND_BUFFER_IDX_VOL));
uint64_t triggered = 0;
struct Slot
{
    ndspWaveBuf wave[2]{};
    std::atomic<u32> start{0};
};
Slot stream[4];
MusicHeader header{};
u16 coefficients[2][16];
u32 clearedAt;
std::vector<Block> blocks;
std::vector<u32> starts;
unsigned nextBlock, nextSlot, lastPosition;
bool ready;
FILE *music;
int trackCount, slots[16];

std::string AudioPath(const char *path, const char *extension)
{
    const char *slash = strrchr(path, '/');
    std::string name = slash ? slash + 1 : path;
    return TH07_ASSET_ROOT "audio/" + name.substr(0, name.rfind('.')) + extension;
}

int fadeFrames, fadeLeft;
Thread musicWorker;
LightEvent stopMusic;
std::atomic<bool> streamFailed{false};
int appliedMusicVolume = -1;
// TH07 uses DirectSound hundredths of a decibel, with 0 dB at track start.
float PcGain(int hundredthsDb)
{
    return std::pow(10.f, hundredthsDb / 2000.f);
}

void MusicVolume(int hundredthsDb = 0)
{
    const float gain = CtrSfxMixer::ChannelGain * PcGain(hundredthsDb) * (Ctr::settings.bgm / 10.f);
    float left[12] = {gain, 0}, right[12] = {0, gain};
    ndspChnSetMix(0, left);
    ndspChnSetMix(1, right);
}
bool Pump()
{
    for (unsigned i = 0; i < std::size(stream); ++i)
    {
        auto &slot = stream[nextSlot];
        for (auto &wave : slot.wave)
        {
            if (wave.status == NDSP_WBUF_QUEUED || wave.status == NDSP_WBUF_PLAYING)
                return true;
        }
        auto &block = blocks[nextBlock];
        if (fseek(music, block.offset, SEEK_SET))
            return false;
        slot.start.store(starts[nextBlock]);
        for (int c = 0; c < 2; ++c)
        {
            auto &wave = slot.wave[c];
            if (fread(wave.data_adpcm, 1, block.bytes, music) != block.bytes)
                return false;
            DSP_FlushDataCache(wave.data_adpcm, block.bytes);
            wave.nsamples = block.samples;
            wave.adpcm_data = &block.context[c];
        }
        ndspChnWaveBufAdd(0, &slot.wave[0]);
        ndspChnWaveBufAdd(1, &slot.wave[1]);
        nextSlot = (nextSlot + 1) % std::size(stream);
        if (++nextBlock == blocks.size())
            nextBlock = header.loopBlock;
    }
    return true;
}

// After priming, only this thread touches the archive cursor or submits music buffers.
// StopBGM joins it before closing the file, clearing both channels or changing tracks.
void StreamMusic(void *)
{
    constexpr s64 pollIntervalNs = 20'000'000;
    while (LightEvent_WaitTimeout(&stopMusic, pollIntervalNs) != 0)
    {
        if (!Pump())
        {
            streamFailed.store(true);
            return;
        }
    }
}
} // namespace

ZunResult SoundPlayer::InitializeSound()
{
    if (R_FAILED(opendspInit()))
    {
        TouhouCtr::Log::Error("DSP unavailable");
        return ZUN_ERROR;
    }
    TouhouCtr::Log::Audio("DSP ready");
    ready = true;
    ndspSetOutputMode(NDSP_OUTPUT_STEREO);
    // The default cubic curve also changes loud solo music.
    ndspSetClippingMode(NDSP_CLIP_NORMAL);
    std::fill_n(slots, 16, -1);
    triggered = 0;
    if (!CtrSfx::Initialize(Ctr::settings.sfx * 10))
    {
        TouhouCtr::Log::Error("PCM16 mixer unavailable");
        Release();
        return ZUN_ERROR;
    }
    ndspSetCallback([](void *) { CtrSfx::OnAudioFrame(); }, nullptr);
    for (auto &slot : stream)
    {
        for (auto &wave : slot.wave)
        {
            wave.data_vaddr = linearAlloc(BlockSize);
            if (!wave.data_vaddr)
            {
                Release();
                return ZUN_ERROR;
            }
        }
    }
    return ZUN_SUCCESS;
}
ZunResult SoundPlayer::LoadFmt(const char *path)
{
    bgmFmtData = reinterpret_cast<ThBgmFormat *>(FileSystem::OpenFile(path, 0));
    trackCount = bgmFmtData ? g_LastFileSize / sizeof(ThBgmFormat) : 0;
    return trackCount ? ZUN_SUCCESS : ZUN_ERROR;
}
i32 SoundPlayer::GetFmtIndexByName(const char *path)
{
    const char *name = strrchr(path, '/');
    name = name ? name + 1 : path;
    for (int i = 0; i < trackCount; i++)
    {
        if (!strncmp(name, bgmFmtData[i].name, 16))
        {
            return i;
        }
    }
    return -1;
}
ZunResult SoundPlayer::StartBGM(const char *)
{
    StopBGM();
    return ZUN_SUCCESS;
}
static void ClearStream()
{
    if (musicWorker)
    {
        LightEvent_Signal(&stopMusic);
        threadJoin(musicWorker, U64_MAX);
        threadFree(musicWorker);
        musicWorker = nullptr;
    }
    streamFailed.store(false);
    if (ready)
    {
        ndspChnSetPaused(0, true);
        ndspChnSetPaused(1, true);
        ndspChnWaveBufClear(0);
        ndspChnWaveBufClear(1);
        clearedAt = ndspGetFrameCount();
    }
    for (auto &slot : stream)
        for (auto &wave : slot.wave)
            wave.status = NDSP_WBUF_FREE;
}
void SoundPlayer::StopBGM()
{
    ClearStream();
    if (music)
        fclose(music);
    music = nullptr;
    curBgmIdx = -1;
    fadeLeft = 0;
}
static bool StartStream(unsigned index, bool paused)
{
    nextBlock = index;
    nextSlot = 0;
    lastPosition = starts[index];
    // Wait for the DSP to retire the old queue before reusing the same buffers.
    const auto waitStart = SDL_GetTicks();
    while (u32(ndspGetFrameCount() - clearedAt) < 2)
    {
        if (aptShouldClose() || SDL_GetTicks() - waitStart >= 1000)
            return false;
        SDL_Delay(1);
    }
    for (int c = 0; c < 2; ++c)
    {
        ndspChnReset(c);
        ndspChnSetPaused(c, true);
        ndspChnSetInterp(c, NDSP_INTERP_POLYPHASE);
        ndspChnSetFormat(c, NDSP_FORMAT_MONO_ADPCM);
        ndspChnSetRate(c, header.rate);
        ndspChnSetAdpcmCoefs(c, coefficients[c]);
    }
    MusicVolume();
    appliedMusicVolume = Ctr::settings.bgm;
    if (!Pump())
        return false;
    ndspChnSetPaused(0, paused);
    ndspChnSetPaused(1, paused);
    LightEvent_Init(&stopMusic, RESET_STICKY);
    musicWorker = threadCreate(StreamMusic, nullptr, 32 * 1024, 0x30, -1, false);
    if (!musicWorker)
        TouhouCtr::Log::Error("Music worker unavailable, using synchronous refills");
    return true;
}
bool SoundPlayer::MusicPosition(float &seconds, float &duration)
{
    if (!music)
        return false;
    for (auto &slot : stream)
    {
        if (slot.wave[0].status == NDSP_WBUF_PLAYING)
        {
            lastPosition = slot.start.load() + ndspChnGetSamplePos(0);
            break;
        }
    }
    seconds = float(lastPosition) / header.rate;
    duration = float(header.loopEnd) / header.rate;
    return true;
}
bool SoundPlayer::MusicPaused() const
{
    return music && ndspChnIsPaused(0);
}
void SoundPlayer::SeekMusic(float fraction)
{
    if (!music)
        return;
    const bool paused = MusicPaused();
    const u32 target = std::clamp(fraction, 0.f, 1.f) * (header.loopEnd - 1);
    const auto index = std::upper_bound(starts.begin(), starts.end(), target) - starts.begin() - 1;
    ClearStream();
    if (!StartStream(index, paused))
        StopBGM();
}
static bool ReadTrack(const ThBgmFormat &fmt)
{
    if (!music || fread(&header, sizeof(header), 1, music) != 1 || !Valid(header) ||
        header.rate != fmt.format.nSamplesPerSec || header.loopEnd * 4 != u32(fmt.totalLength) ||
        fread(coefficients, sizeof(coefficients), 1, music) != 1)
        return false;
    blocks.resize(header.blockCount);
    starts.resize(header.blockCount);
    if (fread(blocks.data(), sizeof(Block), blocks.size(), music) != blocks.size())
        return false;
    u32 offset = ftell(music), frames = 0;
    for (unsigned i = 0; i < blocks.size(); ++i)
    {
        const auto &block = blocks[i];
        if (!block.samples || block.samples > MaximumBlockSamples || block.offset != offset ||
            block.bytes != ((block.samples + 13) / 14) * 8)
            return false;
        starts[i] = frames;
        frames += block.samples;
        offset += block.bytes * 2;
    }
    if (frames != header.loopEnd || starts[header.loopBlock] * 4 != u32(fmt.introLength) ||
        fseek(music, 0, SEEK_END) || ftell(music) != long(offset))
        return false;
    return true;
}
ZunResult SoundPlayer::LoadBGM(i32 index)
{
    StopBGM();
    if (!ready || aptShouldClose() || index < 0 || index >= trackCount)
        return ZUN_ERROR;
    auto &fmt = bgmFmtData[index];
    const auto path = AudioPath(fmt.name, ".ndsp");
    music = fopen(path.c_str(), "rb");
    if (!ReadTrack(fmt) || !StartStream(0, false))
    {
        StopBGM();
        TouhouCtr::Log::Error("Failed to start DSP-ADPCM stream");
        return ZUN_ERROR;
    }
    MusicHistory::Encounter(fmt.name);
    curBgmIdx = index;
    TouhouCtr::Log::Audio("music %d: %s", int(index), path.c_str());
    return ZUN_SUCCESS;
}
void SoundPlayer::FadeOut(float duration)
{
    fadeFrames = fadeLeft = std::max(1, int(duration * 60));
}
void SoundPlayer::PushCommand(AudioOpcode op, i32 index, const char *name)
{
    if (!ready)
    {
        return;
    }
    switch (op)
    {
    case AUDIO_PRELOAD:
        if (unsigned(index) < 16)
        {
            slots[index] = GetFmtIndexByName(name);
        }
        break;
    case AUDIO_START:
        if (index < 0)
        {
            LoadBGM(GetFmtIndexByName(name));
        }
        else if (index < 16)
        {
            LoadBGM(slots[index]);
        }
        break;
    case AUDIO_PAUSE:
    case AUDIO_UNPAUSE:
        ndspChnSetPaused(0, op == AUDIO_PAUSE);
        ndspChnSetPaused(1, op == AUDIO_PAUSE);
        break;
    case AUDIO_FADEOUT:
        FadeOut(index);
        break;
    case AUDIO_STOP:
    case AUDIO_SHUTDOWN:
        StopBGM();
        break;
    }
}
ZunResult SoundPlayer::LoadSound(i32 id, const char *path)
{
    const float gain = PcGain(SOUND_BUFFER_IDX_VOL[id].volume);
    return CtrSfx::Load(id, AudioPath(path, ".pcm").c_str(), gain) ? ZUN_SUCCESS : ZUN_ERROR;
}
ZunResult SoundPlayer::InitSoundBuffers()
{
    if (!ready)
        return ZUN_ERROR;
    for (unsigned id = 0; id < CtrSfxMixer::EffectCount; ++id)
    {
        const auto *path = g_SFXList[SOUND_BUFFER_IDX_VOL[id].bufferIdx];
        if (LoadSound(id, path) != ZUN_SUCCESS)
        {
            TouhouCtr::Log::Error("failed to load sound effect %u: %s", id, path);
            return ZUN_ERROR;
        }
    }
    TouhouCtr::Log::Audio("38-voice PCM16 mixer ready");
    return ZUN_SUCCESS;
}
void SoundPlayer::PlaySoundByIdx(i32 id, u32)
{
    if (!ready || !g_Supervisor.cfg.playSounds || unsigned(id) >= CtrSfxMixer::EffectCount)
        return;
    const auto bit = uint64_t{1} << id;
    if (!(triggered & bit))
    {
        triggered |= bit;
        CtrSfx::Request(id);
    }
}
i32 SoundPlayer::ProcessQueues()
{
    triggered = 0;
    CtrSfx::SetVolume(Ctr::settings.sfx * 10);
    if (music && (streamFailed.load() || (!musicWorker && !Pump())))
    {
        StopBGM();
    }
    if (music && !fadeLeft && appliedMusicVolume != Ctr::settings.bgm)
    {
        appliedMusicVolume = Ctr::settings.bgm;
        MusicVolume();
    }
    if (music && fadeLeft)
    {
        if (--fadeLeft == 0)
        {
            StopBGM();
        }
        else
        {
            // The PC game truncates the remaining fraction before subtracting 50 dB.
            MusicVolume(5000 * fadeLeft / fadeFrames - 5000);
        }
    }
    return 0;
}
ZunResult SoundPlayer::Release()
{
    StopBGM();
    if (ready)
    {
        CtrSfx::StopForDspShutdown();
        ndspChnWaveBufClear(2);
        opendspExit();
        ndspSetCallback(nullptr, nullptr);
        CtrSfx::ReleaseAfterDspShutdown();
    }
    ready = false;
    for (auto &slot : stream)
    {
        for (auto &wave : slot.wave)
        {
            linearFree(wave.data_pcm16);
            wave = {};
        }
    }
    free(bgmFmtData);
    bgmFmtData = nullptr;
    return ZUN_SUCCESS;
}
