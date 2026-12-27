# <img src="site/badge.svg" alt="reHT2" width="216">

**reHT2** — переносимый движок на C++17 для собственных наборов ресурсов и пользовательских данных «Дальнобойщиков 2» (Hard Truck 2 / King of the Road). Цель проекта — воспроизвести на разных платформах управление грузовиком, поведение соперников и экономику оригинала.

[Матрица совместимости](https://smbdsbrain.github.io/reHT2/) · [Как помочь](CONTRIBUTING.md) · [План разработки](ROADMAP.md) · [WTFPL v2](LICENSE)

## Быстрый старт

Для игры нужна одна цель CMake, `reht2`. Код Enhanced, SDL3, FreeType, ENet, шейдеры и JSON уже находятся в этом дереве. Игра и тесты не требуют установленного king_enhanced. Для полных наборов v3 выберите готовый пакет или один раз импортируйте свои данные.

Установите CMake 3.21 или новее, компиляторы C и C++17 и Python 3.9+ для импорта и тестов. Выполняйте команды в корне репозитория.

### Windows x64

Нужны Visual Studio 2022 с компонентами C++ и Windows SDK. Для 32-разрядной сборки замените `enhanced-x64` на `enhanced-x86`.

```powershell
cmake --preset enhanced-x64
cmake --build --preset enhanced-x64 --parallel 8
ctest --preset enhanced-x64 --output-on-failure
$game = ".\build\Windows\enhanced-x64\Release\reht2.exe"
& $game --help
```

### Linux

Для окна установите заголовки оконной системы и графические драйверы для SDL3. На машине без оконной системы добавьте к первой команде `-DSDL_UNIX_CONSOLE_BUILD=ON -DSDL_X11=OFF -DSDL_WAYLAND=OFF -DSDL_OFFSCREEN=ON`. В этом случае достаточно проверки без окна.

```sh
cmake --preset enhanced
cmake --build --preset enhanced --parallel 8
ctest --preset enhanced --output-on-failure
game=./build/Linux/enhanced/reht2
"$game" --help
```

## Полная игра

Импортируйте свою копию в **новый** каталог. Для GOG замените `steam` на `gog`. Для русского CD 8.0 укажите `cd` и каталог или образ ISO с Joliet. Сначала соберите `reht2`. Импортёр один раз вызывает его для чтения таблиц и дорожной сети. Саму игру при импорте запускать не нужно.

```sh
python tools/import_game.py steam "путь к игре" --out .local/sets/steam
python tools/import_game.py steam --out .local/sets/steam --verify
python tools/play.py steam --data .local/sets/steam --check
python tools/play.py steam --data .local/sets/steam --headless
python tools/play.py steam --data .local/sets/steam
```

В результате получится переносимый каталог с `set.json` и `objects/`. Его можно скопировать на другую машину и играть без установки оригинала и без Python. В [формате v3](docs/COMPILED_SETS.md) таблицы и настройки хранятся в JSON, графика, сцены, шрифты и ландшафт в RPK. Обычные аудио и видео сохраняют стандартные форматы. Пользовательские данные остаются локальными. Сохранения и правки настроек идут в отдельный профиль.

Импортёр находит программу из стандартных каталогов сборки. Другой путь можно указать через `--engine ПУТЬ`. Для старых измерений доступны `--v2` и `--legacy`. Перенос в v3 выполняйте в новый каталог из полной установки или полного импорта v1. Для самостоятельного набора полной игры используйте `provider` со значением `compiled` и [описание привязок](docs/COMPILED_SETS.md#свой-набор).

В следующих командах `reht2` означает путь к собранной программе. Первая команда показывает наборы, вторая открывает выбор и сохраняет его, третья восстанавливает выбор. При следующем запуске можно снова вызвать `--choose-set` или явно задать `--set`.

```sh
reht2 --sets sets --sets .local/sets --list-sets
reht2 --sets sets --sets .local/sets --choose-set --set-settings .local/active.cfg
reht2 --sets sets --sets .local/sets --set-settings .local/active.cfg
reht2 --sets .local/sets --set steam --headless --ticks 80 --profile .local/profiles
```

## Harbor · Северный порт

`harbor@3` запускает ту же игру Enhanced, что Steam и GOG. На первом этапе для него заново нарисованы текстуры, спрайты и палитра меню. Для сборки необходим локальный импорт v3 из предыдущего раздела. Модели, карты, игровые таблицы, звуки, видео и шрифты пока берутся из него. Пакет остаётся на вашем компьютере.

```sh
python -m pip install "Pillow>=9.2" "numpy>=1.23"
python tools/build_harbor.py --base .local/sets/steam
python tools/play.py harbor --check
python tools/play.py harbor --headless
python tools/play.py harbor
```

Для GOG замените путь в `--base`. Для запуска готового пакета достаточно `reht2 --sets sets --set harbor`. Можно перенести один каталог `sets/harbor` на другую машину вместе с подходящей сборкой движка. В меню выберите «В рейс», «Симулятор» и «Грузовик», задайте трафик и нажмите «Новая игра». Управление по умолчанию стрелками. [Сборка, сравнение со Steam и ограничения первого этапа](docs/HARBOR.md).

## Что проверено

- Steam и GOG запускают карьерный мир Enhanced. Без окна стандартная проверка начинает игру, подаёт газ и возвращает хеш состояния участников. На Windows x64 и Linux x64 при одинаковых настройках хеш на такте 80 совпал с оконным запуском на той же системе. Между платформами есть расхождения.
- В доступной копии CD проверены импорт и диагностика. В ней отсутствуют `kmjin.ini` и часть файлов меню. Полный запуск с CD остаётся открытым.
- У Harbor, Steam и GOG на каждой из пяти платформ совпали подписи мира после 80 тактов при одинаковом управлении. В Linux с OpenGL дополнительно сверены 145 состояний и траектории участников при разгоне, повороте и торможении на всех трёх наборах. Для графики действуют [требования Enhanced](docs/ENHANCED.md).
- Сборки Windows x86 и x64, Linux x64 и Linux ARMv7 и ARM64 под QEMU проверены отдельно. [Инструкция для ARM и сравнения прогонов](docs/ENHANCED.md) и [описание формата, сохранений и поставки](docs/RESOURCE_SETS.md).

## Матрица и история

`python tools/build_site.py` создаёт `.local/pages/index.html`. Для просмотра одним файлом используйте `python research/matrix.py --html .local/report.html`. Основная матрица показывает результаты v3. Прежний рейс Harbor и дополнение Parcel доступны в архиве v2 на той же странице. Её результаты не подтверждают совпадение поведения с оригинальной игрой.

`python tools/build_site.py --archive` создаёт историческую матрицу в `.local/archive/index.html`. Старые идентификаторы, журналы и наблюдения сохранены. Для их воспроизведения предусмотрена отдельная конфигурация `cmake -S . -B build/history -DREHT2_ENHANCED=OFF`. В обычной сборке отсутствуют цели `reht2_sim`, `reht2_session` и `reht2_trip`.

---

[Сообщить о расхождении](https://github.com/smbdsbrain/reHT2/issues/new?template=observation.md) · [Подключение данных](docs/PUBLISHING.md) · [Справочник команд](docs/GUIDE.md) · [Архитектура](ARCHITECTURE.md) · [Происхождение материалов](PROVENANCE.md)

Собственный код reHT2 распространяется по [WTFPL v2](LICENSE). Для [адаптаций в переносимом профиле](docs/ENHANCED.md) сохранены [условия MIT](packaging/NOTICE.txt). У полной сборки остаются [отдельные условия](engine/README.md#лицензия). Данные оригинальной игры в поставку не входят.

## Благодарность King of the Road: Enhanced

**Спасибо Алексею Воронову (Voron295) и всем участникам [king_enhanced](https://github.com/Voron295/king_enhanced)** за восстановление игровой логики, развитие рендера, звука, управления и сети, документацию и инструменты тестирования. Благодаря их работе в reHT2 можно собирать и запускать полную игру из исходников. Основой полной сборки служит [их код](engine/) на ревизии [022f5929](https://github.com/Voron295/king_enhanced/tree/022f5929e473c33fcf4ccad50962f81fdac476bd).

Восстановленный код и данные игры принадлежат Fulqrum Publishing. Условия нового кода Enhanced и его зависимостей приведены в [описании авторов](engine/README.md#лицензия), [MIT](engine/LICENSE) и [перечне сторонних компонентов](engine/THIRD_PARTY.md). WTFPL относится к собственному коду reHT2.
