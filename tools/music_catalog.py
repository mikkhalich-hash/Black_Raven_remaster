"""Каталог саундтрека: длительность, размер, музыкальные характеристики.

Читает WAV/OGG из port/assets/music и пишет catalog.md и catalog.json.
Длительность OGG берётся через ffprobe, анализ — по WAV.
"""

import glob
import json
import os
import subprocess
import wave

import numpy as np


import os as _os

_REPO = _os.path.dirname(_os.path.dirname(_os.path.dirname(_os.path.abspath(__file__))))


def _repo(*parts):
    """Путь внутри репозитория — не зависит от того, куда склонирован проект."""
    return _os.path.join(_REPO, *parts)


MUSIC_DIR = _repo("port", "assets", "music")


def duration_ffprobe(path):
    try:
        out = subprocess.run(
            ["ffprobe", "-v", "error", "-show_entries", "format=duration",
             "-of", "default=nw=1:nk=1", path],
            capture_output=True, text=True, timeout=30)
        return float(out.stdout.strip() or 0)
    except Exception:
        return 0.0


def analyze_wav(path):
    with wave.open(path, "rb") as w:
        rate = w.getframerate()
        raw = w.readframes(w.getnframes())
    data = np.frombuffer(raw, dtype=np.int16).astype(np.float32) / 32768.0
    if len(data) < 4096:
        return {"rms": 0, "notes": 0, "top": []}

    win = int(rate * 0.5)
    freqs = []
    for i in range(len(data) // win):
        seg = data[i * win:(i + 1) * win]
        spec = np.abs(np.fft.rfft(seg * np.hanning(len(seg))))
        f = np.fft.rfftfreq(len(seg), 1 / rate)
        band = (f > 80) & (f < 2000)
        if band.any():
            freqs.append(float(f[band][np.argmax(spec[band])]))

    uniq = sorted({round(x) for x in freqs})
    rms = float(np.sqrt(np.mean(data ** 2)))
    return {"rms": round(rms, 3), "notes": len(uniq), "top": uniq[:8], "rate": rate}


def main():
    rows = []
    for wav in sorted(glob.glob(os.path.join(MUSIC_DIR, "*.wav"))):
        name = os.path.splitext(os.path.basename(wav))[0]
        if name.endswith("_loop"):
            continue
        ogg = os.path.join(MUSIC_DIR, name + ".ogg")
        loop_ogg = os.path.join(MUSIC_DIR, name + "_loop.ogg")
        info = analyze_wav(wav)
        rows.append({
            "name": name,
            "wav_kb": round(os.path.getsize(wav) / 1024),
            "ogg_kb": round(os.path.getsize(ogg) / 1024) if os.path.exists(ogg) else None,
            "seconds": round(duration_ffprobe(ogg if os.path.exists(ogg) else wav), 1),
            "loop_seconds": round(duration_ffprobe(loop_ogg), 1) if os.path.exists(loop_ogg) else None,
            "rms": info["rms"],
            "notes": info["notes"],
            "top_hz": info["top"],
        })

    with open(os.path.join(MUSIC_DIR, "catalog.json"), "w", encoding="utf-8") as fh:
        json.dump(rows, fh, ensure_ascii=False, indent=1)

    lines = ["# Саундтрек Black Raven", "",
             "Отрендерен из оригинальных `.mus`-плееров эталонным Z80-ядром,",
             "AY-модель — по UnrealSpeccyP, сжатие — OGG Vorbis (q5).", "",
             "Треки, которые играют бесконечно (плеер их не завершает), дополнительно",
             "сведены в бесшовный цикл: длина подобрана по фразовой сетке с кроссфейдом",
             "1.5 с; файлы `*_loop.ogg` зацикливаются целиком.", "",
             "| Трек | Время | WAV | OGG | Цикл | RMS | Различных нот | Основные частоты, Гц |",
             "|---|---:|---:|---:|---:|---:|---:|---|"]
    for r in rows:
        ogg = f"{r['ogg_kb']} КБ" if r["ogg_kb"] else "—"
        loop = f"{r['loop_seconds']} с" if r["loop_seconds"] else "—"
        top = ", ".join(str(x) for x in r["top_hz"][:5]) or "—"
        lines.append(f"| {r['name']} | {r['seconds']} с | {r['wav_kb']} КБ | {ogg} "
                     f"| {loop} | {r['rms']} | {r['notes']} | {top} |")

    total = sum(r["seconds"] for r in rows)
    lines += ["", f"Всего треков: **{len(rows)}**, общее время: **{total/60:.1f} мин**."]

    with open(os.path.join(MUSIC_DIR, "catalog.md"), "w", encoding="utf-8") as fh:
        fh.write("\n".join(lines) + "\n")

    print(f"каталог: {len(rows)} треков, {total/60:.1f} мин")
    for r in rows:
        print(f"  {r['name']:14} {r['seconds']:6.1f} с  нот {r['notes']:3}  {r['top_hz'][:4]}")


if __name__ == "__main__":
    main()
