"""Проверка, что в WAV действительно музыка: центрированность и ход мелодии."""

import sys
import wave

import numpy as np


def main():
    path = sys.argv[1]
    with wave.open(path, "rb") as w:
        rate = w.getframerate()
        raw = w.readframes(w.getnframes())
    data = np.frombuffer(raw, dtype=np.int16).astype(np.float32) / 32768.0

    print(f"сэмплов {len(data)}, частота {rate}")
    print(f"среднее {data.mean():+.4f}, мин {data.min():+.3f}, макс {data.max():+.3f}")

    win = int(rate * 0.5)
    n = len(data) // win
    print("\nдоминирующая частота по окнам 0.5 с (80..2000 Гц):")
    freqs = []
    for i in range(n):
        seg = data[i * win:(i + 1) * win]
        if len(seg) < 1024:
            break
        spec = np.abs(np.fft.rfft(seg * np.hanning(len(seg))))
        f = np.fft.rfftfreq(len(seg), 1 / rate)
        band = (f > 80) & (f < 2000)
        if not band.any():
            continue
        peak = f[band][np.argmax(spec[band])]
        rms = float(np.sqrt(np.mean(seg ** 2)))
        freqs.append(peak)
        print(f"  {i*0.5:5.1f} с: {peak:7.1f} Гц   RMS {rms:.3f}")

    if freqs:
        uniq = sorted(set(round(f) for f in freqs))
        print(f"\nразличных высот: {len(uniq)} — {uniq[:15]}")
        print("вывод:", "мелодия меняется" if len(uniq) > 3 else "одна нота (подозрительно)")


if __name__ == "__main__":
    main()
