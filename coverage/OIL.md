# Наливные перевозки

[Сценарии](CASES.md#oil) · [Источники](evidence/oil-original.md) · [Результаты](evidence/oil-reht2.md)

## Проверка после правки

```powershell
python research/quick_coverage.py --dev --case OIL
python research/quick_coverage.py --dev --case OIL --case HITCH --case ORDER
```

Первая команда выполняет 100 условий в одном процессе. Вторую используйте при общих правках сцепки, ведомости и ставок. На готовой сборке для выборки подойдут `--case OIL-04` и `--case BULK.1401.18`. Они выбирают группу OIL. Индивидуальный тест запускается по имени, например `build/Windows/atomic-ninja/tests/test_oil.exe opposite`.

## Сеанс без окна

Переменные `$game`, `$goods`, `$stock` и `$tables` готовятся [как для обычного склада](DEPOTS.md). Пример проверяет видимость адреса и груза, отцепку и возврат. Последняя команда игрока снимает заказ со штрафом, код выхода 3 ожидаем.

```powershell
$build = 'build/Windows/headless-x64'
cmake --build $build --config Release --target quick_oil_data
$exe = Join-Path $build 'Release/reht2_delivery.exe'
$base = @('--data',$game,'--goods',$goods,'--depot',$stock,'26','--from','1201','--seed','1')
& $exe @base --trailer 41 --plan
'Num+','T','T','180 Up Left','Num-' | & $exe @base --trailer 41 --player --solo --navigation --hud
'T','X','360 Up Centre','T','Num-' | & $exe @base --pickup-trailer 41 --trailer-gap-mm 14000 --player --solo --hud
'Num+','1 Release Centre','360 Release Centre','1 Release Centre','2250 Release Centre','Num-' | & $exe @base --trailer 41 --player --hud --hit 11@2
```

У нефтебаз адреса 1101, 1201, 1301 и 1401. Для расчёта используется путь до узла приёмки АЗС. Внутреннему индексу 15 соответствует адрес пути 1500 и номер АЗС 21. Последний индекс 28 соответствует 2800 и АЗС 35. У станции № 33 две физические площадки. Обе принимают один и тот же заказ.

В режиме `--race` для топлива с маской 4 подбор соперников пропускается. Это проверяет [OIL-07](STREAK.md) на всех 12 совместимых тягачах. Для этой проверки используйте `--case STREAK`.

## Контроль партии правок

```powershell
python research/quick_coverage.py --build $build --case OIL --tables $tables --both --out .local/oil-x64.json
python research/quick_coverage.py --merge .local/oil-x64.json .local/oil-x86.json .local/oil-linux.json
python research/quick_coverage.py --audit coverage/evidence/oil-reht2.json --matrix
```

Для объединения предварительно повторите первую команду на Windows x86 и Linux x64 с путями к соответствующим сборкам и отдельными именами файлов. В WSL добавьте `--local-copy`. Для пересборки служит `--compile`. Для аудита сохранённого отчёта достаточно последней команды. Для пересчёта нужны локальные данные обеих редакций и [архив рынка](evidence/depots-original.md).

Вызов `test_oil --fleet ROOT GOODS STOCK` один раз загружает карту, набор шасси и товарный справочник. Для каждой пары строится один путь. Вход на площадку, выход за границу и повторная попытка проверяются короткими переходами. Полный контроль поведения на дороге и динамическое сравнение с оригиналами остаются отдельными задачами.
