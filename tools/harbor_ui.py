"""Рисунки экранов и надписи Harbor. Все координаты плаката даны для окна 800×600."""
from functools import lru_cache
import random
import re
from pathlib import Path

from PIL import Image, ImageDraw, ImageFont

NAVY, SEA, CREAM, GOLD, RED = "#102838", "#14737c", "#fff1ce", "#ffba43", "#de462a"
FONT = Path(__file__).parent / "fonts/NotoSans-Regular.ttf"
if not FONT.is_file():
    FONT = Path(__file__).resolve().parents[1] / "engine/src/third_party/fonts/NotoSans-Regular.ttf"


@lru_cache(maxsize=64)
def font(size):
    return ImageFont.truetype(str(FONT), size)


def label(d, xy, text, size, width, ink=CREAM, stroke=0):
    size = max(4, int(size))
    face = font(size)
    if face.getlength(text) > width:
        face = font(max(4, int(size*width/face.getlength(text))))
    d.text(xy, text, ink, font=face, anchor="mm", stroke_width=stroke)


def truck(d, x, y):
    """Тягач и контейнер, вид со стороны причала."""
    def box(a, b, c, e, ink):
        d.rectangle((x+a, y+b, x+c, y+e), ink)

    def shape(points, ink):
        d.polygon([(x+a, y+b) for a, b in points], ink)

    d.ellipse((x-17, y-6, x+346, y+10), "#0e2531")
    box(0, -117, 204, -35, "#135c68")
    box(0, -117, 204, -114, "#7bada1")
    for a in range(6, 202, 9):
        box(a, -110, a+3, -40, "#0b4958")
        box(a+4, -110, a+4, -40, "#378188")
    box(1, -35, 205, -30, GOLD)
    box(0, -30, 329, -15, NAVY)
    for a in range(4, 201, 26):
        box(a, -33, a+11, -32, CREAM)
    for a in (64, 83, 102):
        shape([(a, -60), (a+15, -90), (a+32, -90), (a+17, -60)], CREAM if a != 102 else GOLD)
    box(213, -106, 217, -32, NAVY)
    box(215, -106, 217, -32, "#769597")
    shape([(222, -40), (222, -96), (232, -116), (258, -109), (281, -93),
           (297, -62), (329, -55), (334, -25), (222, -25)], RED)
    shape([(222, -95), (232, -116), (258, -109), (281, -93)], "#ff9148")
    shape([(289, -88), (289, -100), (303, -94), (319, -63), (307, -62)], NAVY)
    shape([(266, -97), (289, -97), (313, -61), (280, -61)], "#173944")
    shape([(270, -95), (288, -95), (301, -75), (281, -75)], "#96b0a7")
    shape([(242, -89), (263, -89), (275, -64), (242, -64)], NAVY)
    shape([(244, -86), (262, -86), (266, -76), (244, -69)], "#80aaa8")
    box(222, -58, 321, -53, GOLD)
    box(222, -51, 321, -49, CREAM)
    box(284, -87, 289, -69, NAVY)
    box(245, -46, 253, -44, NAVY)
    box(312, -55, 332, -30, "#203d45")
    for b in range(-51, -29, 4):
        box(314, b, 331, b, "#82918d")
    box(302, -33, 311, -28, CREAM)
    box(307, -24, 338, -16, "#c8c3a6")
    box(215, -29, 258, -15, "#789595")
    box(215, -27, 258, -24, "#e1c897")
    for a in (23, 58, 157, 192, 283):
        for r, ink in ((19, NAVY), (11, "#8ca2a0"), (8, "#3d5861"), (4, CREAM)):
            d.ellipse((x+a-r, y-15-r, x+a+r, y-15+r), ink)


