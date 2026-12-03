"""Выбирает длину цикла перебором: максимум спектральной непрерывности стыка."""

import sys

import numpy as np

from make_loop import load, phrase_period, save


def seam_similarity(d, rate, w_s=0.35):
    w = int(w_s * rate)
    def bands(seg):
        win = np.hanning(len(seg))
        spec = np.abs(np.fft.rfft(seg * win))
        f = np.fft.rfftfreq(len(seg), 1 / rate)
        edges = np.logspace(np.log10(60), np.log10(8000), 25)
        idx = np.searchsorted(f, edges)
        v = np.array([spec[idx[i]:max(idx[i] + 1, idx[i + 1])].sum() for i in range(24)])
        return v / (np.linalg.norm(v) + 1e-9)
    return float(np.sum(bands(d[-w:]) * bands(d[:w])))


def build(data, rate, loop_n, fade_n):
    body = data[:loop_n].copy()
    tail = body[loop_n - fade_n:loop_n].astype(np.float32)
    head = body[:fade_n].astype(np.float32)
    t = np.linspace(0.0, 1.0, fade_n, dtype=np.float32)
    body[:fade_n] = head * np.sqrt(t) + tail * np.sqrt(1.0 - t)
    return body


def main():
    src, dst = sys.argv[1], sys.argv[2]
    fade_s = float(sys.argv[3]) if len(sys.argv) > 3 else 1.5

    data, rate = load(src)
    total = len(data) / rate
    period = phrase_period(data, rate) or 10.0
    print(f"{src}: {total:.1f} с, фраза {period:.2f} с")

    best = None
    for k in range(2, 13):
        loop_n = int(period * k * rate)
        if loop_n > len(data) - 2 * rate:
            break
        body = build(data, rate, loop_n, int(fade_s * rate))
        q = seam_similarity(body, rate)
        print(f"  {k:2} фраз -> {loop_n/rate:6.2f} с, стык {q:.3f}")
        # предпочитаем длинный цикл, если стык достаточно ровный
        if q >= 0.92 and (best is None or q >= 0.92 and len(body) > len(best[1])):
            best = (k, body, q)
        elif best is None or q > best[2]:
            best = (k, body, q)

    if best is None:
        print("не удалось построить цикл")
        return
    k, body, q = best
    save(dst, body, rate)
    print(f"\nвыбран вариант {k} фраз = {len(body)/rate:.2f} с, стык {q:.3f} -> {dst}")


if __name__ == "__main__":
    main()
