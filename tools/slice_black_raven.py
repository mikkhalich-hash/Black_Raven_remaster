import json
import os
from PIL import Image

# Укажите точные имена ваших файлов
SOURCES = {
    "w4land": "W4LAND.bmp",          # Общий цветной лист (256x576)
    "land2": "W4LAND2.bmp",          # Монохромный «Ландшафт 2» (256x192)
    "city": "W4CITY.bmp",            # Монохромный «Объекты» (256x192)
    "build": "W4BUILD.TIF",          # Монохромный «Строительство» (256x192)
}

OUTPUT_DIR = "black_raven_sprites"
JSON_OUTPUT = "black_raven_atlas.json"

# База координат: (id, slug, описание, раздел, {источник: (tx, ty, tw, th)})
# tx, ty — координаты в тайлах 16x16; tw, th — размер в тайлах 16x16
SPRITES_DB = [
    # --- РАЗДЕЛ 1: ЛАНДШАФТ И ВОДА ---
    ("0a", "misc_textures_col0", "Мелкие текстуры: кирпичики, кольца, клетка", "landscape", {"land2": (0, 0, 1, 3)}),
    ("01", "bridge_horizontal", "Горизонтальный настил / мост", "landscape", {"w4land": (0, 0, 4, 3), "land2": (1, 0, 3, 3)}),
    ("02", "bridge_vertical", "Вертикальный настил / мост", "landscape", {"w4land": (4, 0, 3, 3), "land2": (4, 0, 3, 3)}),
    ("03", "pine_tree", "Хвойное дерево (кипарис / ель)", "landscape", {"w4land": (7, 0, 1, 3), "land2": (7, 0, 1, 3)}),
    ("04", "ground_details", "Мелкие элементы рельефа (камни, следы, трава)", "landscape", {"w4land": (8, 0, 2, 3), "land2": (8, 0, 2, 3)}),
    ("05", "shore_rocks", "Текстуры береговой линии / скал", "landscape", {"w4land": (10, 0, 3, 3), "land2": (10, 0, 3, 3)}),
    ("06", "whirlpool_crater", "Водоворот или круглое озеро / воронка", "landscape", {"w4land": (13, 0, 3, 3), "land2": (13, 0, 3, 3)}),
    ("07", "bush_treetop", "Кустарник или крона дерева (вид сверху)", "landscape", {"w4land": (0, 3, 3, 3), "land2": (0, 3, 3, 3)}),
    ("0b", "stump_stone_small", "Маленький пень / камень под кустом", "landscape", {"land2": (0, 6, 1, 1)}),
    ("08", "palisade_v1", "Деревянный частокол / забор (вариант 1)", "landscape", {"w4land": (3, 3, 4, 3), "land2": (3, 3, 4, 3)}),
    ("09", "palisade_v2", "Деревянный частокол / забор (вариант 2)", "landscape", {"w4land": (7, 3, 4, 2), "land2": (7, 3, 4, 2)}),
    ("10", "water_rapids", "Бурлящая вода / пороги", "landscape", {"w4land": (11, 3, 2, 2), "land2": (11, 3, 2, 2)}),
    ("11", "water_ripples", "Мелкая рябь на воде (полоса)", "landscape", {"w4land": (0, 10, 3, 1), "land2": (0, 11, 3, 1)}),
    ("12", "water_flow_f1", "Анимация течения воды (кадр 1)", "landscape", {"w4land": (3, 9, 2, 2), "land2": (3, 10, 2, 2)}),
    ("13", "water_flow_f2", "Анимация течения воды (кадр 2)", "landscape", {"w4land": (5, 9, 2, 2), "land2": (5, 10, 2, 2)}),
    ("14", "water_flow_f3", "Анимация течения воды (кадр 3)", "landscape", {"w4land": (7, 9, 2, 2), "land2": (7, 10, 2, 2)}),

    # --- РАЗДЕЛ 2: ГОТОВЫЕ ОБЪЕКТЫ (ЗДАНИЯ) ---
    ("15", "farm_house", "Дом с красной двускатной крышей (ферма)", "city", {"w4land": (0, 11, 3, 3), "city": (0, 0, 3, 3)}),
    ("16", "storehouse_barrels", "Высокое здание с жёлтой крышей и бочками", "city", {"w4land": (3, 11, 3, 3), "city": (3, 0, 3, 3)}),
    ("17", "barracks", "Длинное здание с зелёной крышей (казарма)", "city", {"w4land": (6, 11, 3, 3), "city": (6, 0, 3, 3)}),
    ("18", "castle", "Каменный замок с четырьмя угловыми башнями", "city", {"w4land": (9, 11, 3, 3), "city": (9, 0, 3, 3)}),
    ("19", "small_house", "Маленький домик с красной крышей", "city", {"w4land": (12, 11, 2, 2), "city": (12, 0, 2, 2)}),
    ("20", "round_hut", "Круглая куполообразная землянка", "city", {"w4land": (14, 11, 2, 2), "city": (13.5, 0, 2, 2)}),
    ("21", "watchtower", "Круглая каменная сторожевая башня", "city", {"w4land": (0, 14, 3, 3), "city": (0, 3, 3, 3)}),
    ("22", "blacksmith", "Здание с красной крышей и трубой (кузница)", "city", {"w4land": (3, 14, 3, 3), "city": (3, 3, 3, 3)}),
    ("23", "church", "Белый храм / церковь с золотым куполом", "city", {"w4land": (6, 14, 3, 3), "city": (6, 3, 3, 3)}),
    ("24", "magic_tree_dome", "Огромное жёлтое дерево / магический купол", "city", {"w4land": (9, 14, 3, 3), "city": (9, 3, 3, 3)}),
    ("25", "raven_shrine", "Статуя / святилище в виде ворона в короне", "city", {"w4land": (12, 14, 3, 3), "city": (12, 3, 3, 3)}),
    ("26", "skull_lair", "Здание в виде серого рогатого черепа (логово)", "city", {"w4land": (0, 17, 3, 3), "city": (0, 6, 3, 3)}),
    ("27", "red_tower", "Красная укреплённая башня со звездой", "city", {"w4land": (3, 17, 3, 3), "city": (3, 6, 3, 3)}),
    ("28", "citadel", "Каменная цитадель с красной площадкой", "city", {"w4land": (6, 17, 3, 3), "city": (6, 6, 3, 3)}),
    ("29", "brown_dome", "Большой коричневый купол / полусфера", "city", {"w4land": (9, 17, 3, 3), "city": (9, 6, 3, 3)}),
    ("30", "cone_towers", "Комплекс из конусообразных башен", "city", {"w4land": (12, 17, 3, 3), "city": (12, 6, 3, 3)}),
    ("31", "granaries", "Группа из небольших округлых амбаров", "city", {"w4land": (0, 20, 3, 3), "city": (0, 9, 3, 3)}),
    ("32", "smelters", "Серые каменные печи / плавильни с трубами", "city", {"w4land": (3, 20, 3, 3), "city": (3, 9, 3, 3)}),
    ("33", "sun_temple", "Храм или ратуша с изображением солнца", "city", {"w4land": (6, 20, 3, 3), "city": (6, 9, 3, 3)}),

    # --- РАЗДЕЛ 3: СТРОИТЕЛЬСТВО ---
    ("34", "build_farm_house", "Каркас дома с красной крышей", "build", {"w4land": (0, 23, 3, 3), "build": (0, 0, 3, 3)}),
    ("35", "build_storehouse", "Каркас здания с жёлтой крышей", "build", {"w4land": (3, 23, 3, 3), "build": (3, 0, 3, 3)}),
    ("36", "build_barracks", "Фундамент и часть крыши казармы", "build", {"w4land": (6, 23, 3, 3), "build": (6, 0, 3, 3)}),
    ("37", "build_castle", "Четыре отдельные угловые башни замка", "build", {"w4land": (9, 23, 3, 3), "build": (9, 0, 3, 3)}),
    ("38", "build_small_house", "Недостроенный маленький домик", "build", {"w4land": (12, 23, 2, 2), "build": (12, 0, 2, 2)}),
    ("39", "build_round_hut", "Фундамент круглой постройки", "build", {"w4land": (14, 23, 2, 2), "build": (13.5, 0, 2, 2)}),
    ("40", "build_watchtower", "Недостроенные стены круглой башни", "build", {"w4land": (0, 26, 3, 3), "build": (0, 3, 3, 3)}),
    ("41", "build_blacksmith", "Кирпичный остов кузницы", "build", {"w4land": (3, 26, 3, 3), "build": (3, 3, 3, 3)}),
    ("42", "build_church", "Стены белого храма без купола", "build", {"w4land": (6, 26, 3, 3), "build": (6, 3, 3, 3)}),
    ("43", "build_magic_tree", "Контур жёлтого дерева / купола", "build", {"w4land": (9, 26, 3, 3), "build": (9, 3, 3, 3)}),
    ("44", "build_raven_shrine", "Недостроенная статуя ворона", "build", {"w4land": (12, 26, 3, 3), "build": (12, 3, 3, 3)}),
    ("45", "build_skull_lair", "Серый каркас логова в виде черепа", "build", {"w4land": (0, 29, 3, 3), "build": (0, 6, 3, 3)}),
    ("46", "build_red_tower", "Основание красной башни", "build", {"w4land": (3, 29, 3, 3), "build": (3, 6, 3, 3)}),
    ("47", "build_citadel", "Внешние стены цитадели без центра", "build", {"w4land": (6, 29, 3, 3), "build": (6, 6, 3, 3)}),
    ("48", "build_brown_dome", "Каркас большого коричневого купола", "build", {"w4land": (9, 29, 3, 3), "build": (9, 6, 3, 3)}),
    ("49", "build_cone_towers", "Основания конусообразных башен", "build", {"w4land": (12, 29, 3, 3), "build": (12, 6, 3, 3)}),
    ("50", "build_granaries", "Недостроенные амбары / мелкие постройки", "build", {"w4land": (0, 32, 3, 3), "build": (0, 9, 3, 3)}),
    ("51", "build_smelters", "Каркас каменных печей / плавилен", "build", {"w4land": (3, 32, 3, 3), "build": (3, 9, 3, 3)}),
    ("52", "build_sun_temple", "Строящийся храм солнца", "build", {"w4land": (6, 32, 3, 3), "build": (6, 9, 3, 3)}),
    ("53", "build_materials_v1", "Мелкие стройматериалы и брёвна (вар. 1)", "build", {"w4land": (9, 32, 2, 2), "build": (9, 9, 2, 2)}),
    ("54", "build_materials_v2", "Мелкие стройматериалы и колышки (вар. 2)", "build", {"w4land": (11, 32, 2, 2), "build": (11, 9, 2, 2)}),
]