@lru_cache(maxsize=3)
def poster(title):
    rng = random.Random(9181)
    pic = Image.new("RGB", (800, 600), NAVY)
    d = ImageDraw.Draw(pic)
    for y in range(329):
        t = (y/329)**1.5
        d.line((0, y, 800, y), tuple(round(a+(b-a)*t) for a, b in zip((22, 61, 85), (255, 171, 87))))
    d.ellipse((485, 159, 627, 301), "#ffde8a")
    for y in (190, 219, 251, 257, 266):
        x = rng.randrange(360, 530)
        d.polygon([(x, y), (x+114, y-5), (x+175, y), (x+100, y+1)], "#f7b578")
    for x, y in ((449, 187), (383, 202), (423, 209), (388, 181)):
        d.line((x-8, y-3, x, y, x+6, y-5), NAVY, 2)
    for level, ink in enumerate(("#a07166", "#545f69", "#345465")):
        ridge = [(x, 229+level*30+rng.randrange(-35, 21)) for x in range(-30, 850, 48)]
        d.polygon(ridge+[(850, 330), (-30, 330)], ink)
    d.rectangle((0, 318, 800, 600), "#257081")
    for _ in range(780):
        x, y = rng.randrange(800), rng.randrange(318, 500)
        sun = abs(x-555) < rng.randrange(4, 125)
        d.line((x, y, x+rng.randrange(4, 75), y), rng.choice(("#fbc57c", "#e69257") if sun else
               ("#78aaa8", "#184c65", "#388397")), rng.randint(1, 2))
    for x in range(0, 531, 21):
        d.rectangle((x, rng.randrange(295, 319), x+21, 322), NAVY)
    for x, y in ((174, 218), (265, 190), (333, 237)):
        d.line((x, 316, x, y, x-38, y+62, x+100, y+6, x, y+30), NAVY, 5)
        d.line((x, y, x+100, y+6, x+100, y+45), NAVY, 2)
        d.line((x, y+47, x+22, 312), NAVY, 4)
        d.rectangle((x-12, y+29, x+14, y+47), NAVY)
    d.polygon([(385, 311), (558, 311), (535, 330), (399, 330)], NAVY)
    d.rectangle((408, 282, 437, 311), CREAM)
    d.rectangle((415, 271, 424, 282), RED)
    for x in range(443, 533, 30):
        d.rectangle((x, 295, x+28, 310), RED if x == 473 else "#107079")
    d.polygon([(0, 444), (800, 466), (800, 600), (0, 600)], "#1b3946")
    for x in range(0, 800, 45):
        d.rectangle((x, 462, x+19, 468), GOLD)
        d.line((400, 465, (x-400)*4+400, 600), "#132f3f", 2)
    if title:
        truck(d, 230, 470)
        label(d, (400, 97), "HARBOR", 80, 352, CREAM, 3)
        label(d, (400, 157), "С Е В Е Р Н Ы Й    П О Р Т", 15, 245, CREAM, 0)
        for x in (241, 507):
            d.line((x, 158, x+50, 158), GOLD, 3)
    return pic


BUTTON = {
    "new": "Новая игра", "load": "Загрузить", "loadg": "Загрузить", "save": "Сохранить",
    "canc": "Назад", "cancel": "Назад", "ok": "ОК", "arcad": "Аркада", "simul": "Симулятор",
    "mecar": "Легковая", "metruck": "Грузовик", "next": "Далее", "def": "Сброс", "color": "Цвет",
    "deldriv": "Удалить", "delrec": "Удалить", "delgame": "Удалить", "rec": "Запись", "repl": "Повтор",
    "detect": "Автовыбор", "small": "Низкое", "med": "Среднее", "large": "Высокое", "huge": "Максимум",
    "host": "Создать", "join": "Войти", "wait": "Ожидать", "circ": "Кольцо", "tball": "Футбол",
    "trial": "Триал", "yes": "Да", "no": "Нет", "gascanc": "Назад", "gasfull": "Полный бак",
    "gaspay": "Заправить", "servcanc": "Назад", "servpay": "Оплатить", "servcar": "Машина",
    "servtruck": "Тягач", "start": "Начать", "control": "Управление", "sound": "Звук",
    "exsave": "Сохранить", "exnsave": "Выйти", "exitsys": "Выход", "excanc": "Отмена",
    "main": "В меню", "mmenu": "Главное меню", "ow_main": "В меню", "ow_cont": "Продолжить",
    "o_main": "В меню", "o_rest": "Заново", "ow_rest": "Заново", "restart": "Заново",
    "savg": "Сохранить", "nsave": "Продолжить", "ftalk": "Связь", "fire": "Уволить",
    "fsearch": "Поиск", "agear": "АКПП", "mup": "+", "mdown": "−", "mrun": "▶",
    "check": "✓", "vtrbck": "◀", "vtrffr": "▶", "vtrfrw": "▶", "vtrstp": "■", "vtrres": "↻",
    "vtrjsl": "−", "vtrjsr": "+", "vtrfbc": "◀", "vtroff": "×", "ftr_l": "‹", "ftr_r": "›",
    "ask": "Запрос", "ans": "Ответ", "ftr_col": "Цвет", "messtop": "Стоп", "chan": "Канал",
    "upgradec": "Оснастка", "upgradet": "Оснастка", "check_n": "−", "check_ok": "+",
}
SCREENS = {"backsing": "В рейс", "backdriv": "Водитель", "backctrl": "Управление", "backgraf": "Графика",
           "backexit": "Выход", "backhost": "Создать игру", "backmult": "Сетевая игра", "backrcrd": "Записи"}


