# Доля рынка, наём и победитель

[Матрица](README.md) · [Наблюдения](evidence/firm-original.md) · [Результаты](evidence/firm-reht2.md) · [Стенд](../research/probe_firm.py) · [Тесты](../tests/firm.cpp) · [Быстрые команды](ATOMIC.md)

## Цикл разработки

```powershell
python research/quick_coverage.py --dev --case FIRM
python research/quick_coverage.py --build build/Windows/atomic-ninja --case FIRM
python research/quick_coverage.py --dev --case CAREER
```

Первая команда подхватывает изменения C++ и выполняет 93 условия в одном процессе. Вторая повторяет их на готовой сборке. Третья полезна, когда меняются выдача лицензий, приёмка, занятость, гараж или сохранение. В ней 1 038 условий от первого заказа до победы. Достаточно одной команды по области правки. Для точечного повтора доступен, например, `build/Windows/atomic-ninja/tests/test_firm.exe rank_exact`.

## Правила и команды

* Перевозчик имеет собственный номер, вариант машины и при необходимости счёт сотрудника. Номер из `race.rivals[].carrier` определяет место в списке перевозчиков. Для `--dismiss` используется `firm.staff[].driver`. Номера у одного и того же человека могут различаться.
* При наличии гаража `--firm` выдаёт в JSON участников, логотип, грузоподъёмность, доли и штат. Для первой машины и каждого сотрудника в массу фирмы входит грузоподъёмность основной машины из TECH. Сотрудник покидает список независимых лидеров. Прицеп, стоимость, деньги и количество товара в знаменатель не добавляются. При отсутствии гаража доступны данные о счетах и работниках.
* Расчёт `--hire-here auto` и `--hire 72 auto` использует долю игрока **до сделки**. Аванс за 10 км равен `10 × цена × (1 + 4 × доля) / 1024` с округлением в конце до миллионных. Для отдельных опытов остаётся числовая ставка. В [текущем профиле](ECONOMY.md) при автоматическом найме меняется расход остатка и стоимость продления. В явно заданных числовых договорах ставка фиксирована.
* При обычном расторжении компания возвращает вложения в пределах остатка работника. При отрицательном остатке фирма принимает недостачу. Если актив списан, возврата нет. Последний уход освобождает логотип. Потраченная лицензия не возвращается. Повторное увольнение не меняет счёт.
* Для `--race --vehicles` с загруженной компанией или стоянками действуют ограничения состава. Водители, занятые работой или ожидающие найма, исключены. В первом проходе исключён персонал игрока, во втором свободный работник может попасть в гонку. Без состояния компании и стоянок остаётся [подбор по вариантам](STREAK.md).
* Условие победы проверяется в граммах без округления процентов. `100 × масса фирмы >= 51 × общая масса`. После первой победы RHTC v9 дополняет запись с гаражом номером внутренней версии и идентификатором победителя. Если есть данные [экономики](ECONOMY.md), используется RHTC v10, с [активными перевозками](HAULAGE.md) — v11. В нём для победителя предусмотрено отдельное поле, до победы оно равно нулю. Старые сохранения читаются, вложенность v9…11 запрещена. После загрузки награда повторно не выдаётся.

## Короткий пример через CLI

Нужны пользовательская установка `$game` и каталог расшифрованных таблиц `$tables` с `merchandise.txt`, `evehicles.txt` и `vd.txt`. Для примера используется локальная копия Steam. Имена снимков ниже служат рабочими файлами теста. Первая команда создаёт новую папку. Тестовый исполняемый файл зарабатывает лицензию на коротком рейсе. Дальше используется обычный CLI. Координаты относятся к начальному состоянию с зерном 42.

```powershell
$work = New-Item -ItemType Directory -Path (Join-Path $env:TEMP ([guid]::NewGuid().ToString()))
$build = 'build/Windows/headless-x64'
$game = '.local/ref0/steam/lab13/game'
$exe = "$build/Release/reht2_delivery.exe"
$garage = @('--garage',"$tables/vd.txt",'--data',$game,'--goods',"$tables/merchandise.txt",'--vehicles',"$tables/evehicles.txt",'--firm')
& "$build/tests/Release/test_firm.exe" --fleet $game "$tables/merchandise.txt" "$tables/evehicles.txt" "$work/paid.rhtc" | Out-Null
& $exe @garage --company-load "$work/paid.rhtc" --near 315 -610 75 --hire-here auto --company-save "$work/hired.rhtc"
& $exe @garage --company-load "$work/hired.rhtc" --dismiss 2 --company-save "$work/after.rhtc"
& $exe @garage --company-load "$work/after.rhtc" --dismiss 2
```

Ожидаются `hired`, `dismissed` и `not_employee`. Если нужны только проверки, достаточно команды ниже. Стенд самостоятельно находит место нужной машины, проверяет списание и возврат, проводит короткий старт со стоянками и удаляет временные файлы.

## Приёмка после пакета

На каждой цели `--with-atomic` объединяет сборку CLI и всех тестов и выполняет их один раз. В отчёт попадают только 93 случая FIRM и относящиеся к ним короткие внешние сценарии. Для приёмки нужны обе установки в `.local/ref0/{steam,gog}/lab13/game` и четыре цепочки сохранений из `.local/ref0/lab`, описанные в [наблюдениях](evidence/firm-original.md). При неизменных регистрациях CTest отдельный `--check-index` можно опустить.

```powershell
python research/quick_coverage.py --build build/Windows/headless-x64 --case FIRM --compile --with-atomic --tables $tables --both --out .local/firm-x64.json
python research/quick_coverage.py --build build/Windows/headless-x86 --case FIRM --compile --with-atomic --tables $tables --both --out .local/firm-x86.json
```

```sh
python3 research/quick_coverage.py --build build/Linux/headless --case FIRM --compile --with-atomic --tables "$tables" --both --local-copy --out .local/firm-linux.json
```

```powershell
python research/quick_coverage.py --merge .local/firm-x64.json .local/firm-x86.json .local/firm-linux.json
python research/quick_coverage.py --audit coverage/evidence/firm-reht2.json --matrix
```

При проверке сохранённого отчёта достаточно последней команды. Для первого прогона на одной редакции исключите `--both` и `--out`. Реальные многодневные решения других компаний, точный ход часов в мире и графические F2/F4 остаются самостоятельными задачами.
