# <img src="site/badge.svg" alt="reHT2" width="216">

**reHT2** — переносимый движок на C++17 для собственных наборов ресурсов и пользовательских данных «Дальнобойщиков 2» (Hard Truck 2 / King of the Road). Цель проекта — воспроизвести на разных платформах управление грузовиком, поведение соперников и экономику оригинала.

[Матрица совместимости](https://smbdsbrain.github.io/reHT2/) · [Как помочь](CONTRIBUTING.md) · [План разработки](ROADMAP.md) · [WTFPL v2](LICENSE)

## Что уже работает

**Свободная поездка** доступна на Windows и Linux. В меню можно выбрать машину, настроить управление и погоду.

**Карьера пока экспериментальная.** Можно брать заказы, покупать машины, нанимать водителей и продолжать игру после выхода. Для [первого запуска](#карьера) нужны внешние текстовые таблицы и ассортимент складов.

**Насколько близко к оригиналу?** В двух рейсах до Горного у reHT2 и [оригинала из Steam](https://smbdsbrain.github.io/reHT2/#id=REF-15) совпали место на финише, сохранность груза и оплата. В обоих [сравнениях с GOG](https://smbdsbrain.github.io/reHT2/#game=gog&id=REF-15) reHT2 завысил выплату. Для русского CD 8.0 пока проверили импорт и короткую поездку.

## Быстрый старт

### Рейс без установки игры

Скачайте исходники reHT2 и откройте в терминале каталог с `CMakeLists.txt`. Для запуска «Северного порта» без окна нужны CMake 3.21+ и компилятор C++17. Для расширенного теста `sets.trip` нужен Python 3.9+. Сборка не скачивает код, SDK или данные игры.

**Windows x64** · PowerShell и Visual Studio 2022 с поддержкой C++

```powershell
cmake --preset headless-x64
cmake --build --preset headless-x64 --target reht2_trip test_sets --parallel 4
ctest --test-dir build/Windows/headless-x64 -C Release -R '^sets' --output-on-failure
.\build\Windows\headless-x64\Release\reht2_trip.exe --sets sets --set harbor --headless
```

**Linux**

```sh
cmake --preset headless
cmake --build --preset headless --target reht2_trip test_sets --parallel 4
ctest --test-dir build/Linux/headless -R '^sets' --output-on-failure
./build/Linux/headless/reht2_trip --sets sets --set harbor --headless
```

Машина проходит мост между двумя участками и доставляет 204 кг. В JSON появится `"phase":"paid"`. Добавьте `--overlay parcel`, чтобы заменить экономику и перевезти 850 кг. Через `--choose-set --set-settings active.cfg` вместо `--set harbor` можно выбрать набор и дополнения в настройках. В следующий раз достаточно `--set-settings active.cfg`. В обоих случаях укажите те же корни `--sets`.

Для **поездки в окне** выполните две команды сборки GLES2 из шага 2 ниже. Запустите полученный `reht2_trip` с аргументами `--sets sets --set harbor`. Примите груз клавишей **Enter**, ведите машину стрелками. `--pilot` проводит рейс автоматически, `--touch` включает сенсорный руль, педали и кнопку Enter. Экран выбора `--choose-set` в этой сборке открывается в окне.

В [руководстве по наборам](docs/RESOURCE_SETS.md) есть пример для авторов, установка движка и данных по отдельности, сохранения и проверка ARM через QEMU. У независимого формата v1 пока один маршрут и одна машина на набор. Для свободной карьеры на карте оригинала нужны данные игрока.

### Поездка на данных Steam, GOG или CD

#### 1. Подключите данные

Нужен Python 3.9+. Выберите **одну** команду и подставьте свой путь. В Linux используйте `python3`.

```sh
python tools/import_game.py steam "путь к папке игры в Steam"
python tools/import_game.py gog "путь к папке игры в GOG"
python tools/import_game.py cd "путь к диску.iso"
```

Скрипт скопирует данные в `.local/game/` и оставит оригинал без изменений. Если импорт уже сделан старой версией, добавьте манифест командой `python tools/import_game.py steam --register`. Для других редакций замените `steam` на `gog` или `cd`. Прежний запуск `--data .local/game/steam --menu` также работает.

#### 2. Соберите и запустите движок

Нужны CMake 3.21+, компилятор C++17 и [библиотеки SDL2, EGL и OpenGL ES 2.0](docs/P4.md#окно-и-графические-тесты).

**Windows x64** · PowerShell и Visual Studio 2022 с поддержкой C++

```powershell
cmake --preset gles-x64
cmake --build --preset gles-x64 --target reht2_trip --parallel 4
.\build\Windows\gles-x64\Release\reht2_trip.exe --sets .local/game --set steam --menu
```

**Linux**

```sh
cmake --preset gles
cmake --build --preset gles --target reht2_trip --parallel 4
./build/Linux/gles/reht2_trip --sets .local/game --set steam --menu
```

В меню «Игра» выберите машину и нажмите «Начать поездку». Стрелки управляют машиной, **F1** показывает клавиши, **V** меняет камеру.

## Карьера

После сборки укажите папку с готовыми `merchandise.txt`, `evehicles.txt` и, для продавцов, `vd.txt`. Импортёр не преобразует SCH. Для первого запуска подойдёт ваше сохранение оригинальной игры PL1. Из него берётся только ассортимент складов.

```sh
python tools/play.py steam --career --tables TABLES --from-save SAVE.pl1
```

В меню выберите **Игра → Начать карьеру**. У склада нажмите **Enter**, чтобы взять заказ. **Tab** открывает карту, **F3** показывает груз и срок, **F2** открывает рейтинг, **F4** показывает вашу фирму. **Esc** в дороге сохраняет рейс и возвращает в меню.

При следующем запуске опустите `--from-save SAVE.pl1` и выберите **Продолжить**. [Первый рейс, наём и ограничения](docs/PLAY.md).

---

[Сообщить о расхождении](https://github.com/smbdsbrain/reHT2/issues/new?template=observation.md) · [Подключение данных](docs/PUBLISHING.md) · [Справочник команд](docs/GUIDE.md) · [Архитектура](ARCHITECTURE.md) · [Происхождение материалов](PROVENANCE.md)

Собственный код reHT2 распространяется по [WTFPL v2](LICENSE). Для [перенесённых компонентов king_enhanced](docs/ENHANCED.md) сохранены [условия MIT](packaging/NOTICE.txt). Данные оригинальной игры в поставку не входят.
