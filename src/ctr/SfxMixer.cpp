#include <touhou_ctr/EffectMixer.hpp>
#include "SfxMixer.hpp"
#include <algorithm>
#include <array>
#include <bit>
#include <cmath>

namespace
{
using namespace TouhouCtr::EffectMixer;
struct Voice
{
    unsigned position = 0, tail = 0, ramp = 0;
};
Effect effects[CtrSfxMixer::EffectCount];
Voice voices[CtrSfxMixer::EffectCount];
uint64_t playingMask = 0;
constexpr unsigned Chunk = 256;
int32_t mixed[Chunk * 2]; // Single callback owner; keep off NDSP's 4 KiB stack.

}

void CtrSfxMixer::SetEffect(unsigned id, const int16_t *pcm, unsigned frames, unsigned channels, float gain)
{
    effects[id] = {pcm, frames, channels, int(std::lround(gain * 32768.f)), int(std::lround(gain * 32768.f))};
}
void CtrSfxMixer::ResetVoices()
{
    playingMask = 0;
    for (auto &voice : voices)
        voice = {};
}
void CtrSfxMixer::Clear()
{
    ResetVoices();
    for (auto &effect : effects)
        effect = {};
}
void CtrSfxMixer::Trigger(uint64_t mask)
{
    while (mask)
    {
        const unsigned id = std::countr_zero(mask);
        mask &= mask - 1;
        if (!effects[id].pcm)
            continue;

        const uint64_t bit = uint64_t{1} << id;
        auto &voice = voices[id];
        // Restart an active effect with a short crossfade from its old cursor.
        voice.tail = voice.position;
        voice.ramp = (playingMask & bit) ? RampFrames : 0;
        voice.position = 0;
        playingMask |= bit;
    }
}

void CtrSfxMixer::Render(int16_t *stereo, unsigned frames, int volume)
{
    for (unsigned offset = 0; offset < frames; offset += Chunk)
    {
        auto *output = stereo + offset * 2;
        if (!playingMask)
        {
            std::fill_n(output, (frames - offset) * 2, 0);
            return;
        }

        const unsigned count = std::min(Chunk, frames - offset);
        std::fill_n(mixed, count * 2, 0);
        for (uint64_t active = playingMask; active; active &= active - 1)
        {
            const unsigned id = std::countr_zero(active);
            MixVoice(effects[id], voices[id], count, mixed);
            if (voices[id].position == effects[id].frames)
                playingMask &= ~(uint64_t{1} << id);
        }

        // The ARM11 has no divide instruction. Full volume needs no scaling.
        if (volume == 100)
            for (unsigned sample = 0; sample < count * 2; ++sample)
                output[sample] = LimitPeak(mixed[sample]);
        else
            for (unsigned sample = 0; sample < count * 2; ++sample)
                output[sample] = LimitPeak(mixed[sample] * volume / 100);
    }
}
