#include "AudioAssetFormat.hpp"
#include "SfxVoices.hpp"
#include "SfxMixer.hpp"
#include <3ds.h>
#include <algorithm>
#include <atomic>
#include <cstdio>
#include <string>
#include <vector>

namespace
{
constexpr unsigned Channel = 2, Frames = 512, Slots = 3, QueuedBuffers = 3;
constexpr unsigned BufferBytes = Frames * 2 * sizeof(int16_t);
struct Sample
{
    std::string path;
    std::vector<int16_t> pcm;
    unsigned channels;
};
struct Slot
{
    ndspWaveBuf wave{};
    int16_t *data = nullptr;
    int peak = 0;
};
std::vector<Sample> samples;
Slot slots[Slots];
void *output = nullptr;
unsigned nextSlot = 0;
float outputGain = 1.f;
float musicGain = 0.f;
int queuedPeak = 0;
std::atomic_bool active = false;
// ARM11 has native 32-bit atomics. TH07's 38 IDs span two words.
std::atomic<u32> requests[2]{};
static_assert(CtrSfxMixer::EffectCount <= 64);
std::atomic_int volume = 100;
LightEvent audioEvent;
LightLock effectLock;
Thread worker = nullptr;
std::atomic_bool quit = false;
void Pump();
void ReleaseStoppedBuffers();
void StopWorker();
void MixThread(void *)
{
    while (!quit.load(std::memory_order_acquire))
    {
        LightEvent_Wait(&audioEvent);
        if (quit.load(std::memory_order_acquire))
            break;
        Pump();
    }
}
} // namespace

bool CtrSfx::Initialize(int level)
{
    active.store(false, std::memory_order_release);
    if (!output)
        output = linearAlloc(Slots * BufferBytes);
    if (!output)
        return false;
    for (auto &word : requests)
        word = 0;
    volume = level;
    nextSlot = 0;
    LightEvent_Init(&audioEvent, RESET_ONESHOT);
    LightLock_Init(&effectLock);
    quit = false;
    CtrSfxMixer::ResetVoices();
    for (unsigned i = 0; i < Slots; i++)
    {
        slots[i] = {};
        slots[i].data = static_cast<int16_t *>(output) + i * Frames * 2;
    }
    ndspChnReset(Channel);
    ndspChnSetFormat(Channel, NDSP_FORMAT_STEREO_PCM16);
    ndspChnSetRate(Channel, CtrSfxMixer::SampleRate);
    ndspChnSetInterp(Channel, NDSP_INTERP_POLYPHASE);
    float mix[12]{};
    mix[0] = mix[1] = 1;
    queuedPeak = 0;
    outputGain = CtrSfxMixer::OutputGain(musicGain, 0);
    ndspSetMasterVol(outputGain);
    ndspChnSetMix(Channel, mix);
    active.store(true, std::memory_order_release);
    // Mix outside NDSP's 4 KiB callback stack at a higher priority than gameplay.
    worker = threadCreate(MixThread, nullptr, 32 * 1024, 0x19, -1, false);
    if (!worker)
    {
        ReleaseStoppedBuffers();
        return false;
    }
    LightEvent_Signal(&audioEvent);
    return true;
}
void CtrSfx::StopRequests()
{
    active.store(false, std::memory_order_release);
    for (auto &word : requests)
        word = 0;
}
namespace
{
void ReleaseStoppedBuffers()
{
    StopWorker();
    CtrSfxMixer::Clear();
    samples.clear();
    if (output)
        linearFree(output);
    output = nullptr;
    for (auto &slot : slots)
        slot = {};
}
void StopWorker()
{
    CtrSfx::StopRequests();
    quit.store(true, std::memory_order_release);
    if (worker)
    {
        LightEvent_Signal(&audioEvent);
        threadJoin(worker, U64_MAX);
        threadFree(worker);
        worker = nullptr;
    }
}

} // namespace
void CtrSfx::StopForDspShutdown()
{
    StopWorker();
}
void CtrSfx::ReleaseAfterDspShutdown()
{
    ReleaseStoppedBuffers();
}

