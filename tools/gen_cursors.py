import os
import struct
import zlib

# Аутентичная палитра «Чёрного Ворона» (ZX Spectrum + тёплые блики кнопок)
PALETTE = {
    '.': (0, 0, 0, 0),          # прозрачный фон
    'K': (0, 0, 0, 255),        # жирная чёрная обводка
    'W': (255, 255, 255, 255),  # ярко-белый блик
    'C': (255, 255, 170, 255),  # тёплый кремовый
    'S': (184, 184, 184, 255),  # серый металл / тень
    'Y': (248, 232, 32, 255),   # спектрумовский жёлтый (золото)
    'R': (232, 32, 32, 255),    # спектрумовский красный (атака / запрет)
    'G': (32, 216, 32, 255),    # спектрумовский зелёный (движение)
    'B': (32, 216, 232, 255),   # спектрумовский голубой
    'O': (184, 96, 24, 255),    # дерево / рукоять
}

DEFAULT_GRID = [
    "KK..............",
    "KWK.............",
    "KWWK............",
    "KWWCK...........",
    "KWWCCK..........",
    "KWWCCCK.........",
    "KWWCCCCK........",
    "KWWCCCCCK.......",
    "KWWCCCCCSK......",
    "KWWCCCCSSYK.....",
    "KWWCCCSYYK......",
    "KWCCSYYKK.......",
    "KCSYYKK.........",
    "KYYKK...........",
    "KK..............",
    "................",
]

CURSORS = {
    # 1. Основной курсор без хвостика
    "default": DEFAULT_GRID,

    # 2. Выбор: такой же, как курсор по умолчанию
    "select": DEFAULT_GRID,

    # 3. Атака: ровный прямой диагональный меч под 45°, серая кромка клинка
    "attack": [
        "KKK.............",
        "KWWK............",
        "KWRSK...........",
        ".KWRSK..........",
        "..KWRSK.........",
        "...KWRSK........",
        "....KWRSK.......",
        ".....KWRSK.KK...",
        "......KWRKKYYK..",
        ".....KKYYKYYK...",
        "....KYYKKKOK....",
        ".....KK..KOK....",
        "..........KOK...",
        "...........KK...",
        "................",
        "................",
    ],

    # 4. Движение / Идти: такой же, как курсор по умолчанию
    "move": DEFAULT_GRID,

    # 5. Добыча (лес / рудник): кирка
    "harvest": [
        ".....KKKKKK.....",
        "...KKWWWWWWKK...",
        "..KWWYYYYYYWWK..",
        ".KWWK.KKKK.KWWK.",
        "KWWK..KOK...KWWK",
        "KKK...KOK....KKK",
        "......KOK.......",
        "......KOK.......",
        "......KOK.......",
        "......KOK.......",
        "......KOK.......",
        "......KOK.......",
        "......KOK.......",
        "......KOK.......",
        ".......K........",
        "................",
    ],

    # 6. Починка: прямоугольная кувалда с прямыми углами (без закругления)
    "repair": [
        "..KKKKKKKKKKKK..",
        "..KWWWWWWSSSSK..",
        "..KWWWWWWSSSSK..",
        "..KWWWWWWSSSSK..",
        "..KKKKKKOKKKKK..",
        ".......KOK......",
        ".......KOK......",
        ".......KOK......",
        ".......KOK......",
        ".......KOK......",
        ".......KOK......",
        ".......KOK......",
        ".......KOK......",
        ".......KOK......",
        ".......KKK......",
        "................",
    ],

    # 7. Магия: такой же, как курсор по умолчанию
    "spell": DEFAULT_GRID,

    # 8. Нельзя / Отмена: красный знак запрета
    "invalid": [
        "....KKKKKKKK....",
        "..KKRRRRRRRRKK..",
        ".KRRRRRRRRRRRRK.",
        ".KRRKKKKKKKKRRK.",
        "KRRRK......KRRRK",
        "KRRKRRK.....KRRK",
        "KRRK.KRRK...KRRK",
        "KRRK..KRRK..KRRK",
        "KRRK...KRRK.KRRK",
        "KRRK....KRRKKRRK",
        "KRRRK....KRRRRRK",
        ".KRRKKKKKKRRRRK.",
        ".KRRRRRRRRRRRRK.",
        "..KKRRRRRRRRKK..",
        "....KKKKKKKK....",
        "................",
    ],
}


def write_png_2x(path: str, grid: list[str]) -> None:
    w, h = 32, 32
    raw = bytearray()
    for y in range(h):
        raw.append(0)
        row = grid[y // 2]
        for x in range(w):
            r, g, b, a = PALETTE[row[x // 2]]
            raw.extend((r, g, b, a))

    def chunk(tag: bytes, data: bytes) -> bytes:
        crc = zlib.crc32(tag + data) & 0xFFFFFFFF
        return struct.pack(">I", len(data)) + tag + data + struct.pack(">I", crc)

    ihdr = struct.pack(">IIBBBBB", w, h, 8, 6, 0, 0, 0)
    png = (
        b"\x89PNG\r\n\x1a\n"
        + chunk(b"IHDR", ihdr)
        + chunk(b"IDAT", zlib.compress(bytes(raw), 9))
        + chunk(b"IEND", b"")
    )
    with open(path, "wb") as f:
        f.write(png)


def main() -> None:
    out_dir = os.path.join("assets", "sprites", "cursors")
    os.makedirs(out_dir, exist_ok=True)
    for name, grid in CURSORS.items():
        write_png_2x(os.path.join(out_dir, f"{name}.png"), grid)
    print(f"Перегенерировано {len(CURSORS)} курсоров в {out_dir}")


if __name__ == "__main__":
    main()
