"""Делает бесшовный цикл из трека по фразовой сетке с кроссфейдом.

Зачем так: проверено четырьмя способами — песни не возвращаются в исходное
состояние (ни регистры AY, ни рабочая область плеера). Зато есть устойчивая
фразовая сетка: звук повторяется через период фразы. Режем по её кратному
и сшиваем конец с началом кроссфейдом — стык маскируется фазой фразы.

Запуск:
    python make_loop.py in.wav out.wav [--phrases 6] [--fade 0.8]
"""

import sys
import wave

import numpy as np


def load(path):
    with wave.open(path, "rb") as w:
        rate, n, ch = w.getframerate(), w.getnframes(), w.getnchannels()
        raw = w.readframes(n)
    data = np.frombuffer(raw, dtype=np.int16).astype(np.float32)
    if ch > 1:
        data = data.reshape(-1, ch).mean(axis=1)
    return data, rate


def save(path, data, rate):
    with wave.open(path, "wb") as w:
        w.setnchannels(1)
        w.setsampwidth(2)
        w.setframerate(rate)
        w.writeframes(np.clip(data, -32768, 32767).astype(np.int16).tobytes())


def phrase_period(data, rate, lo_s=4.0, hi_s=16.0):
    """Период фразы по автокорреляции спектрального отпечатка."""
    win, hop = 2048, 1024
    n = (len(data) - win) // hop
    window = np.hanning(win).astype(np.float32)
    bands = 32
    freqs = np.fft.rfftfreq(win, 1 / rate)
    edges = np.logspace(np.log10(60), np.log10(8000), bands + 1)
    idx = np.searchsorted(freqs, edges)

    feats = np.zeros((n, bands), dtype=np.float32)
    for i in range(n):
        spec = np.abs(np.fft.rfft(data[i * hop:i * hop + win] * window))
        for b in range(bands):
            feats[i, b] = spec[idx[b]:max(idx[b] + 1, idx[b + 1])].sum()
    feats = np.log1p(feats)
    feats = (feats - feats.mean(0)) / (feats.std(0) + 1e-6)

    fps = rate / hop
    prof = np.zeros(n, dtype=np.float64)
    for b in range(bands):
        x = feats[:, b].astype(np.float64)
        size = 1 << int(np.ceil(np.log2(2 * n)))
        f = np.fft.rfft(x, size)
        ac = np.fft.irfft(f * np.conj(f), size)[:n]
        if ac[0] > 0:
            ac /= ac[0]
        prof += ac
    prof /= bands

    lo, hi = int(lo_s * fps), min(int(hi_s * fps), n - 1)
    lags = np.arange(lo, hi)
    peaks = [(int(lags[i]), float(prof[lo:hi][i])) for i in range(1, len(lags) - 1)
             if prof[lo:hi][i] > prof[lo:hi][i - 1] and prof[lo:hi][i] > prof[lo:hi][i + 1]]
    peaks.sort(key=lambda x: -x[1])
    return peaks[0][0] / fps if peaks else None


def main():
    src, dst = sys.argv[1], sys.argv[2]
    phrases = int(sys.argv[3]) if len(sys.argv) > 3 else 6
    fade_s = float(sys.argv[4]) if len(sys.argv) > 4 else 0.8

    data, rate = load(src)
    total = len(data) / rate
    print(f"вход: {src}, {total:.1f} с")

    period = phrase_period(data, rate)
    if period is None:
        print("период фразы не найден, берём 10 с")
        period = 10.0
    print(f"период фразы: {period:.2f} с")

    loop_s = period * phrases
    if loop_s > total - 2:
        phrases = max(1, int((total - 2) / period))
        loop_s = period * phrases
    print(f"длина цикла: {phrases} фраз = {loop_s:.2f} с")

    loop_n = int(loop_s * rate)
    fade_n = int(fade_s * rate)
    if fade_n * 2 >= loop_n:
        fade_n = loop_n // 4

    body = data[:loop_n].copy()
    # хвост подмешиваем в начало: при переходе конец -> начало стык сглажен
    tail = body[loop_n - fade_n:loop_n]
    head = body[:fade_n].copy()
    ramp = np.linspace(0.0, 1.0, fade_n, dtype=np.float32)
    body[:fade_n] = head * ramp + tail * (0.6 * (1.0 - ramp))

    save(dst, body, rate)
    print(f"цикл записан: {dst}, {len(body)/rate:.2f} с, кроссфейд {fade_s:.2f} с")


if __name__ == "__main__":
    main()
