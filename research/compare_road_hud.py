"""Сравнить RGB приборов в двух локальных кадрах при 800 × 600."""
import argparse
import json
from pathlib import Path


# Half-open rectangles, measured in the original game window. In the order
# slip only the frame and fixed labels are common to different cargoes.
REGIONS = {"strip": (0, 0, 800, 50), "order_header": (576, 50, 800, 252),
           "order_labels": (576, 255, 695, 390), "ranking": (124, 170, 355, 500)}


def compare(first, second, areas):
    if first.size != (800, 600) or second.size != first.size:
        raise ValueError("Для сравнения без масштабирования нужны два кадра 800 × 600")
    left, right = first.convert("RGB"), second.convert("RGB")
    report = {}
    for area in areas:
        rect = REGIONS[area]
        a, b = left.crop(rect), right.crop(rect)
        different = sum(a.getpixel((x, y)) != b.getpixel((x, y))
                        for y in range(a.height) for x in range(a.width))
        report[area] = {"pixels": a.width * a.height, "different": different}
    return report


def main():
    from PIL import Image
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("original", type=Path)
    parser.add_argument("actual", type=Path)
    mode = parser.add_mutually_exclusive_group()
    mode.add_argument("--offer", action="store_true", help="Сверить и неподвижные части карточки заказа")
    mode.add_argument("--rank", action="store_true", help="Сверить числовую часть рейтинга F2")
    args = parser.parse_args()
    with Image.open(args.original) as first, Image.open(args.actual) as second:
        regions = ["strip", "order_header", "order_labels"] if args.offer else ["strip"]
        result = compare(first, second, ["ranking"] if args.rank else regions)
    print(json.dumps(result, sort_keys=True))
    return 2 if any(r["different"] for r in result.values()) else 0


if __name__ == "__main__":
    raise SystemExit(main())
