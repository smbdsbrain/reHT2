# <img src="site/badge.svg" alt="reHT2" width="216">

**reHT2** — переносимый движок на C++17 для собственных наборов ресурсов и пользовательских данных «Дальнобойщиков 2» (Hard Truck 2 / King of the Road). Цель проекта — воспроизвести на разных платформах управление грузовиком, поведение соперников и экономику оригинала.

[Матрица совместимости](https://smbdsbrain.github.io/reHT2/) · [Как помочь](CONTRIBUTING.md) · [План разработки](ROADMAP.md) · [WTFPL v2](LICENSE)

## Полная игра

Цель `reht2` собирает физику, транспорт, дорожную сеть, ИИ, экономику, меню и сетевой режим Enhanced вместе с выбором ресурсов reHT2. В дереве исходников уже есть SDL3, FreeType, ENet, шейдеры и другие необходимые компоненты. Второй репозиторий и установленная программа Enhanced для сборки не нужны. Для запуска полной игры понадобятся собственные данные. Для импорта используйте Python 3.9+. Если у вас остался сокращённый импорт без `kmjin.ini`, выберите новую папку назначения.

### Windows x64

```powershell
python tools/import_game.py steam "путь к установке Steam" --out .local/full/steam
cmake --preset enhanced-x64
cmake --build --preset enhanced-x64 --parallel 8
.\build\Windows\enhanced-x64\Release\reht2.exe --sets .local/full --set steam
```

Для x86 замените `enhanced-x64` на `enhanced-x86`. Нужны CMake 3.21+, Visual Studio 2022 с компонентами C++ и Windows SDK. Проверьте собранную программу через `ctest --preset enhanced-x64 --output-on-failure`.

Чтобы при запуске выбрать игру или независимый рейс, откройте настройки. В следующий раз опустите `--choose-set`, чтобы использовать сохранённый выбор.

```powershell
.\build\Windows\enhanced-x64\Release\reht2.exe --sets sets --sets .local/full --choose-set --set-settings .local/active.cfg
```

### Linux

```sh
python3 tools/import_game.py gog "путь к установке GOG" --out .local/full/gog
cmake --preset enhanced
cmake --build --preset enhanced --parallel 8
./build/Linux/enhanced/reht2 --sets .local/full --set gog
```

Для оконного режима в Linux нужны системные библиотеки разработки для SDL3 и OpenGL. [Инструкция по сборке и проверке](docs/ENHANCED.md) описывает параметры запуска, профили и границы режимов. Для демонстрационного рейса, ARM и минимальной сборки без графического устройства см. [быстрый старт](#быстрый-старт).

### Как различать режимы

При выборе Steam, GOG или CD программа `reht2` запускает игровую логику Enhanced с отдельным профилем. Для Steam и GOG проверены выход из меню на дорогу и управление. Запуск полной игры с русского CD 8.0 ещё не проверен. Набор `harbor` и режим `--headless` используют переносимую симуляцию reHT2. Сохранения этих двух режимов различаются. Для автоматического рейса без оригинала в той же сборке выполните `reht2 --sets sets --set harbor --pilot`, указав путь к программе.

## Что уже работает в переносимой симуляции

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

Собственный код reHT2 распространяется по [WTFPL v2](LICENSE). Для [адаптаций в переносимом профиле](docs/ENHANCED.md) сохранены [условия MIT](packaging/NOTICE.txt). У полной сборки остаются [отдельные условия](engine/README.md#лицензия). Данные оригинальной игры в поставку не входят.

## Благодарность King of the Road: Enhanced

**Спасибо Алексею Воронову (Voron295) и всем участникам [king_enhanced](https://github.com/Voron295/king_enhanced)** за восстановление игровой логики, развитие рендера, звука, управления и сети, документацию и инструменты тестирования. Благодаря их работе в reHT2 можно собирать и запускать полную игру из исходников. Основой полной сборки служит [их код](engine/) на ревизии [022f5929](https://github.com/Voron295/king_enhanced/tree/022f5929e473c33fcf4ccad50962f81fdac476bd).

Восстановленный код и данные игры принадлежат Fulqrum Publishing. Условия нового кода Enhanced и его зависимостей приведены в [описании авторов](engine/README.md#лицензия), [MIT](engine/LICENSE) и [перечне сторонних компонентов](engine/THIRD_PARTY.md). WTFPL относится к собственному коду reHT2.