def main():
    loaded_images = {}
    for key, filename in SOURCES.items():
        if os.path.exists(filename):
            loaded_images[key] = Image.open(filename).convert("RGBA")
            print(f"[OK] Загружен файл: {filename} ({loaded_images[key].width}x{loaded_images[key].height})")
        else:
            print(f"[SKIP] Файл не найден: {filename}")

    if not loaded_images:
        print("Не найдено ни одного исходного изображения. Проверьте имена файлов в SOURCES.")
        return

    os.makedirs(OUTPUT_DIR, exist_ok=True)
    atlas_data = {"tile_base_size": 16, "sprites": []}

    for item_id, slug, desc, category, coords_map in SPRITES_DB:
        sprite_entry = {
            "id": item_id,
            "name": slug,
            "description": desc,
            "category": category,
            "variants": {}
        }

        for src_key, (tx, ty, tw, th) in coords_map.items():
            if src_key not in loaded_images:
                continue

            img = loaded_images[src_key]
            scale = img.width / 256.0
            tile_px = 16 * scale

            x1 = int(round(tx * tile_px))
            y1 = int(round(ty * tile_px))
            x2 = int(round((tx + tw) * tile_px))
            y2 = int(round((ty + th) * tile_px))

            crop = img.crop((x1, y1, x2, y2))

            sub_dir = os.path.join(OUTPUT_DIR, src_key, category)
            os.makedirs(sub_dir, exist_ok=True)
            out_filename = f"{item_id}_{slug}.png"
            out_path = os.path.join(sub_dir, out_filename)
            crop.save(out_path)

            sprite_entry["variants"][src_key] = {
                "file": out_path.replace("\\", "/"),
                "tile_rect": [tx, ty, tw, th],
                "pixel_rect": [x1, y1, x2, y2],
                "size_px": [x2 - x1, y2 - y1]
            }

        atlas_data["sprites"].append(sprite_entry)

    with open(JSON_OUTPUT, "w", encoding="utf-8") as f:
        json.dump(atlas_data, f, ensure_ascii=False, indent=2)

    print(f"\nГотово! Нарезанные спрайты сохранены в папку '{OUTPUT_DIR}/', метаданные — в '{JSON_OUTPUT}'.")


if __name__ == "__main__":
    main()
