# Оборудование, повреждения и груз

В [пакете ходовой части](WHEELS.md) уточнено влияние рамы и подвески на удар. Рама ослабляет импульс для кузова и груза. Подвеска дополнительно ослабляет воздействие на груз. Старый отчёт devices фиксирует состояние прежней сборки.

[Сводка серии](evidence/devices-reht2.md) · [Что проверено в оригинале](evidence/devices-original.md) · [Результаты по условиям](evidence/devices-reht2.json) · [Мастерская](STATIONS.md)

## Быстрый цикл

Группа `DEVICES` объединяет 136 условий по 14 сценариям. Одна команда с несколькими `--case` исключает повторы. После изменения игрового кода достаточно собрать затронутую группу. Для подготовленного каталога Windows x64 команды выглядят так.

```powershell
$b = "build/Windows/headless-x64"
python research/quick_coverage.py --build $b --case DEVICES --compile
python research/quick_coverage.py --build $b --case SERVICE-13 --case ORDER-22
python research/quick_coverage.py --build $b --case VEHICLE --compile
ctest --test-dir $b -C Release -R '^devices[.]trip_frame$' --output-on-failure
```

`VEHICLE` объединяет 553 условия в девяти процессах. Включены DEVICES, POWER, FUEL, COMPANY, RING, RADAR, PATROL и HUD. Без таблиц рейсы по оригинальной карте не запускаются. Обычная итерация после сборки обходится без `--compile`. При ошибке стенд выводит последнюю проверку. Для поиска взаимного влияния тестов добавьте `--isolate`. При записи через `--out` раздельный запуск тоже включается только явно. Индекс CMake задаёт порядок проверок, стенд сверяет каждый полученный маркер `running` и общее число успешных условий.

В одном парном замере на готовой сборке Windows x64 группа DEVICES заняла 0,05 с в одном процессе и 1,02 с с `--isolate`. Это время по таймеру команды без компиляции. В том же замере VEHICLE заняла 0,45 с. Числа пригодны для выбора цикла разработки на этой машине.

## Управление

`--equipment MASK` задаёт начальную комплектацию и включает эксплуатацию машины. Бит 0 соответствует первой кнопке [СТО](STATIONS.md), бит 18 последней. Нельзя одновременно выбрать два комплекта шин, подменить комплектацию сохранённой машины или дублировать `--extra-tank`. На СТО действуют прежние команды. При установленном антирадаре или окраске считываются зоны измерения скорости. После покупки навигатора стрелка доступна во время заказа.

```powershell
$p = "$b/Release/reht2_delivery.exe"
$root = ".local/ref0/steam/lab13/game"
$tables = "../../ML/general/rignroll/game_kb/data/sch_decoded"
$a = @("--data",$root,"--goods","$tables/merchandise.txt","--offer","AUTO_MECCANO","21","--solo","--hud")
@("Num+","118 Release Centre","1 Release Centre","Horn On","1 Release Centre","Horn Off","119 Release Centre","Num-") |
    & $p @a --equipment 425984 --player --cargo-risk 250001 2 0
& $p @a --equipment 65536 --pilot --fire-at 2 --water --event cancel@604
```

Обе команды завершают перевозку отказом, ожидаемый код выхода 3. Первая проба показывает обозначение товара и гудок в кадрах управления. `Horn On` удерживает сигнал до `Horn Off` или выхода из режима вождения. Оба действия не продвигают часы. Вторая проба останавливается сразу после автоматического тушения. `--water` подключает проверку высоты кабины по областям B3D.

`--cargo-risk PPM ROLL PICK` подаёт прогресс и два явных результата розыгрыша. При прогрессе выше 250 000 миллионных и остатке 2 от деления ROLL на 5 выбирается запрещённый товар того же типа кузова. Индекс равен остатку от деления PICK на число кандидатов. Топливо исключено. В накладной остаётся объявленный товар. Количество, масса, объём, устойчивость к повреждению и денежная оценка зависят от настоящего товара. При наличии сканера в нечётные секунды панель открывает его номер. `--fire-at TICK` вводит внешний повод в такт движения. Эти два диагностических входа позволяют точно воспроизводить выбор и возгорание. Время следующей смены склада и произвольная атака в мире пока не воспроизводятся.

| Поле HUD | Значение |
|---|---|
| `devices.installed` и `lit` | Битовые маски купленных и действующих индикаторов |
| `devices.bars` | Шины, тормоза, двигатель, кабина в пределах 0…76 |
| `devices.repair` | Семь цен ремонта в целых денежных единицах, в порядке кнопок СТО |
| `devices.fire` | 0 покой, 1 нагрев от соседа, 2 пожар, 3 выгорание, 4 охлаждение |
| `devices.charges` | Оставшиеся автоматические срабатывания |
| `devices.horn` | 0 выключен, 1 лёгкая машина, 2 тяжёлая, 3 усиленный сигнал. Громкость и радиус относятся к звуковому событию |
| `devices.detector` | 0 нет сигнала, 1…4 уровень индикации |
| `devices.scanner` и `order.cargo_id` | Признак обнаружения и номер товара, видимый в текущую секунду |
| `gps` | Остаток пути в миллиметрах, составляющие направления вперёд и влево в миллионных долях |

## Приёмка

Папки с пользовательскими установками и расшифрованной таблицей остаются снаружи проекта. Внешний цикл использует локальные копии из `.local/ref0/{steam,gog}/lab13/game`. При работе через WSL опция `--local-copy` на время проверки переносит только нужные данные во временный каталог.

```powershell
python research/quick_coverage.py --build build/Windows/headless-x64 --case DEVICES --tables $tables --both --compile --out .local/ref0/wave/device-x64.json
python research/quick_coverage.py --build build/Windows/headless-x86 --case DEVICES --tables $tables --both --compile --out .local/ref0/wave/device-x86.json
```

```bash
python3 research/quick_coverage.py --build build/Linux/headless --case DEVICES --tables ../../ML/general/rignroll/game_kb/data/sch_decoded --both --compile --local-copy --out .local/ref0/wave/device-linux.json
```

```powershell
python research/quick_coverage.py --merge .local/ref0/wave/device-x64.json .local/ref0/wave/device-x86.json .local/ref0/wave/device-linux.json
python research/quick_coverage.py --audit coverage/evidence/devices-reht2.json --matrix
```

`test_devices --fleet ROOT MERCHANDISE` читает один каталог и одну таблицу за процесс. [Стенд](../research/probe_devices.py) независимо извлекает массу и объём из TECH и характеристики из таблицы товаров. Сравнение охватывает все 43 × 107 пар, включая отклонённые. На каждом моторном слоте проверяются два комплекта оборудования. Маршрутные пробы ограничены 1 205 тактами. Для обычной проверки исходников таблицы и исполняемые файлы оригинала не требуются.
