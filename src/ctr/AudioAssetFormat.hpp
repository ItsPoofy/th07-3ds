#pragma once
#include <3ds.h>
namespace CtrAudioAssets
{
constexpr u32 MusicMagic = 0x5053444e, PcmMagic = 0x334d4350;
constexpr u32 MinimumRate = 8000, MaximumRate = 48000, MaximumBlocks = 10000;
constexpr u32 MaximumBlockSamples = 14336, AdpcmFrameSamples = 14, AdpcmFrameBytes = 8;
struct MusicHeader
{
    u32 magic, version, rate, channels, blockCount, loopBlock, loopEnd;
};
struct Block
{
    u32 samples, bytes, offset;
    ndspAdpcmData context[2];
};
struct PcmHeader
{
    u32 magic, rate, channels, frames;
};
static_assert(sizeof(MusicHeader) == 28);
static_assert(sizeof(Block) == 24);
static_assert(sizeof(PcmHeader) == 16);
inline bool Valid(const MusicHeader &header)
{
    return header.magic == MusicMagic && header.version == 1 && header.channels == 2 && header.rate >= MinimumRate &&
           header.rate <= MaximumRate && header.blockCount > 0 && header.blockCount < MaximumBlocks &&
           header.loopBlock < header.blockCount;
}
inline bool Valid(const PcmHeader &header)
{
    return header.magic == PcmMagic && header.rate >= MinimumRate && header.rate <= MaximumRate &&
           header.channels >= 1 && header.channels <= 2 && header.frames > 0 && header.frames < MaximumRate * 30;
}
} // namespace CtrAudioAssets
