# От выбора соперника до следующего контракта

[Оригиналы](evidence/streak-original.md) · [Результаты](evidence/streak-reht2.md) · [Стенд](../research/probe_streak.py) · [Быстрые тесты](ATOMIC.md)

## После изменения кода

```powershell
python research/quick_coverage.py --dev --case STREAK
python research/quick_coverage.py --build build/Windows/atomic-ninja --case STREAK
```

Первая команда обновляет изменённые цели. Вторая повторяет 80 проверок в одном процессе без сборки и без игровых файлов. Для диагностики одного случая используйте, например, `build/Windows/atomic-ninja/tests/test_streak.exe ring_next`. При правке поведения в пути можно добавить `--case RACE`. Общие тесты выполняются один раз. На стыке нескольких систем `--dev --case CAREER` запускает 1 038 условий от складов и старта до рынка и компании.

Группа охватывает RIVAL-08…09, ORDER-30, OIL-07, HIRE-21…22, HUD-25, RING-17, SAVE-15 и FIRM-09. Проверки оригиналов REF-45…47 требуют внешних материалов. Успех атомарных тестов сам по себе статусы не меняет.

## Что изменилось в игре

При наличии компании или стоянок применяется [список перевозчиков](FIRM.md) с отдельным номером участника. Два человека на одном варианте допустимы. Следующий абзац описывает подбор вне этого режима.

Для `--race --vehicles` передайте путь к evehicles.txt. Подбор сохраняет личность водителя при совпадении модели. Если известен вариант владельца, он исключён. Без каталога сохранён резервный способ выбора по разным шасси. Тягач игрока может участвовать в перевозке сухого груза. Заказ с флагом 4 выполняется в одиночку даже при включённом подборе.

Пример для [подготовленного склада](DEPOTS.md) и переменных `$game`, `$goods`, `$tables`, `$stock`. Обе команды заканчиваются добровольным отказом с кодом 3.

```powershell
$exe = 'build/Windows/headless-x64/Release/reht2_delivery.exe'
$base = @('--data',$game,'--goods',$goods,'--vehicles',"$tables/evehicles.txt",'--depot',$stock,'26','--seed','1','--player','--race','--navigation','--hud')
'Num+','T','T','120 Up Centre','Num-' | & $exe @base --from 0401 --trailer 39
'Num+','T','T','120 Up Centre','Num-' | & $exe @base --from 1201 --trailer 41
```

[Компания](COMPANY.md) ведёт общую серию побед в доставках с соперниками и на [кольце](RING.md). За первые две победы игрок получает по лицензии, за третью…седьмую по две, с восьмой по три. Поражение и одиночная доставка сбрасывают счётчик. Ранее выданные лицензии остаются до расходования или истечения срока. Срок для одной награды общий. Денежная премия первого возможна и в одиночку.

## Один раз после серии изменений

Для проверки нужны две подготовленные установки в `.local/ref0/{steam,gog}/lab13/game` и внешний каталог таблиц `$tables` с merchandise.txt и evehicles.txt. Из оригиналов читаются данные и проверочные участки файлов. Окно и запуск игры не нужны. В Linux под WSL используйте свой путь к таблицам.

```powershell
python research/quick_coverage.py --build build/Windows/headless-x64 --case STREAK --tables $tables --compile --both --out .local/streak-x64.json
python research/quick_coverage.py --build build/Windows/headless-x86 --case STREAK --tables $tables --compile --both --out .local/streak-x86.json
```

```sh
python3 research/quick_coverage.py --build build/Linux/headless --case STREAK --tables "$tables" --compile --both --local-copy --out .local/streak-linux.json
```

```powershell
python research/quick_coverage.py --merge .local/streak-x64.json .local/streak-x86.json .local/streak-linux.json
python research/quick_coverage.py --audit coverage/evidence/streak-reht2.json --matrix
```

Для проверки готового отчёта достаточно последней команды. Дальнейшая сверка нужна для списка реально свободных машин, времени старта, движения на полном маршруте, последовательности случайных чисел и карьеры отдельных соперников.
