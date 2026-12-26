#pragma once
#include <cstdint>

namespace CtrSfxMixer
{
// Split the output range equally so simultaneous full-scale peaks fit.
constexpr float ChannelGain = 0.5f;
constexpr unsigned SampleRate = 44100, EffectCount = 38;
void SetEffect(unsigned id, const int16_t *pcm, unsigned frames, unsigned channels, float gain);
void ResetVoices();
void Clear();
void Trigger(uint64_t mask);
void Render(int16_t *stereo, unsigned frames, int volume);
}
