# Как получены WAV-файлы музыки

Саундтрек в `port/assets/music/*.wav` — это **не запись эмулятора и не
скриншот-захват**. Файлы `.mus` в оригинале — самозвучащие плееры: в них
лежит Z80-код, который сам пишет в порты AY-3.8910. Поэтому музыка
получается так:

1. Z80-ядро исполняет код плеера из `.mus`.
2. Перехватываются все записи в порты `0xFFFD`/`0xBFFD` (AY).
3. Поток записей «кадр — регистр — значение» сохраняется в JSON.
4. Длительность трека определяется по потоку (трек кончается сам или
   зациклен).
5. Поток синтезируется в WAV (AY → PCM 44100 Гц, 16 бит, моно).
6. WAV сжимается в OGG Vorbis (q5) для игры; WAV остаётся для анализа.

## 1. Исходники

| Трек | Файл | Адрес загрузки |
|---|---|---|
| crow_3, crow_4, crow_5, crow_a2, crow_b1, crow_b2, osen, x_txy | `br_port/src/release/nedogame/bobov/<имя>.mus` | `EC77` |
| crow_k, crow_h | там же | `6270` |
| forgivme | `br_port/src/release/nedogame/intro/forgivme.mus` | `EA60` |

Адрес важен: код плеера позиционно-зависимый, при другом адресе он уйдёт
в «выход за образ».

## 2. Снятие потока записей AY (эталонное ядро)

Поток снимает `port/tools/z80ref.mjs` — прогон на `@dcorp80/z80cpu`
(Node.js). Именно он использован для готовых файлов: своё ядро
(`z80play.cpp`) осталось как запасное и для отладки.

```bat
node port\tools\z80ref.mjs ^
  --mus br_port\src\release\nedogame\bobov\crow_3.mus ^
  --load EC77 --frames 9000 --out build\crow_3.raw.json
```

* `--frames 9000` — 3 минуты при 50 Гц, с запасом;
* `--out` — JSON: тройки `[кадр, регистр, значение]`.

## 3. Определение длины и обрезка

```bat
python port\tools\music_trim.py build\crow_3.raw.json build\crow_3.writes.json 9000
```

`music_trim.py` смотрит, где кончаются записи:

* записи прекратились → трек кончился сам, берётся последний кадр;
* записи идут до конца → ищется период повторения по хэшам кадров,
  поток обрезается по границе цикла.

Для `crow_3` вывод:

```
последняя запись на кадре 1272 (25.4 с), тишина после
-> длина 1273 кадров = 25.5 с (трек закончился сам)
```

## 4. Синтез WAV

```bat
port\tools\z80play.exe --writes build\crow_3.writes.json --wav build\crow_3.wav
```

`z80play` применяет записи по кадрам (50 кадров в секунду), считает AY
(три канала, огибающая, шум), убирает постоянную составляющую и
нормирует пик на 0.9. Выход: PCM 16 бит, 44100 Гц, моно.

## 5. Сжатие в OGG

```bat
ffmpeg -y -i build\crow_3.wav -c:a libvorbis -q:a 5 port\assets\music\crow_3.ogg
```

Игра грузит `*.ogg` (см. `render/audio.cpp`), WAV оставлен для проверок.

## 6. Зацикленные треки

Четыре трека (crow_5, crow_a2, crow_b1, forgivme) играют бесконечно — плеер
не завершается. Их цикл подбирается **по звуку**:

```bat
python port\tools\make_loop4.py build\crow_5.wav build\crow_5_loop.wav 1.5
ffmpeg -y -i build\crow_5_loop.wav -c:a libvorbis -q:a 5 port\assets\music\crow_5_loop.ogg
```

`make_loop4.py` перебирает длины цикла, максимизируя спектральную
непрерывность стыка, и сшивает начало с концом кроссфейдом 1.5 с.
Есть и вариант `make_loop.py` — по фразовой сетке с кроссфейдом
(`--phrases`, `--fade`).

## 7. Каталог

```bat
python port\tools\music_catalog.py
```

Пишет `port/assets/music/catalog.md` и `catalog.json`: длительность, размер
WAV/OGG, RMS, число различных высот, основные частоты.

## 8. Всё сразу

`port/tools/render_all_music.ps1` прогоняет шаги 2–5 для всех треков:

```powershell
.\port\tools\render_all_music.ps1            # 9000 кадров
.\port\tools\render_all_music.ps1 -KeepWav   # оставить WAV
```

Лог — `port/assets/music/render_log.txt`.

## 9. Проверка

`music_check.py` проверяет, что в WAV действительно музыка:

```bat
python port\tools\music_check.py port\assets\music\crow_3.wav
```

Смотрит центрированность сигнала и ход доминирующей частоты по окнам.

Сверка с готовым файлом: рендер `crow_3` даёт те же параметры —
1122786 сэмплов, 25.46 с, RMS 0.1615, пик 0.879 (в каталоге RMS 0.162).

## 10. Таблица треков

| Трек | Длина | Адрес | Цикл |
|---|---:|---|---:|
| crow_3 | 25.5 с | EC77 | — |
| crow_4 | 26.5 с | EC77 | — |
| crow_5 | 180 с | EC77 | 56.4 с |
| crow_a2 | 180 с | EC77 | 153.5 с |
| crow_b1 | 180 с | EC77 | 44.9 с |
| crow_b2 | 23.3 с | EC77 | — |
| crow_h | 2.5 с | 6270 | — |
| crow_k | 12.7 с | 6270 | — |
| forgivme | 180 с | EA60 | 38.4 с |
| osen | 46.5 с | EC77 | — |
| x_txy | 154.9 с | EC77 | — |
