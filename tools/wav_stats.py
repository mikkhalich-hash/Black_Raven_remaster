"""Быстрый анализ WAV: длительность, громкость, спектр, картинка волны."""

import struct
import sys
import wave

import numpy as np
from PIL import Image, ImageDraw


def read_wav(path):
    with wave.open(path, "rb") as w:
        n = w.getnframes()
        rate = w.getframerate()
        ch = w.getnchannels()
        width = w.getsampwidth()
        raw = w.readframes(n)
    if width == 2:
        data = np.frombuffer(raw, dtype=np.int16).astype(np.float32) / 32768.0
    else:
        data = np.frombuffer(raw, dtype=np.uint8).astype(np.float32) / 128.0 - 1.0
    if ch > 1:
        data = data.reshape(-1, ch).mean(axis=1)
    return data, rate


def main():
    path = sys.argv[1]
    out_png = sys.argv[2] if len(sys.argv) > 2 else None
    data, rate = read_wav(path)
    dur = len(data) / rate
    peak = float(np.max(np.abs(data))) if len(data) else 0.0
    rms = float(np.sqrt(np.mean(data ** 2))) if len(data) else 0.0
    nonzero = int(np.count_nonzero(np.abs(data) > 1e-4))

    print(f"файл {path}")
    print(f"  частота {rate} Гц, длительность {dur:.2f} с, сэмплов {len(data)}")
    print(f"  пик {peak:.3f}, RMS {rms:.3f}, ненулевых сэмплов {nonzero} ({100*nonzero/max(1,len(data)):.1f}%)")

    # спектр: доля энергии в гармонических составляющих
    if len(data) > 4096:
        seg = data[: 1 << 15] if len(data) >= (1 << 15) else data
        spec = np.abs(np.fft.rfft(seg * np.hanning(len(seg))))
        freqs = np.fft.rfftfreq(len(seg), 1 / rate)
        band = (freqs > 60) & (freqs < 8000)
        total = float(spec[band].sum()) or 1.0
        top = np.argsort(spec[band])[-8:][::-1]
        peak_freqs = freqs[band][top]
        print("  сильнейшие частоты, Гц:", ", ".join(f"{f:.0f}" for f in peak_freqs[:6]))

        # распределение энергии по октавам
        for lo, hi in ((60, 250), (250, 1000), (1000, 4000), (4000, 8000)):
            m = (freqs >= lo) & (freqs < hi)
            share = 100 * spec[m].sum() / total
            print(f"    {lo:>4}-{hi:<4} Гц: {share:5.1f}%")

    if out_png:
        w, h = 900, 220
        img = Image.new("RGB", (w, h), (18, 20, 26))
        d = ImageDraw.Draw(img)
        d.line((0, h // 2, w, h // 2), fill=(50, 54, 64))
        step = max(1, len(data) // w)
        for x in range(w):
            chunk = data[x * step:(x + 1) * step]
            if len(chunk) == 0:
                continue
            lo = float(np.min(chunk))
            hi = float(np.max(chunk))
            d.line((x, h // 2 - hi * (h // 2 - 6), x, h // 2 - lo * (h // 2 - 6)),
                   fill=(120, 200, 255))
        img.save(out_png)
        print(f"  волна сохранена: {out_png}")


if __name__ == "__main__":
    main()
