# Карта, пейджер и обвалы

[Сценарии](CASES.md#map) · [Наблюдения](evidence/travel-original.md) · [Числа](evidence/travel-reht2.md) · [Исходники тестов](../research/quick_coverage.py)

## Быстрый цикл

При изменении нескольких связанных функций проверяйте их общей серией. `--case` разрешено повторять. Стенд объединяет зависимости и запускает каждую группу один раз. В этой серии `TRAFFIC-13` выбирает 52 проверки столкновений, маршрутов и сохранения. `MAP-01…05`, `MAP-07…09` и `HUD-23` используют 34 проверки карты, сообщений и позиции сотрудника. `MAP-06` объединяет обе группы. Без `--case` выполняется весь пакет. Дальнейшие группы добавляйте через `LABELS` и целевые зависимости CMake.

Для срезок используется [отдельный пакет CUT](SHORTCUTS.md). Совместную локальную проверку запускайте с `--case CUT --case MAP-06`. Для записи отпечатков через `--out` выбирайте каждый пакет отдельно.

Один раз сконфигурируйте дерево. На Windows используйте `headless-x64` или `headless-x86`, на Linux `headless`. Выбор названия каталога приведён для текущих пресетов. После изменения кода укажите `--compile` для инкрементальной сборки затронутых целей. При повторе на той же программе пропустите этот флаг.

```powershell
cmake --preset headless-x64
python research/quick_coverage.py --build build/Windows/headless-x64 --compile --case MAP-07 --case HUD-23
python research/quick_coverage.py --build build/Windows/headless-x64 --compile --case MAP-06
python research/quick_coverage.py --build build/Windows/headless-x64
```

Без `--tables` игровые данные не нужны. С этим флагом добавляются короткие сцены. Путь указывает на внешний каталог с `Ms.txt`, `merchandise.txt` и `evehicles.txt` владельца. Отдельно укажите корень игры или используйте подготовленную копию `.local/ref0/steam/lab13/game`. Исходная программа читается только для сверки версии и контрольных точек переключения. Основная редакция по умолчанию Steam.

```powershell
python research/quick_coverage.py --build build/Windows/headless-x64 --tables TABLES --data "$env:HT2_STEAM"
python research/quick_coverage.py --build build/Windows/headless-x64 --tables TABLES --case TRAFFIC-13
```

В WSL при хранении проекта на смонтированном диске добавьте `--local-copy`. На каждую редакцию создаётся свой временный каталог с WAY, B3D, TECH и идентификатором поставки. Копии удаляются при выходе. В контрольном опыте это сократило проход по двум редакциям с 41,70 до 5,73 с с одинаковым JSON. В последней версии добавлена проверка отмены в том же пакете.

## Приёмка пакета

Проходите на разных архитектурах после серии изменений. Сводка проверяет одинаковость кратких сцен на всех трёх целях и хранит SHA-256 каждой сборки. Старые полные серии сохраняют собственные отпечатки. Для `--both` нужны обе копии `lab13`. Эти команды не начинают длинную доставку.

```powershell
python research/quick_coverage.py --build build/Windows/headless-x64 --compile --tables TABLES --both --out .local/ref0/wave/short-x64.json
python research/quick_coverage.py --build build/Windows/headless-x86 --compile --tables TABLES --both --out .local/ref0/wave/short-x86.json
```

```sh
python3 research/quick_coverage.py --build build/Linux/headless --compile --tables TABLES --both --local-copy --out .local/ref0/wave/short-linux.json
```

```powershell
python research/quick_coverage.py --merge .local/ref0/wave/short-x64.json .local/ref0/wave/short-x86.json .local/ref0/wave/short-linux.json
python research/quick_coverage.py --audit coverage/evidence/travel-reht2.json --matrix
python research/test_quick_coverage.py
```

## Рейс с картой

Один полный рейс на Steam позволяет принять связку с приёмом заказа, предупреждениями, отложенной оплатой помощи, выгрузкой и состоянием мира. `PROGRAM` означает собранный `reht2_delivery`. Пути вывода должны быть новыми и лежать за пределами каталога игры.

```powershell
& PROGRAM --data "$env:HT2_STEAM" --goods TABLES/merchandise.txt --vehicles TABLES/evehicles.txt --offer AUTO_MECCANO 21 --race --traffic --roadworks --seed 10 --signals --radars --auto-rescue --pilot --messages TABLES/Ms.txt --panel tab@0 --panel tab@72000 --panel p@72200 --panel tab@78000 --road-save .local/clock.rhtw --report .local/trip.html
```

Повторяемый ключ `--panel` принимает `tab`, `p`, `mute` или `sound` с номером такта через `@`. Номера идут по возрастанию, несколько команд одного такта разрешены. Tab меняет режим карты в безоконной модели. P читает сообщения от последнего к ранним. В локальном HTML кнопки переключают обзор пути, региона и области вокруг машины. Есть фильтр меток, история по P и кнопка звука. Клавиша Escape закрывает просмотр истории. Файл отчёта содержит локальные координаты и сообщения, не включайте его в дистрибутив.

С `--road-load .local/clock.rhtw` следующий рейс получает те же часы дорожных событий. Положение машин и баланс в этот формат не входят. `--road-save` сохраняет фазу на момент расчёта до моделирования поздних финишей.

## Пробы без рейса

```powershell
'10 3 71999 -1 6 1 0 18000 500 72000 -1 6 1 0 18000 500 72001 -1 6 -1 0 18000 500' | & PROGRAM --rock-scan --data ROOT
'7 0 tab 1 goal 664 120 site 6 121 p 720 site 0 721 clear 722 tab' | & PROGRAM --map-scan --data ROOT
```

Для `--rock-scan` первая пара задаёт начальное число и количество проб. В каждой пробе идут абсолютный такт, действие (−1 оставить автоматический выбор, 0 снять ограничение, 1…17 установить событие), номер обвала (1…8, 15…17), направление ±1, смещение влево в мм, скорость в мм/с, стойкость в тысячных. Доступны `--save FILE` и `--resume FILE`.

Для `--map-scan` укажите число команд и пары «такт действие» с аргументами. Команды `tab`, `p`, `wait` и `pause` не требуют параметров. `pose X Y Z YAW` принимает метры и радианы. `filter MASK` задаёт биты категорий в порядке [таблицы](evidence/travel-original.md). `goal RNOD` меняет цель, `clear` снимает её. `site N` задаёт событие, `volume N` — проценты. `car ID VAR COLOR X Y Z`, `follow ID` и `dismiss ID` управляют наблюдаемыми машинами. При наличии `--messages FILE` команда `msg KEY VALUE` принимает `-` без аргумента, `sИмя`, `d3` или `g42.5`. Команды действуют на общей шкале времени внутри одного процесса.
