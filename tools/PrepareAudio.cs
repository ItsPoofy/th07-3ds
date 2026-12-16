using System;
using System.IO;
using System.Collections.Generic;
using VGAudio.Codecs.GcAdpcm;

class PrepareAudio
{
    const int BlockFrames = 14336;

    class Block
    {
        public int frames;
        public short[] previous = new short[2];
        public short[] older = new short[2];
        public byte[][] channels = new byte[2][];
    }

    static short[][] ReadTrack(string path, int frames, out int rate)
    {
        using (var reader = new BinaryReader(File.OpenRead(path)))
        {
            if (reader.ReadUInt32() != 0x46464952)
                throw new InvalidDataException(path);
            reader.ReadUInt32();
            if (reader.ReadUInt32() != 0x45564157)
                throw new InvalidDataException(path);
            rate = 0;
            while (reader.BaseStream.Position + 8 <= reader.BaseStream.Length)
            {
                string id = new string(reader.ReadChars(4));
                uint size = reader.ReadUInt32();
                long end = reader.BaseStream.Position + size + (size & 1);
                if (id == "fmt " && size >= 16)
                {
                    if (reader.ReadUInt16() != 1 || reader.ReadUInt16() != 2)
                        throw new InvalidDataException("Expected stereo PCM");
                    rate = reader.ReadInt32();
                    reader.ReadUInt32();
                    if (reader.ReadUInt16() != 4 || reader.ReadUInt16() != 16)
                        throw new InvalidDataException("Expected PCM16");
                }
                if (id == "data" && rate > 0 && frames <= size / 4)
                {
                    byte[] raw = reader.ReadBytes(checked(frames * 4));
                    if (raw.Length != frames * 4)
                        throw new EndOfStreamException(path);
                    var samples = new short[][] { new short[frames], new short[frames] };
                    for (int i = 0; i < frames; i++)
                    {
                        samples[0][i] = BitConverter.ToInt16(raw, i * 4);
                        samples[1][i] = BitConverter.ToInt16(raw, i * 4 + 2);
                    }
                    return samples;
                }
                reader.BaseStream.Position = end;
            }
            throw new InvalidDataException("Missing or incomplete PCM data in " + path);
        }
    }

    // Check the reconstructed samples before saturation and carry the exact
    // predictor history into the next block, including the loop boundary.
    static bool DecodeBlock(byte[] data, int frames, short[] coefficients,
                            ref short previous, ref short older)
    {
        for (int i = 0; i < frames; i++)
        {
            int frame = i / 14 * 8;
            int header = data[frame];
            int predictor = (header >> 4) * 2;
            int packed = data[frame + 1 + i % 14 / 2];
            int value = (i & 1) == 0 ? packed >> 4 : packed & 15;
            if (value >= 8)
                value -= 16;
            int prediction = coefficients[predictor] * previous + coefficients[predictor + 1] * older;
            int sample = (value << (header & 15)) + ((prediction + 1024) >> 11);
            if (sample <= short.MinValue || sample >= short.MaxValue)
                return false;
            older = previous;
            previous = (short)sample;
        }
        return true;
    }

    static bool Encode(short[][] pcm, short[][] coefficients, int loopStart, int percent,
                       List<Block> blocks)
    {
        blocks.Clear();
        var previous = new short[2];
        var older = new short[2];
        int total = pcm[0].Length;
        for (int start = 0; start < total;)
        {
            int end = start < loopStart ? loopStart : total;
            int frames = Math.Min(BlockFrames, end - start);
            var block = new Block { frames = frames };
            for (int c = 0; c < 2; c++)
            {
                block.previous[c] = previous[c];
                block.older[c] = older[c];
                var samples = new short[frames];
                for (int i = 0; i < frames; i++)
                {
                    int scaled = pcm[c][start + i] * percent;
                    samples[i] = (short)((scaled + (scaled < 0 ? -50 : 50)) / 100);
                }
                var state = new GcAdpcmParameters { History1 = previous[c], History2 = older[c] };
                byte[] data = GcAdpcmEncoder.Encode(samples, coefficients[c], state);
                Array.Resize(ref data, (frames + 13) / 14 * 8);
                if (!DecodeBlock(data, frames, coefficients[c], ref previous[c], ref older[c]))
                    return false;
                block.channels[c] = data;
            }
            blocks.Add(block);
            start += frames;
        }
        return true;
    }

    static void WriteTrack(string path, int rate, int loopStart, int total,
                           short[][] coefficients, List<Block> blocks)
    {
        using (var writer = new BinaryWriter(File.Create(path)))
        {
            writer.Write(0x5053444e);
            writer.Write(1);
            writer.Write(rate);
            writer.Write(2);
            writer.Write(blocks.Count);
            writer.Write((loopStart + BlockFrames - 1) / BlockFrames);
            writer.Write(total);
            foreach (var channel in coefficients)
                foreach (short coefficient in channel)
                    writer.Write(coefficient);

            int offset = 92 + 24 * blocks.Count;
            foreach (var block in blocks)
            {
                int bytes = block.channels[0].Length;
                writer.Write(block.frames);
                writer.Write(bytes);
                writer.Write(offset);
                for (int c = 0; c < 2; c++)
                {
                    writer.Write((ushort)block.channels[c][0]);
                    writer.Write(block.previous[c]);
                    writer.Write(block.older[c]);
                }
                offset += bytes * 2;
            }
            foreach (var block in blocks)
                foreach (var channel in block.channels)
                    writer.Write(channel);
        }
    }

    static void Main(string[] args)
    {
        Directory.CreateDirectory(args[2]);
        foreach (string path in Directory.GetFiles(args[0], "*.wav"))
        {
            string name = Path.GetFileNameWithoutExtension(path);
            string pos = Path.Combine(args[1], name + ".pos");
            if (!File.Exists(pos))
                continue;
            int loopStart, total, rate;
            using (var reader = new BinaryReader(File.OpenRead(pos)))
            {
                loopStart = reader.ReadInt32();
                total = reader.ReadInt32();
            }
            if (loopStart < 0 || loopStart >= total)
                throw new InvalidDataException("Invalid loop points for " + name);
            var pcm = ReadTrack(path, total, out rate);
            var coefficients = new short[2][];
            for (int c = 0; c < 2; c++)
                coefficients[c] = GcAdpcmCoefficients.CalculateCoefficients(pcm[c]);

            // Retry the whole track at one stereo gain to avoid audible level changes.
            var blocks = new List<Block>();
            int percent = 100;
            while (!Encode(pcm, coefficients, loopStart, percent, blocks))
            {
                percent -= 4;
                if (percent < 60)
                    throw new InvalidDataException("Could not encode without clipping: " + name);
            }
            WriteTrack(Path.Combine(args[2], name + ".ndsp"), rate, loopStart, total, coefficients, blocks);
            Console.WriteLine("{0} {1}% {2} frames", name, percent, total);
        }
    }
}