bool CtrSfx::Load(int id, const char *filename, float gain)
{
    if (id < 0 || id >= int(CtrSfxMixer::EffectCount))
        return false;
    for (const auto &sample : samples)
        if (sample.path == filename)
        {
            if (worker)
                LightLock_Lock(&effectLock);
            CtrSfxMixer::SetEffect(id, sample.pcm.data(), sample.pcm.size() / sample.channels, sample.channels, gain);
            if (worker)
                LightLock_Unlock(&effectLock);
            return true;
        }
    FILE *file = fopen(filename, "rb");
    if (!file)
        return false;
    CtrAudioAssets::PcmHeader header{};
    bool ok = fread(&header, 1, sizeof(header), file) == sizeof(header) && CtrAudioAssets::Valid(header);
    std::vector<int16_t> pcm;
    if (ok)
    {
        pcm.resize(size_t(header.frames) * header.channels);
        const size_t bytes = pcm.size() * sizeof(int16_t);
        ok = fread(pcm.data(), 1, bytes, file) == bytes;
    }
    fclose(file);
    if (!ok)
        return false;
    CtrSfxMixer::PreparePcm(pcm, header.rate, header.channels);
    samples.push_back({filename, std::move(pcm), header.channels});
    const auto &sample = samples.back();
    if (worker)
        LightLock_Lock(&effectLock);
    CtrSfxMixer::SetEffect(id, sample.pcm.data(), sample.pcm.size() / sample.channels, sample.channels, gain);
    if (worker)
        LightLock_Unlock(&effectLock);
    return true;
}
void CtrSfx::Request(int id)
{
    if (!active.load(std::memory_order_acquire) || id < 0 || id >= int(CtrSfxMixer::EffectCount))
        return;
    // Coalesce triggers, never accumulate an audio event backlog.
    requests[id / 32].fetch_or(1u << (id % 32), std::memory_order_release);
}
void CtrSfx::SetVolume(int level)
{
    volume.store(level, std::memory_order_relaxed);
}
void CtrSfx::OnAudioFrame()
{
    if (active.load(std::memory_order_acquire))
        LightEvent_Signal(&audioEvent);
}
namespace
{
void UpdateOutputGain(int peak)
{
    queuedPeak = peak;
    // Apply the reduction before submitting the next buffer. Recover over
    // several buffers so rapid shots do not toggle the gain on every hit.
    const float target = CtrSfxMixer::OutputGain(musicGain, peak);
    const float gain = std::min(target, outputGain + 0.025f);
    if (gain != outputGain)
    {
        outputGain = gain;
        ndspSetMasterVol(gain);
    }
}

} // namespace

void CtrSfx::SetMusicGain(float gain)
{
    if (!active.load(std::memory_order_acquire))
        return;

    LightLock_Lock(&effectLock);
    musicGain = gain;
    // A track can start while a loud effect is already playing.
    const float target = CtrSfxMixer::OutputGain(gain, queuedPeak);
    if (target < outputGain)
    {
        outputGain = target;
        ndspSetMasterVol(target);
    }
    LightLock_Unlock(&effectLock);
}

namespace
{
void Pump()
{
    if (!active.load(std::memory_order_acquire))
        return;
    unsigned queued = 0;
    int peak = 0;
    for (const auto &slot : slots)
    {
        if (slot.wave.status == NDSP_WBUF_QUEUED || slot.wave.status == NDSP_WBUF_PLAYING)
        {
            ++queued;
            peak = std::max(peak, slot.peak);
        }
    }
    if (queued >= QueuedBuffers)
        return;
    LightLock_Lock(&effectLock);
    const uint64_t low = requests[0].exchange(0, std::memory_order_acquire);
    const uint64_t high = requests[1].exchange(0, std::memory_order_acquire);
    CtrSfxMixer::Trigger(low | (high << 32));
    // Three 11.6 ms buffers cover worker scheduling and DSP handoff jitter.
    while (queued < QueuedBuffers)
    {
        auto &slot = slots[nextSlot];
        if (slot.wave.status == NDSP_WBUF_QUEUED || slot.wave.status == NDSP_WBUF_PLAYING)
            break;
        CtrSfxMixer::Render(slot.data, Frames, volume.load(std::memory_order_relaxed));
        slot.peak = 0;
        for (unsigned i = 0; i < Frames * 2; ++i)
            slot.peak = std::max(slot.peak, std::abs(int(slot.data[i])));
        peak = std::max(peak, slot.peak);
        UpdateOutputGain(peak);
        DSP_FlushDataCache(slot.data, BufferBytes);
        slot.wave = {};
        slot.wave.data_pcm16 = slot.data;
        slot.wave.nsamples = Frames;
        ndspChnWaveBufAdd(Channel, &slot.wave);
        nextSlot = (nextSlot + 1) % Slots;
        ++queued;
    }
    LightLock_Unlock(&effectLock);
}
} // namespace
