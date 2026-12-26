# Договоры, долг и экономика соперников

[Наблюдения](evidence/economy-original.md) · [Результаты](evidence/economy-reht2.md) · [Матрица](README.md) · [Фирма](FIRM.md) · [Стенд](../research/probe_economy.py)

## При изменении кода

```powershell
python research/quick_coverage.py --dev --case ECONOMY
python research/quick_coverage.py --build build/Windows/atomic-ninja --case ECONOMY
python research/quick_coverage.py --dev --case CAREER
```

Выбирайте одну подходящую команду. Первая обновляет изменённые зависимости и выполняет 135 проверок в одном процессе. Вторая повторяет их на готовой сборке. Третья охватывает 1 038 условий при изменении общих структур гонки, найма и расчёта. Для диагностики одного случая запустите, например, `build/Windows/atomic-ninja/tests/test_economy.exe run_chase`.

## Что доступно без окна

* При `--hire-here auto` и `--hire 72 auto` счёт сотрудника содержит предоплату за 10 км по ставке до сделки. Расход аванса зависит от текущей доли игрока. При нулевом остатке новый платёж ещё не требуется. Для старых договоров и опытов с явным числовым авансом сохранён фиксированный режим.
* В `--firm` список `staff` показывает условия последней выплаты. Для индексируемого договора `payroll` содержит номер счёта, текущую ставку за 10 км в миллионных, точный остаток и оплаченный пробег в мм по этой ставке. Единица остатка равна одной миллионной денежной единицы, делённой на 10 000 000. Нельзя округлять остаток до целого километра или вычитать пробег дважды.
* В гонке с загруженным гаражом и участниками по номеру перевозчика счёт соперников обновляется при приёмке рейса. Начать учёт до гонки можно однократно через `--economy SEED`. Для водителей ИИ заданы исходные 40 000. В `firm.rivals` поля идут в порядке номера перевозчика, варианта, работодателя, логотипа, баланса в миллионных, количества лицензий и серии побед. Для проверки договора сотрудника игрока используйте номер из `firm.staff`.
* `--wait-ticks N` переводит часы между рейсами. Обрабатываются сроки долга, истечение лицензий и решения о найме. На такте, указанном в `debt_due` или `next_hire`, можно выполнить действие до наступления более позднего времени. Для проверки пограничных моментов достаточно повторно открыть снимок и пройти один такт. [Фоновые рейсы](HAULAGE.md) продолжаются при ожидании. Для выбора новых заявок укажите `--supply`.
* Если в момент проверки баланс остался отрицательным, часы ожидания останавливаются на первом такте поражения. В JSON появляются `bankrupt` и событие 12. При открытии сохранения банкротство сохраняется, событие повторно не посылается. Просмотр счёта доступен. Доступ к новому заказу с отрицательным балансом по-прежнему ограничен.
* RHTC v10 хранит календарь проверок, оплаченные остатки и при наличии данные конкурентов. Для фоновых рейсов добавлен RHTC v11. Файлы v1…10 продолжают читаться. Для старого снимка с долгом первый срок восстанавливается от сохранённых часов с полным интервалом 8 с.

## Короткое воспроизведение

Для команд нужны `$tables` с внешними `merchandise.txt`, `evehicles.txt` и `vd.txt` и локальная установка `$game`. Подготовка создаёт в новой временной папке снимки перед наймом соперником и после контролируемого дебета. Долг назначается в тесте после короткого рейса сотрудника. Дальше используется CLI без правки файлов.

```powershell
$work = New-Item -ItemType Directory -Path (Join-Path $env:TEMP ([guid]::NewGuid().ToString()))
$b = 'build/Windows/headless-x64'
$game = '.local/ref0/steam/lab13/game'
$exe = "$b/Release/reht2_delivery.exe"
$garage = @('--garage',"$tables/vd.txt",'--data',$game,'--goods',"$tables/merchandise.txt",'--vehicles',"$tables/evehicles.txt",'--firm')
'' | & "$b/tests/Release/test_economy.exe" --fleet $game "$tables/merchandise.txt" "$tables/evehicles.txt" "$work" | Out-Null
& $exe @garage --company-load "$work/race.rhtc" --wait-ticks 949 --company-save "$work/due.rhtc"
& $exe @garage --company-load "$work/due.rhtc" --wait-ticks 1
& $exe @garage --company-load "$work/debt.rhtc" --wait-ticks 960 --company-save "$work/edge.rhtc"
& $exe @garage --company-load "$work/edge.rhtc" --wait-ticks 1
& $exe @garage --company-load "$work/edge.rhtc" --dismiss 2 --company-save "$work/repaid.rhtc"
& $exe @garage --company-load "$work/repaid.rhtc" --wait-ticks 1
```

Нужны два разных результата из одного `edge.rhtc`. Без увольнения на такте 6 231 фирма банкрот. После возврата 32 000 на такте 6 230 она остаётся активной с нулевым балансом.

## Приёмка серии изменений

В дополнение к таблицам нужны локальные установки `.local/ref0/{steam,gog}/lab13/game` и цепочки `.local/ref0/lab/{редакция}-{серия}`. Команды запускают один объединённый пакет на платформу. При готовой сборке опустите `--compile`. При неизменных регистрациях CTest опустите `--check-index`.

```powershell
python research/quick_coverage.py --build build/Windows/headless-x64 --case ECONOMY --compile --with-atomic --check-index --tables $tables --both --out .local/economy-x64.json
python research/quick_coverage.py --build build/Windows/headless-x86 --case ECONOMY --compile --with-atomic --check-index --tables $tables --both --out .local/economy-x86.json
```

```sh
python3 research/quick_coverage.py --build build/Linux/headless --case ECONOMY --compile --with-atomic --check-index --tables "$tables" --both --local-copy --out .local/economy-linux.json
```

```powershell
python research/quick_coverage.py --merge .local/economy-x64.json .local/economy-x86.json .local/economy-linux.json
python research/quick_coverage.py --audit coverage/evidence/economy-reht2.json --matrix
```

Для повторной проверки сохранённой серии достаточно последней команды. Сверка принимает зарегистрированное расхождение REF-59 только с прежними числами. Зелёный результат проверки отчёта сохраняет статус `different` в матрице.
