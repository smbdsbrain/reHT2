# Стоянки, контакты и обновление предложений

[Матрица](README.md) · [Наблюдения](evidence/market-original.md) · [Результаты](evidence/market-reht2.md) · [Продавцы](DEALERS.md) · [Наём](COMPANY.md)

[Расширенный учёт](FIRM.md) включает водителей с прицепом. Для полного каталога в начале 35 продавцов и 20 кандидатов. В REF-20…22 прежняя выборка из 47 мест остаётся отдельной серией. Для быстрой проверки одной сделки используйте [короткую доставку](FIRM.md#короткий-пример-через-cli).

## Создать рынок и подойти к машине

В PowerShell после сборки `headless-x64` укажите `HT2_STEAM` и `RIGNROLL`, как в [примере гаража](DEALERS.md). В режиме стенда координаты задаются явно. При выборе используется трёхмерная позиция, включая высоту.

```powershell
$bin = "build/Windows/headless-x64/Release"
$t = Join-Path $env:RIGNROLL "game_kb/data/sch_decoded"
$work = ".local/ref0/wave/parking"
New-Item -ItemType Directory -Force $work | Out-Null
$inputs = @("--data",$env:HT2_STEAM,"--goods","$t/merchandise.txt","--vehicles","$t/evehicles.txt")
$shop = @("--garage","$t/vd.txt") + $inputs
$first = & "$bin/reht2_delivery.exe" @shop --owned 63 --opening-micro 100000000000 --populate 42 --company-save "$work/start.rhtc" | ConvertFrom-Json
$sale = $first.market | Where-Object { $_[2] -eq "sale" } | Select-Object -First 1
$xyz = $sale[3..5]
& "$bin/reht2_delivery.exe" @shop --company-load "$work/start.rhtc" --near @xyz --buy-here --company-save "$work/purchase.rhtc"
```

Для отдельного контроля найма вернитесь к `start.rhtc`. Участник с отложенным стартом нужен для гарантированной победы в этом тесте.

```powershell
& "$bin/reht2_delivery.exe" @inputs --company-load "$work/start.rhtc" --race --pilot --offer AUTO_MECCANO 21 --entrant 19 90000 -2922.6693083629975 -4401.417406723677 20 --company-save "$work/licence.rhtc"
$paid = & "$bin/reht2_delivery.exe" @shop --company-load "$work/licence.rhtc" | ConvertFrom-Json
$driver = $paid.market | Where-Object { $_[2] -eq "hire" -and $_[1] -eq 72 } | Select-Object -First 1
$xyz = $driver[3..5]
& "$bin/reht2_delivery.exe" @shop --company-load "$work/licence.rhtc" --near @xyz --hire-here 120000000 --company-save "$work/firm.rhtc"
```

Результат `market` содержит строки `[узел, вариант, роль, X, Y, Z, срок]`. Роли `sale`, `hire` и `expired` различают предложение машины, доступного водителя и окончание его ожидания. Срок в тактах 120 Гц. Без команды покупки или найма `--near` только выбирает машину. За пределами 12 м возвращается `outside`. При равной дистанции выигрывает меньший индекс. После сделки занятое место освобождается. Успешный договор возвращает `last_driver` для следующего рейса через `--worker`. Баланс, сроки, заявки, стоянки и состояние генератора сохраняет RHTC v3.

## Парные проверки без запуска оригинала

```powershell
ctest --preset headless-x64 -L market --output-on-failure
ctest --preset headless-x64 -R company.flow.market --output-on-failure
python research/compare_market.py --extract --out .local/ref0/wave/market-observed.json
python research/compare_market.py --program "$bin/reht2_delivery.exe" --tables $t --strict --out .local/ref0/wave/market-x64.json
```

Для Windows x86 используйте `headless-x86` и `market-x86.json`. Для Linux выполните следующие команды после сборки `headless`. Нужны четыре архивные серии в `.local/ref0/lab`, обе установки `lab13` и таблицы. Контрольные отпечатки проверяются автоматически.

```sh
python3 research/compare_market.py --program build/Linux/headless/reht2_delivery --tables "$RIGNROLL/game_kb/data/sch_decoded" --strict --out .local/ref0/wave/market-linux.json
python3 research/compare_market.py --merge .local/ref0/wave/market-x64.json .local/ref0/wave/market-x86.json .local/ref0/wave/market-linux.json --out .local/ref0/wave/market-merged.json --strict
```

`--strict` требует прохождения REF-20 и REF-21 Steam. Отдельно добавьте `--check-rotation` для REF-22. При расхождении возвращается 2. Результаты GOG записываются при каждом запуске. [Стенд](../research/compare_market.py) подаёт данные из первого снимка через `--garage VD.txt --market-trace 42`, без `--owned`. Во входном потоке сначала число мест, затем тройки из номера RNOD, варианта и срока найма или нуля для продавца. Далее число срезов и записи из двух часов и трёх координат игрока. Строго возрастают только часы карьеры.

## Границы профиля

Движок сам выбирает места и машины по seed, если указан `--populate`. В [эталонном повторе](evidence/market-original.md) используется конкретное начальное состояние исходной игры. Все номера узлов глобальны в пределах 39 файлов ENV. Из 762 RNOD для этого профиля выделены 69 обычных мест, 11 `old_car_*`, 11 `hidden_car_*` и одно `node_stolen_*`. Порядок стоянок не совпадает с нумерацией складов. Символы обычной точки после `node_car_` должны быть четырьмя цифрами. Точки ремонта, заправки, `pos_hidden_*` и `pos_parking_*` не получают продавца автоматически.

Для обычных площадок выбирается группа с меньшей занятостью. Шесть обычных точек с ненулевым флагом исключены из свободной расстановки. Кандидаты выбираются без повтора из списка свободных перевозчиков, включая тягачи. Срок задан в диапазоне от 1 200 до 2 699 с. Истёкшие предложения исчезают из выбора, автомобиль пока остаётся. Смена машин у продавцов проверяется на срезах, при расчёте поездки игрока и при обращении к стоянке. Отдельная видимая машина в 3D, реальный подъезд, движение ушедших кандидатов, восполнение пустых мест и влияние конкурирующих покупателей остаются открытыми. Сроки и расстояния профиля требуют новых измерений.
