"""Replay CRYO_FMOD_RECORD synthesis inputs and compare native/guest PCM."""
import argparse
import math
import struct
from pathlib import Path


def f32(value):
    return struct.unpack('<f', struct.pack('<f', value))[0]


def replay(phase, cw, scale, src, window):
    def pcm(value):
        value = f32(value * scale)
        mode = (cw >> 10) & 3
        if not math.isfinite(value):
            integer = -2147483648
        else:
            integer = (round, math.floor, math.ceil, math.trunc)[mode](value)
            if not -2147483648 <= integer <= 2147483647:
                integer = -2147483648
        return max(-32768, min(32767, integer))

    out = []
    for i in range(16):
        total = window[i * 32] * src[i * 16]
        for j in range(1, 16):
            product = window[i * 32 + j] * src[i * 16 + j]
            total = total - product if j & 1 else total + product
        out.append(pcm(total))
    total = window[514] * src[258]
    total += window[512] * src[256]
    for j in range(4, 16, 2):
        total += window[512 + j] * src[256 + j]
    out.append(pcm(total))
    for i in range(15):
        w = 478 + phase * 2 - i * 32
        a = 240 - i * 16
        total = -(window[w + 1] * src[a])
        for j in range(1, 16):
            total -= window[w + 1 - j] * src[a + j]
        out.append(pcm(total))
    return out


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('records', type=Path)
    args = parser.parse_args()
    data = args.records.read_bytes()
    record = struct.Struct('<III f 272f 528f 32h 32h')
    assert data and len(data) % record.size == 0, 'Invalid record length'
    maximum = replay_maximum = 0
    nonzero = 0
    for pos in range(0, len(data), record.size):
        values = record.unpack_from(data, pos)
        magic, phase, cw, scale = values[:4]
        assert magic == 0x31534D46 and 0 <= phase <= 16
        src, window = values[4:276], values[276:804]
        native, guest = values[804:836], values[836:868]
        expected = replay(phase, cw, scale, src, window)
        maximum = max(maximum, max(abs(a - b) for a, b in zip(native, guest)))
        replay_maximum = max(replay_maximum, max(abs(a - b) for a, b in zip(expected, native)))
        nonzero += sum(x != 0 for x in guest)
    assert maximum <= 1 and replay_maximum == 0, (maximum, replay_maximum)
    print(f'records={len(data)//record.size} samples={len(data)//record.size*32} nonzero={nonzero} native_guest_max_abs_diff={maximum} replay_native_max_abs_diff={replay_maximum}')


if __name__ == '__main__':
    main()
