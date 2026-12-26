# Продолжение перевозки после выгрузки игрока

[Матрица](README.md) · [Наблюдения Steam и GOG](evidence/haulage-original.md) · [Результаты](evidence/haulage-reht2.md) · [Атомарные проверки](ATOMIC.md)

## Быстрая работа

Выбирайте одну команду по области изменения. Первая обновляет зависимости и запускает 150 атомарных проверок в одном процессе. Вторая повторяет их с готовыми программами. Третья объединяет 1 038 проверок карьеры, включая склады, фирму, наём и общую гонку.

```powershell
python research/quick_coverage.py --dev --case HAULAGE
python research/quick_coverage.py --build build/Windows/headless-x64 --case HAULAGE
python research/quick_coverage.py --dev --case CAREER
```

Для одного перехода подойдёт `build/Windows/headless-x64/tests/Release/test_haulage.exe race_cross`. Допустим запуск нескольких условий через `--batch race_live race_overlap race_chain`. Локальные данные этим тестам не требуются.

## Как продолжается рейс

В карьере с гаражом и участниками `--race --vehicles` водитель сохраняет свой номер, машину, накладную и оставшуюся дорогу. В момент оплаты игроку у ещё движущегося участника нет будущей выплаты и известного такта прибытия. При следующей операции со временем он продолжает движение. Занятые машины исключаются из следующего состава. Расчёт с сотрудником списывается с его договора. У незавершённой перевозки после игрока нет второй премии и лицензии.

* `--garage … --company-load FILE --firm` выводит `firm.haulers`. Для каждого водителя указаны `driver`, город `town`, число сдач `delivered`, истечений `expired` и такт новой попытки `ready`. У машины на маршруте есть ворота `code`, город `target`, товар `cargo`, билет `ticket`, цена, срок, координаты и счётчики переключений. Билет 0 означает продолжение общей гонки. Дробные значения `quantity_micro` и `rate_micro` выражены в миллионных.
* `--wait-ticks N` переводит часы на N тактов по 1/120 с. Пройденное расстояние `travel` и положение на дороге `progress` приведены в долях миллиметра, 1 080 долей составляют миллиметр. `arrival_mm` измеряется в целых миллиметрах от начала сохранённого маршрута. Дальний шаг в 125 000 долей соответствует 50 км/ч. На участках с рулением пробег кабины и продвижение вдоль дороги могут различаться.
* `--observe X Y Z` задаёт неподвижного наблюдателя на время ожидания. Вход в физическое управление происходит на расстоянии до 80 м, выход от 250 м. В промежутке сохраняется прежний режим. Без наблюдателя выезд продолжается по дальней модели с плавным возвратом к дороге.
* `--supply FILE.rhto` подключает внешний ассортимент для выдачи следующих заказов при ожидании. Без него водитель завершает начатую перевозку и остаётся доступным в городе. На обычном рейсе `--depot` карьера с гаражом использует копию доски на момент старта. Для воспроизведения через гараж используется начальное состояние доски 42 и нулевой прогресс. Профиль RHTO проверяется по отпечатку. При других параметрах генерации совпадение досок пока не обеспечено.
* `--dispatch DRIVER TOWN` при ожидании позволяет поставить свободного перевозчика на поиск работы в заданном городе. Существующую заявку или груз команда не заменяет. Город задаётся номером 0…10. После расчёта следующая работа выбирается в городе доставки автоматически.

## Короткое воспроизведение на Steam

Для примера нужны внешние таблицы в `$tables`, локальная установка и две ранее сохранённые серии F8. Для другой установки укажите её каталог и `--edition gog`. Формат RHTO и использование собственного F8 описаны в [разделе складов](DEPOTS.md).

```powershell
$work = New-Item -ItemType Directory -Path (Join-Path $env:TEMP ([guid]::NewGuid().ToString()))
$b = 'build/Windows/headless-x64'
$game = '.local/ref0/steam/lab13/game'
$exe = "$b/Release/reht2_delivery.exe"
python research/probe_depots.py --edition steam --goods "$tables/merchandise.txt" --out "$work/stock.rhto"
$garage = @('--garage',"$tables/vd.txt",'--data',$game,'--goods',"$tables/merchandise.txt",'--vehicles',"$tables/evehicles.txt",'--firm','--supply',"$work/stock.rhto")
$start = & $exe @garage --owned 64 --opening-micro 100000000000 --economy 42 --dispatch 18 9 --wait-ticks 1 --company-save "$work/start.rhtc" | ConvertFrom-Json
$driver = $start.firm.haulers[0]
$distance = [int64]$driver.arrival_mm * 1080
$ticks = [int64][Math]::Ceiling($distance / 125000.0)
& $exe @garage --company-load "$work/start.rhtc" --wait-ticks ($ticks-1) --company-save "$work/edge.rhtc"
& $exe @garage --company-load "$work/edge.rhtc" --wait-ticks 1 --company-save "$work/paid.rhtc"
& $exe @garage --company-load "$work/paid.rhtc" --wait-ticks 1
```

В этом контроле перевозчик 18 выбирает ворота 0902. При входе на склад в городе 0 счёт увеличивается один раз. В следующий такт появляется новый билет на погрузку через ворота 0004. Вариант с физическим выездом начинается из того же файла `start.rhtc`.

```powershell
$position = $driver.position
& $exe @garage --company-load "$work/start.rhtc" --wait-ticks 360 --observe @position
```

## Приёмка после нескольких правок

На готовой сборке используйте `--case HAULAGE --tables … --both`. Один проход каталога на редакцию обслуживает все проверяемые пути. Для объединённой приёмки ниже используется обновление целей, точная сверка индекса CTest и все атомарные группы без повторов. В Linux подставьте соответствующий путь к таблицам.

```powershell
python research/quick_coverage.py --build build/Windows/headless-x64 --case HAULAGE --compile --with-atomic --check-index --tables $tables --both --out .local/haulage-x64.json
python research/quick_coverage.py --build build/Windows/headless-x86 --case HAULAGE --compile --with-atomic --check-index --tables $tables --both --out .local/haulage-x86.json
```

```sh
python3 research/quick_coverage.py --build build/Linux/headless --case HAULAGE --compile --with-atomic --check-index --tables "$tables" --both --local-copy --out .local/haulage-linux.json
```

```powershell
python research/quick_coverage.py --merge .local/haulage-x64.json .local/haulage-x86.json .local/haulage-linux.json
python research/quick_coverage.py --audit coverage/evidence/haulage-reht2.json --matrix
```

Проверка уже записанных данных выполняется последней командой. Она требует сохранения расхождения REF-65, пока нет нового подтверждённого измерения.