def portrait(d, w, h, name, seed):
    tone = ("#b87752", "#efb07c", "#e69c68", "#875542")[seed % 4]
    coat = NAVY if "police" in name else (SEA, RED, "#455668", "#985443")[seed//4 % 4]
    d.ellipse((0, h*.68, w, h*1.6), coat)
    d.rectangle((w*.39, h*.5, w*.61, h*.79), tone)
    d.ellipse((w*.21, h*.11, w*.79, h*.71), tone)
    d.pieslice((w*.19, h*.06, w*.81, h*.52), 176, 360, coat)
    d.rectangle((w*.29, h*.27, w*.89, h*.32), coat)
    for x in (.39, .61):
        d.ellipse((w*(x-.025), h*.4, w*(x+.025), h*.44), NAVY)
    d.line((w*.43, h*.58, w*.56, h*.58), NAVY, max(1, h//55))
    d.polygon([(w*.37, h*.76), (w*.63, h*.76), (w*.5, h*.97)], CREAM)


def screen(name, w, h, seed):
    if name in ("back_main", "loadpix") or name.startswith(("backwin", "backloose")):
        return poster(True).resize((w, h), Image.Resampling.LANCZOS)
    if name in SCREENS:
        canvas = poster(False).copy()
        d = ImageDraw.Draw(canvas, "RGBA")
        d.rectangle((0, 0, 800, 600), (7, 27, 43, 134))
        d.rounded_rectangle((207, 76, 593, 549), 12, (16, 40, 56, 255))
        if name == "backsing":
            for y, title in zip((224, 254, 284), ("Трафик", "Длина дня", "Погода")):
                label(d, (272, y), title, 15, 105, CREAM)
        label(d, (400, 46), SCREENS[name], 28, 380, CREAM, 1)
        return canvas.resize((w, h))
    pic = Image.new("RGB", (w, h), NAVY)
    d = ImageDraw.Draw(pic)
    if name.startswith(("escphoto", "escpolice", "escmafia")):
        d.rectangle((0, 0, w, h), "#69949b")
        portrait(d, w, h, name, seed)
    elif name == "tablo":
        d.rectangle((0, 0, w-1, h-1), "#e5dbb9")
        d.line((0, h-2, w, h-2), GOLD, 3)
    elif name.startswith("back") or name == "loadrunner":
        if not name.startswith("backsing"):
            d.rectangle((0, 0, w-1, h-1), "#163947", outline="#35606a")
            d.line((0, 0, w, 0), GOLD, 3)
        if name == "backsingnew":
            for y in (133, 163, 193):
                d.line((85, y, 202, y), "#769ea1", 2)
        if name == "loadrunner":
            for x in range(-h, w, h):
                d.polygon([(x, h), (x+h, 0), (x+h*1.5, 0), (x+h*.5, h)], GOLD)
    else:
        stem = re.sub(r"^\d+|_\d*[apfh]+$", "", name)
        text = BUTTON.get(stem) or BUTTON.get(stem.split("_")[-1])
        if not text:
            text = next((v for k, v in BUTTON.items() if "_"+k in stem), "•")
        hot = name.endswith(("_a", "_ap", "_ph", "_pp"))
        d.rounded_rectangle((0, 0, w-1, h-1), h//3, GOLD if hot else SEA, outline=CREAM)
        label(d, (w/2, h*.47), text, min(22, h*.46), w*.84, NAVY if hot else CREAM)
    return pic

# Спрайты v3 хранят цвет вместе с непрозрачными участками строк.
MAIN = {"singl": "В рейс", "multi": "По сети", "chang": "Водитель", "exit": "Выход",
        "graph": "Графика", "contr": "Управление", "demo": "Демо", "recor": "Записи"}


def menu_button(d, name, hot):
    ink, bg = (NAVY, GOLD) if hot else (CREAM, NAVY)
    d.ellipse((1, 1, 123, 123), bg, outline=GOLD if hot else "#75a0a4", width=3)
    d.arc((8, 8, 116, 116), 229, 311, ink if hot else GOLD, 2)
    if name == "singl":
        d.polygon([(52, 33), (52, 64), (79, 48)], ink)
    elif name == "graph":
        d.rectangle((42, 33, 82, 57), outline=ink, width=3)
        d.line((62, 57, 62, 63), ink, 3)
        d.line((52, 63, 72, 63), ink, 3)
    elif name == "contr":
        d.ellipse((45, 31, 79, 65), outline=ink, width=3)
        d.line((46, 45, 62, 50, 78, 45), ink, 4)
        d.line((62, 50, 62, 64), ink, 4)
    elif name == "chang":
        d.ellipse((53, 31, 71, 49), ink)
        d.pieslice((44, 52, 80, 77), 180, 360, ink)
    elif name == "multi":
        pts = [(47, 57), (62, 36), (77, 57)]
        d.line(pts+[pts[0]], ink, 2)
        for x, y in pts:
            d.ellipse((x-5, y-5, x+5, y+5), ink)
    elif name == "exit":
        d.arc((46, 33, 78, 65), 300, 240, ink, 4)
        d.line((62, 29, 62, 48), ink, 4)
    elif name == "recor":
        d.rectangle((46, 33, 78, 64), outline=ink, width=3)
        for y in range(41, 58, 8):
            d.line((52, y, 72, y), ink, 2)
    else:
        d.polygon([(47, 35), (47, 62), (64, 49)], ink)
        d.polygon([(64, 35), (64, 62), (81, 49)], ink)
    label(d, (62, 82), MAIN[name], 17, 103, ink)


def sprite(name, w, h, seed):
    pic = Image.new("RGBA", (w, h))
    d = ImageDraw.Draw(pic)
    stem = re.sub(r"_[apfh]+$", "", name)
    hot = name.endswith(("_a", "_ap"))
    ink = GOLD if hot else CREAM
    if name == "common":
        for x in (0, 796):
            d.rectangle((x, 0, x+3, 599), NAVY)
        for y in (0, 597):
            d.rectangle((0, y, 799, y+2), GOLD)
    elif stem in MAIN:
        menu_button(d, stem, hot)
    elif stem in ("aleft", "aright", "atop", "abot") or stem.startswith("scr"):
        d.ellipse((0, 0, w-1, h-1), SEA, outline=ink)
        d.polygon([(w*.30, h*.5), (w*.64, h*.24), (w*.64, h*.76)], ink)
        angle = {"aright": 180, "atop": -90, "abot": 90}.get(stem, 0)
        return pic.rotate(angle)
    elif stem.startswith("cursor"):
        d.polygon([(0, 0), (0, h-1), (w//3, h*2//3), (w-1, h*2//3)], CREAM, outline=NAVY)
    elif stem.startswith("mirr"):
        d.rounded_rectangle((0, 0, w-1, h-1), min(w, h)//6, outline=NAVY, width=3)
    elif stem.startswith("photo"):
        d.rectangle((0, 0, w-1, h-1), "#84aba7")
        portrait(d, w, h, name, seed)
    elif name.startswith("big") and name[-1].isdigit():
        label(d, (w/2, h*.45), name[-1], h, w, NAVY)
    elif (w, h) == (160, 160):
        # Иконка в меню транспорта. Модель и её характеристики задаются набором отдельно.
        color = (RED, GOLD, SEA, "#608ba5")[seed % 4]
        d.rounded_rectangle((5, 6, 154, 153), 14, NAVY, outline="#578792", width=2)
        d.rectangle((20, 84, 139, 103), color)
        d.polygon([(78, 45), (111, 45), (133, 87), (78, 87)], color)
        d.polygon([(86, 51), (106, 51), (122, 76), (86, 76)], "#88babc")
        d.rectangle((18, 53, 73, 83), CREAM)
        for x in (39, 67, 115):
            d.ellipse((x-13, 91, x+13, 117), NAVY, outline=CREAM, width=3)
        label(d, (80, 132), re.sub(r"\d$", "", name).upper(), 12, 115)
    elif name.startswith("pause"):
        d.rectangle((0, 0, w-1, h-1), CREAM, outline=GOLD)
        label(d, (w/2, h*.45), "ПАУЗА", 20, w, NAVY)
    elif name.startswith("glass"):
        d.ellipse((0, 0, w-1, h-1), "#90c4cb", outline="#e2ece4")
    elif name.startswith(("tip", "mess", "menupopup", "backdriv", "pager")):
        d.rectangle((0, 0, w-1, h-1), "#e8dcb9")
        d.line((0, 0, w-1, 0), GOLD, 2)
    elif name.startswith("i_tr_my"):
        direction = re.search(r"my(\d+)_(\d+)", name)
        color = (RED, GOLD, CREAM, "#59daad", "#6db3f3", "#de7ab7")[int(direction[2])] if direction else RED
        d.polygon([(w*.5, 0), (w-1, h-1), (w*.5, h*.72), (0, h-1)], color, outline=NAVY)
        if direction:
            return pic.rotate(-15*int(direction[1]))
    elif name.startswith("runner"):
        d.rounded_rectangle((0, 0, w-1, h-1), 3, GOLD, outline=CREAM)
    else:
        d.rounded_rectangle((0, 0, w-1, h-1), min(w, h)//4, SEA, outline=ink)
        if min(w, h) >= 9:
            kind = next((v for k, v in (("engine", "М"), ("tire", "Ш"), ("brake", "Т"), ("fuel", "А"),
                                        ("city", "Г"), ("light", "Ф"), ("shassis", "Х")) if k in name), "•")
            label(d, (w/2, h*.44), kind, min(w, h)*.78, w*.88, ink)
    return pic
