"""Поиск точки склейки для зацикленных треков по звуку.

Идея: если трек играет по кругу, его спектральный профиль повторяется через
период цикла. Считаем признаки по кадрам (энергии в 32 полосах), нормируем,
ищем период автокорреляцией, затем уточняем начало цикла скользящим окном.

Запуск:
    python find_loop.py track.wav [--min 10] [--max 170]
"""

import sys
import wave

import numpy as np

SR = 44100
WIN = 2048
HOP = 1024
BANDS = 32


def load_wav(path):
    with wave.open(path, "rb") as w:
        rate = w.getframerate()
        raw = w.readframes(w.getnframes())
    data = np.frombuffer(raw, dtype=np.int16).astype(np.float32) / 32768.0
    return data, rate


def features(data, rate):
    n = (len(data) - WIN) // HOP
    if n < 8:
        return None, 0
    window = np.hanning(WIN).astype(np.float32)
    freqs = np.fft.rfftfreq(WIN, 1 / rate)
    edges = np.logspace(np.log10(60), np.log10(8000), BANDS + 1)
    idx = np.searchsorted(freqs, edges)

    feats = np.zeros((n, BANDS), dtype=np.float32)
    for i in range(n):
        seg = data[i * HOP:i * HOP + WIN] * window
        spec = np.abs(np.fft.rfft(seg))
        for b in range(BANDS):
            lo, hi = idx[b], max(idx[b] + 1, idx[b + 1])
            feats[i, b] = spec[lo:hi].sum()
    feats = np.log1p(feats)

    # z-нормировка по каждой полосе — убирает постоянный тембр
    mean = feats.mean(axis=0, keepdims=True)
    std = feats.std(axis=0, keepdims=True) + 1e-6
    return (feats - mean) / std, rate / HOP


def lag_profile(feats):
    """Автокорреляция признаков по всем полосам, усреднённая по полосам."""
    n = feats.shape[0]
    total = np.zeros(n, dtype=np.float64)
    for b in range(feats.shape[1]):
        x = feats[:, b].astype(np.float64)
        size = 1 << int(np.ceil(np.log2(2 * n)))
        f = np.fft.rfft(x, size)
        ac = np.fft.irfft(f * np.conj(f), size)[:n]
        if ac[0] > 0:
            ac /= ac[0]
        total += ac
    return total / feats.shape[1]


def best_start(feats, period, window=200):
    """Ищем смещение, где повтор наиболее точный."""
    n = feats.shape[0]
    best, best_sim = 0, -2.0
    for start in range(0, max(1, n - 2 * period - window), 25):
        a = feats[start:start + window]
        b = feats[start + period:start + period + window]
        if a.shape != b.shape or a.size == 0:
            continue
        num = float(np.sum(a * b))
        den = float(np.sqrt(np.sum(a * a) * np.sum(b * b))) + 1e-9
        sim = num / den
        if sim > best_sim:
            best_sim, best = sim, start
    return best, best_sim


def main():
    path = sys.argv[1]
    min_s = float(sys.argv[2]) if len(sys.argv) > 2 else 10.0
    max_s = float(sys.argv[3]) if len(sys.argv) > 3 else 170.0

    data, rate = load_wav(path)
    feats, fps = features(data, rate)
    if feats is None:
        print("слишком короткий файл")
        return
    print(f"файл {path}: {len(data)/rate:.1f} с, кадров признаков {feats.shape[0]} ({fps:.1f}/с)")

    prof = lag_profile(feats)
    lo = int(min_s * fps)
    hi = min(int(max_s * fps), len(prof) - 1)
    if hi <= lo:
        print("диапазон поиска пуст")
        return

    lags = np.arange(lo, hi)
    vals = prof[lo:hi]
    # локальные максимумы
    peaks = [(int(lags[i]), float(vals[i])) for i in range(1, len(vals) - 1)
             if vals[i] > vals[i - 1] and vals[i] > vals[i + 1]]
    peaks.sort(key=lambda x: -x[1])
    print("сильнейшие периоды:")
    for lag, val in peaks[:6]:
        print(f"  {lag/fps:7.2f} с  (кадров {lag})  сходство {val:.3f}")

    if not peaks:
        print("период не найден")
        return

    period = peaks[0][0]
    start, sim = best_start(feats, period)
    print(f"\nлучший период: {period/fps:.2f} с")
    print(f"начало цикла: {start/fps:.2f} с, точность совпадения {sim:.3f}")
    print(f"конец цикла:  {(start+period)/fps:.2f} с")

    # уточняем по сэмплам
    print(f"\nдля склейки: обрезать по {start/fps:.2f} с и зациклить длиной {period/fps:.2f} с")


if __name__ == "__main__":
    main()
