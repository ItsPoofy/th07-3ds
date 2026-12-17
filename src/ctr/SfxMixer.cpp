#include "SfxMixer.hpp"
#include <algorithm>
#include <array>
#include <bit>
#include <cmath>

namespace
{
constexpr unsigned RampFrames = 32, Taps = 16, Phases = 256;
struct Effect
{
    const int16_t *pcm = nullptr;
    unsigned frames = 0, channels = 0;
    int gain = 0;
};
struct Voice
{
    unsigned position = 0, tail = 0, ramp = 0;
};
Effect effects[CtrSfxMixer::EffectCount];
Voice voices[CtrSfxMixer::EffectCount];
uint64_t playingMask = 0;
constexpr unsigned Chunk = 256;
int32_t mixed[Chunk * 2]; // Single callback owner; keep off NDSP's 4 KiB stack.

// Keep quiet effects linear and round off peaks when voices overlap.
int16_t LimitPeak(int sample)
{
    constexpr int knee = 24576;
    constexpr int range = 32768 - knee;
    const int magnitude = std::abs(sample);
    if (magnitude <= knee)
        return int16_t(sample);

    const int excess = magnitude - knee;
    const int limited = 32768 - range * range / (range + excess);
    return int16_t(sample < 0 ? -limited : limited);
}

int Sample(const Effect &effect, unsigned frame, unsigned channel)
{
    return frame < effect.frames ? effect.pcm[frame * effect.channels + channel] : 0;
}
void MixVoice(const Effect &effect, Voice &voice, unsigned count)
{
    const unsigned length = std::min(count, effect.frames - voice.position);
    const unsigned rampFrames = std::min(length, voice.ramp);
    for (unsigned frame = 0; frame < rampFrames; frame++)
    {
        int left = Sample(effect, voice.position, 0);
        int right = effect.channels == 1 ? left : Sample(effect, voice.position, 1);
        const int oldLeft = Sample(effect, voice.tail, 0);
        const int oldRight = effect.channels == 1 ? oldLeft : Sample(effect, voice.tail, 1);
        left = (left * int(RampFrames - voice.ramp) + oldLeft * int(voice.ramp)) / int(RampFrames);
        right = (right * int(RampFrames - voice.ramp) + oldRight * int(voice.ramp)) / int(RampFrames);
        ++voice.tail;
        --voice.ramp;
        mixed[frame * 2] += (left * effect.gain) >> 15;
        mixed[frame * 2 + 1] += (right * effect.gain) >> 15;
        ++voice.position;
    }
    // The remaining range is inside this sample and has no restart crossfade.
    const int16_t *pcm = effect.pcm + voice.position * effect.channels;
    if (effect.channels == 1)
    {
        for (unsigned frame = rampFrames; frame < length; frame++)
        {
            const int value = (*pcm++ * effect.gain) >> 15;
            mixed[frame * 2] += value;
            mixed[frame * 2 + 1] += value;
        }
    }
    else
    {
        for (unsigned frame = rampFrames; frame < length; frame++)
        {
            mixed[frame * 2] += (int(pcm[0]) * effect.gain) >> 15;
            mixed[frame * 2 + 1] += (int(pcm[1]) * effect.gain) >> 15;
            pcm += 2;
        }
    }
    voice.position += length - rampFrames;
}
}

void CtrSfxMixer::PreparePcm(std::vector<int16_t> &pcm, unsigned rate, unsigned channels)
{
    if (rate == SampleRate)
        return;
    // A windowed-sinc polyphase resampler avoids doing sample-rate conversion
    // per voice in the callback. Coefficients are shared across this whole sample.
    std::array<std::array<float, Taps>, Phases> filters{};
    constexpr double pi = 3.14159265358979323846;
    const double cutoff = std::min(1., double(SampleRate) / rate);
    for (unsigned phase = 0; phase < Phases; phase++)
    {
        double sum = 0;
        for (unsigned tap = 0; tap < Taps; tap++)
        {
            const double x = int(tap) - int(Taps / 2 - 1) - double(phase) / Phases;
            const double sinc = std::abs(x) < 1.e-9 ? cutoff : std::sin(pi * x * cutoff) / (pi * x);
            const double window = .5 + .5 * std::cos(pi * x / (Taps / 2));
            filters[phase][tap] = float(sinc * window);
            sum += filters[phase][tap];
        }
        for (auto &coefficient : filters[phase])
            coefficient = float(coefficient / sum);
    }
    const unsigned sourceFrames = pcm.size() / channels;
    const unsigned frames = (uint64_t(sourceFrames) * SampleRate + rate - 1) / rate;
    std::vector<int16_t> output(size_t(frames) * channels);
    for (unsigned frame = 0; frame < frames; frame++)
    {
        const uint64_t position = uint64_t(frame) * rate;
        const int center = position / SampleRate;
        const auto &filter = filters[(position % SampleRate) * Phases / SampleRate];
        for (unsigned channel = 0; channel < channels; channel++)
        {
            float value = 0;
            for (unsigned tap = 0; tap < Taps; tap++)
            {
                const int index = center + int(tap) - int(Taps / 2 - 1);
                if (index >= 0 && index < int(sourceFrames))
                    value += pcm[size_t(index) * channels + channel] * filter[tap];
            }
            output[size_t(frame) * channels + channel] = int16_t(std::clamp(std::lround(value), -32768l, 32767l));
        }
    }
    pcm.swap(output);
}

void CtrSfxMixer::SetEffect(unsigned id, const int16_t *pcm, unsigned frames, unsigned channels, float gain)
{
    effects[id] = {pcm, frames, channels, int(std::lround(gain * 32768.f))};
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
            MixVoice(effects[id], voices[id], count);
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
