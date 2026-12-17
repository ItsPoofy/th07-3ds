using System;
using System.IO;
using System.Linq;
using System.Security.Cryptography;
using System.Threading.Tasks;
using System.Collections.Generic;
using VGAudio.Codecs.GcAdpcm;

class PrepareAudio
{
    const int BlockFrames = 14336;

    // Highest whole-percent gain that passes DecodeBlock on the entire soundtrack.
    const int SoundtrackGain = 91;
    static readonly Dictionary<string, int> LoopStartByPcmHash = new Dictionary<string, int>
    {
        { "2A5DBD77170A425C149770150F5968AF484389523D1C26407D65D1F4F21468A5", 304320 }, // th07_01
        { "0F562A1E5E9A7385FAD816DC12AF007569CADDF93AF3F7E1C13F3C066DE3DEA1", 714720 }, // th07_02
        { "A5B585ABC540161F31686015C8C281907E69EDDE0692F3A4C12C791602B08B7E", 478120 }, // th07_03
        { "B7C91F7FE7A80F7C4AB1B4AA82A24D663E317C44D5C196CC8148742416511D5F", 1055510 }, // th07_04
        { "1E5179BA8C7D843164EEF03D143121C05041D9CD4ABEE79720BC0A3574EE3BF3", 161674 }, // th07_05
        { "8770DF2658518E9FC483624EBB0E548E917B65BD34A451E5C69C5B1455E28E80", 351104 }, // th07_06
        { "1F70199C062492DEC86DF9AA8248E8B2F33FC01B5314560B339153C492349839", 1254912 }, // th07_07
        { "70D9F82E5E2C4D1D29AEDF637437BBB29E8AAECDA0C281CCB96FD3656674306D", 358496 }, // th07_08
        { "BDD9F902D01BA3748F541C0B79D9E2F194360CD9FCF89D7F756ACCB48D86876A", 186560 }, // th07_09
        { "637DB3595FC39EDC9B5FEEB7E9F7C381EA9647DE82016A38ACDEAA4165CF4899", 431360 }, // th07_10
        { "67CE43DB0C0DF4B473FB2585249C44CF34549A992C48C6319051034971EE7D0E", 296704 }, // th07_11
        { "946D4737788BC633F42CB09F6AFCD1063C6F08D4567327E4E62CA9504092F9D9", 123392 }, // th07_12
        { "800B847C5FEB58D23DE4A3A2DED8682C7FF1233123AABA2E09D9FB9F464A40D6", 763776 }, // th07_13
        { "5B921BF3FB04DE74FA0000244B1A7E664F853E5F78494A95C3818BC046F98194", 2912512 }, // th07_13b
        { "2F932DF714B968C02368641A8A0AC751769A0DADC559E39FC32EF42A50092308", 206912 }, // th07_14
        { "DE84EFB006359C57286BAC7A488BDE284BBCC08D972C83E8543F3C22A7776A82", 1311424 }, // th07_15
        { "DA96492586DA2411F50F116753C86EDB261926B6B6AC9DC5C9BDCE836CA0A97F", 254720 }, // th07_16
        { "158902A2B80E211E67CEDC3CCBC6CF16C321A5F27DA36FE56D2640AC89F292C6", 64448 }, // th07_17
        { "7FBBA0FC578589A4888E9C0B46DF80E48ECC5C663B4893C5138D38F1B655DC40", 254720 }, // th07_18
        { "ECB441E5FA60744619366FE8BAE4D0251D55400AF1770C37C077F67D3D5D0889", 87360 }, // th07_19
    };

    static int InitialGain(byte[] pcm, int loopStart)
    {
        using (var sha = new SHA256CryptoServiceProvider())
        {
            string hash = BitConverter.ToString(sha.ComputeHash(pcm)).Replace("-", "");
            int knownLoop;
            return LoopStartByPcmHash.TryGetValue(hash, out knownLoop) && knownLoop == loopStart
                ? SoundtrackGain : 100;
        }
    }

    class Block
    {
        public int frames;
        public short[] previous = new short[2];
        public short[] older = new short[2];
        public byte[][] channels = new byte[2][];
    }

    static short[][] ReadTrack(string path, int frames, int loopStart, out int rate, out int percent)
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
                    percent = InitialGain(raw, loopStart);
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

    static void EncodeTrack(string path, string positions, string output)
    {
        string name = Path.GetFileNameWithoutExtension(path);
        string pos = Path.Combine(positions, name + ".pos");
        if (!File.Exists(pos))
            return;
        int loopStart, total, rate;
        using (var reader = new BinaryReader(File.OpenRead(pos)))
        {
            loopStart = reader.ReadInt32();
            total = reader.ReadInt32();
        }
        if (loopStart < 0 || loopStart >= total)
            throw new InvalidDataException("Invalid loop points for " + name);
        int percent;
        var pcm = ReadTrack(path, total, loopStart, out rate, out percent);
        var coefficients = new short[2][];
        for (int c = 0; c < 2; c++)
            coefficients[c] = GcAdpcmCoefficients.CalculateCoefficients(pcm[c]);

        // Retry the whole track at one stereo gain to avoid audible level changes.
        var blocks = new List<Block>();
        while (!Encode(pcm, coefficients, loopStart, percent, blocks))
        {
            percent -= 4;
            if (percent < 60)
                throw new InvalidDataException("Could not encode without clipping: " + name);
        }
        WriteTrack(Path.Combine(output, name + ".ndsp"), rate, loopStart, total, coefficients, blocks);
        Console.WriteLine("{0} {1}% {2} frames", name, percent, total);
    }

    static void Main(string[] args)
    {
        Directory.CreateDirectory(args[2]);
        // Each worker holds a full stereo track and the predictor analysis buffers.
        var options = new ParallelOptions {
            MaxDegreeOfParallelism = Math.Min(Environment.ProcessorCount, Environment.Is64BitProcess ? 8 : 2)
        };
        var tracks = Directory.GetFiles(args[0], "*.wav").OrderByDescending(path => new FileInfo(path).Length);
        Parallel.ForEach(tracks, options, path => EncodeTrack(path, args[1], args[2]));
    }
}
