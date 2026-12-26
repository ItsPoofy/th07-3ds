"""Read named TH07 title resources from the user's PBG4 archive."""
import struct


def decompress(data, size):
    window = bytearray(8192)
    output = bytearray()
    bit = 0

    def read(count):
        nonlocal bit
        value = 0
        for _ in range(count):
            value = (value << 1) | ((data[bit // 8] >> (7 - bit % 8)) & 1)
            bit += 1
        return value

    def emit(value):
        window[(len(output) + 1) % 8192] = value
        output.append(value)

    while len(output) < size:
        if read(1):
            emit(read(8))
            continue

        start = read(13)
        if not start:
            break
        # Back-references may overlap their output, so look up each byte
        # only after writing the preceding byte into the ring buffer.
        for index in range(read(4) + 3):
            emit(window[(start + index) % 8192])
    if len(output) != size:
        raise ValueError("Incomplete PBG4 entry")
    return output


class Archive:
    def __init__(self, path):
        self.data = path.read_bytes()
        magic, count, offset, size = struct.unpack_from("<4sIII", self.data)
        if magic != b"PBG4":
            raise ValueError("Expected TH07 PBG4 archive")
        table = decompress(self.data[offset:],size)
        self.entries = {}
        cursor = 0
        for _ in range(count):
            end = table.index(0,cursor)
            name = table[cursor:end].decode("cp932")
            self.entries[name] = struct.unpack_from("<II",table,end+1)
            cursor = end+13

    def read(self,name):
        start,size = self.entries[name]
        return decompress(memoryview(self.data)[start:],size)
