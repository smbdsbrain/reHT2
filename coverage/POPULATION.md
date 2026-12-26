# Автопарк в работающей карьере

[Матрица](README.md) · [Наблюдения](evidence/population-original.md) · [Приёмка](evidence/population-reht2.md) · [Рейсы](HAULAGE.md) · [Сцепка](HITCH.md)

Новый интерактивный мир запускает перевозчиков сразу. Для управляемого сценария у `reht2_trip` есть `--population`. Записанная карьера или журнал восстанавливает режим из начального RHTC. Сценарии без окна и захваты без флага сохраняют прежнюю изолированную постановку.

## Как увидеть результат

Для PowerShell нужны переменные `$game`, `$tables` и `$stock` с путями к собственной установке, открытым таблицам и списку поставок RHTO этой редакции. Подготовка RHTO описана в [методике складов](DEPOTS.md). Игра и таблицы остаются внешними.

```powershell
$trip = 'build/Windows/atomic-ninja/reht2_trip.exe'
$world = @('--data',$game,'--tables',$tables,'--supply',$stock,'--headless','--lite','--mute','--quality',2,'--world','--career','0104','--population','--seed',38,'--vehicle',21,'--free','--visual-report')
$d = & $trip @world --variant 64 --ticks 7 --run-save .local/first.rhtk | ConvertFrom-Json
$d.population.drivers | Where-Object { $_.code -gt 0 } | Format-Table id,variant,trailer,code,cargo,target,cash
& $trip @world --ticks 6 --run-load .local/first.rhtk
& $trip @world --stand 234 --business 1 hire --ticks 7
& $trip @world --stand 158 --cash 200000 --business 1 buy --business 3 buy --ticks 7
```

В `population.drivers` номер перевозчика отделён от строки EVehicles, цвета, номера прицепа, текущего узла стоянки и работодателя. У продавца нет счёта водителя. Положение, срок и пройденный путь доступны по тому же номеру в `career.workers`. Массив `population.visible` показывает загруженные в сцену элементы, их окраску, количество треугольников и текущий уровень детализации. `visual.slots` даёт непосредственные индексы материалов игрока.

## Порядок событий

1. `Employment::launch` создаёт расписание после создания рынка и компаний. Участники с истекающим объявлением ждут. Заказ игрока резервирует гонщиков до назначения накладных первого такта. В свободном старте остаётся небольшой резерв подходящих машин для следующего груза.
2. `FreightDesk` определяет кузов, грузоподъёмность и объём состава, исключает занятые билеты и ворота под игроком. Цистерны берут только топливо. Для станции используется расстояние от нефтебазы до колонки. После прибытия следующий терминал выбирается заново, порожний перегон от АЗС ещё не моделируется.
3. Расходы зависят от пройденного пути. В ближней зоне общая проверка контактов учитывает массу полуприцепа и товара. У фоновой машины пока одна область контакта. По умолчанию полуприцеп выровнен по тягачу, после передачи сотруднику сохраняется физический шарнир. У игрока используется шарнир `Train`. Отцепка оставляет груз в полуприцепе. [Обмен с сотрудником](RELAY.md) передаёт назначенный состав вместе с накладной.
4. На границах 30 с проверяются вакансии и доступные водители. Освободившийся кандидат не занимает своё место в ту же проверку. Места продавцов пополняются по классу. Заказанное авто остаётся на выделенном узле. Уход работника из действующего договора и покупка автомобиля компьютером остаются отдельными гипотезами HIRE-16 и DEAL-19.
5. RHTC v15 добавляет восемь байт к телу прежней версии. Это номер внутреннего формата и зерно мира. Подбор сцепки воспроизводится в порядке внешнего каталога. Сохраняются существующие секции перевозок, рынка, счетов, повреждений и сделок. В RHTK хранится исходный RHTC, поэтому при повторе расписание не создаётся заново.

## Проверки

```powershell
python research/quick_coverage.py --dev --case POPULATION
python research/quick_coverage.py --build build/Windows/atomic-ninja --case POPULATION --case HITCH --case OIL
```

После серии правок используйте по одной приёмке на каждое дерево сборки. На WSL добавьте `--local-copy`. Для готовых программ опустите `--compile`.

```powershell
python research/quick_coverage.py --build build/Windows/atomic-ninja --case POPULATION --compile --with-atomic --check-index --both --tables $tables --out-dir .local/population-final
python research/quick_coverage.py --merge .local/population-final/population-win64.json .local/population-final/population-win32.json .local/population-final/population-linux64.json
python research/quick_coverage.py --audit coverage/evidence/population-reht2.json --matrix
```

## Одни файлы на трёх целях

[Проверка переноса](../research/population_transfer.py) создаёт в `.local` снимок RHTC и журнал RHTK на седьмом такте, а также цельную запись тринадцати тактов. Остальные программы читают эти же файлы. Сначала соберите общий отчёт по командам выше. После смены исполняемого файла нужно обновлять только связанную серию. Подпись её отчёта задаёт отдельный подкаталог для каждого набора файлов.

```powershell
python research/population_transfer.py --tables $tables --program build/Windows/atomic-ninja/reht2_trip.exe --create
python research/population_transfer.py --tables $tables --program build/Windows/headless-x86/Release/reht2_trip.exe
```

```sh
python3 research/population_transfer.py --tables "$tables" --program build/Linux/headless/reht2_trip
python3 research/population_transfer.py --merge
python3 research/population_transfer.py
```

## Повторное чтение данных

Для повторения сверки оригинала требуются локальные архивы F8 `wave14route` и `ai02`. Сохранённый отчёт проверяется без установок. Отдельная проверка отрисовки использует GLES2 в скрытом окне и удаляет временные кадры после измерений.

```powershell
python research/population_pixels.py --program build/Windows/gles-x64/Release/reht2_trip.exe --tables $tables
python research/population_pixels.py --program build/Windows/gles-x86/Release/reht2_trip.exe --tables $tables
```

```sh
LIBGL_ALWAYS_SOFTWARE=1 SDL_VIDEODRIVER=offscreen python3 research/population_pixels.py --program build/Linux/gles/reht2_trip --tables "$tables"
python3 research/population_pixels.py --merge .local/population-pixels-win64.json .local/population-pixels-win32.json .local/population-pixels-linux64.json
python3 research/population_pixels.py
```
