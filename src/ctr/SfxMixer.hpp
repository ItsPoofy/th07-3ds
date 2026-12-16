#pragma once
#include <cstdint>
#include <vector>

namespace CtrSfxMixer
{
// Reserve a small margin for resampling. Both music channels use the
// same level, so one bound keeps the stereo balance intact.
inline float OutputGain(float musicGain, int effectPeak)
{
    constexpr float ceiling = 0.97f;
    const float peak = musicGain + effectPeak / 32768.f;
    return peak > ceiling ? ceiling / peak : 1.f;
}

constexpr unsigned SampleRate = 44100, EffectCount = 38;
// Convert once on load; the audio callback only mixes prepared PCM.
void PreparePcm(std::vector<int16_t> &pcm, unsigned rate, unsigned channels);
void SetEffect(unsigned id, const int16_t *pcm, unsigned frames, unsigned channels, float gain);
void ResetVoices();
void Clear();
void Trigger(uint64_t mask);
void Render(int16_t *stereo, unsigned frames, int volume);
}
