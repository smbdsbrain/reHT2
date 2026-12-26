# Волна 0 · Навигация, место и возврат на дорогу

[REF-35](CASES.md) · [Что читается из F8](evidence/navigation-original.md) · [Проверка 718 положений](evidence/navigation-reht2.md) · [Гонка](RACE.md) · [Совместный стенд](POWER.md)

## Запуск

Выполните из корня проекта, указав свой путь к `reht2_delivery` вместо `PROGRAM` и каталог игры вместо `ROOT`. Для расчёта по точкам достаточно карты из пользовательских данных.

```sh
echo "2 348 720.246 5 352 720.246 5" | PROGRAM --route-scan 0900 --data ROOT
PROGRAM --data ROOT --goods MERCHANDISE.txt --offer AUTO_MECCANO 21 --race --auto-rescue --radars --navigation --pilot --hud --trajectory
```

`--route-scan` принимает от 1 до 1024 троек XYZ в метрах после количества. Для запрета комнаты укажите `--close ROOM`. В ответе `navigation-v1` сохраняется порядок точек. В `cost_mm` хранится стоимость пути по сети, в `remaining_mm` оценка до цели с переходом на прямую у склада, в `offset_mm` расстояние от дороги. Поле `direct` показывает переход на прямую. `exit` и `next` указывают выход и следующий узел. У недостижимой точки результат `null`.

В `--race` и `--solo` ключ `--navigation` включает этот расчёт в текущем месте, выдаёт подсказку на каждом ответе `--player` и в сводке. Камера и графический контекст не нужны. Смена полосы не меняет оплачиваемую длину, физический пробег, геометрию выгрузки и правила финиша. Вне сети место временно определяется по прогрессу гонки.

## Автоматические проверки

```sh
ctest --preset headless -L navigation --output-on-failure
python research/test_navigation.py
python research/compare_navigation.py --audit coverage/evidence/navigation-reht2.json --strict --matrix
```

Для Windows используйте соответствующий пресет `headless-x64` или `headless-x86`. Эти проверки обходятся без исходных F8. Для новых замеров сначала получите объединённый `rescue-reht2.json` по [инструкции](POWER.md). Укажите этот же файл в `--joint` для прогона и слияния. По умолчанию выбран вариант из `coverage/evidence`.

```sh
python research/compare_navigation.py --extract --out original-check.json
python research/compare_navigation.py --program PROGRAM --goods MERCHANDISE.txt --strict --out linux.json
python research/compare_navigation.py --merge win64.json win32.json linux.json --out merged.json --strict --matrix
```

Выполните вторую команду на каждой платформе, подставляя имена результата и программы. Стенд перепроверяет архивы `.local/ref0/lab`, данные `lab13`, исходный состав участников, таблицу и отпечаток программы. Оригинальные игры заново не запускаются. В запросе по позам используются только координаты и склад. При полном рейсе передаются только внешние данные и стартовый список. Отдельно проверяются перестановка полос, узел разворота, точка вне карты, неизменность траектории и расчёта доставки. `--strict` относится к обеим сериям Steam. `--matrix` проверяет статусы для обеих редакций и трёх платформ.

## Численность и ранг

В [REF-36](evidence/rank-reht2.md) сравниваются место и размер группы с [отдельными полями игрока](evidence/rank-original.md). После обновления REF-35 выполните проверку по тем же архивам. При использовании другого объединённого отчёта укажите `--navigation FILE` на всех этапах сверки ранга.

```sh
python research/compare_rank.py --extract --out original-rank-check.json
python research/compare_rank.py --program PROGRAM --strict --out linux-rank.json
python research/compare_rank.py --merge win64-rank.json win32-rank.json linux-rank.json --strict --matrix --out merged-rank.json
python research/compare_rank.py --audit coverage/evidence/rank-reht2.json --strict --matrix
```

Для отдельного теста выполните `PROGRAM --rank-scan 0900 --data ROOT`. Сначала передайте количество кадров от 1 до 1024. Для каждого кадра укажите количество финишировавших соперников и число активных, затем XYZ игрока и по одной тройке на каждого активного. Допускается до 12 соперников. Если для какой-либо машины невозможно определить путь, ответ для кадра равен `null`. В остальных случаях возвращается пара из численности с игроком и его места.

```text
3
0 1 348 720 5 352 720 5
0 1 352 720 5 348 720 5
1 0 352 720 5
```

Получатся пары `[2,2]`, `[2,1]` и `[2,2]`. На последнем шаге единственный соперник уже завершил гонку.

## Ограничения

Радиус захвата 12 м, переход к прямому расстоянию в пределах 100 м, удержание места в пределах 12 м по остатку пути и исходная ничья в пользу соперника остаются допущениями. На перекрёстках и у съездов для устойчивости нужен учёт предыдущей дороги. В REF-35 сравнивается оценка пути из известной позиции. Для исправления REF-24 нужен независимый выбор движения соперником. Ключи DSST, показания ранга и координаты следующих F8 запрещено передавать пилоту как команды.

## Привязка кабины и поездка соперника по своей дороге

Для [REF-37](evidence/rejoin-original.md) можно задать одну и ту же точку с разным курсом. Единицы XYZ — метры, угол в радианах от оси X к Y. Формат `rejoin-v1` возвращает оценку пути, точку привязки и длину поездки. Для недоступной дороги возвращается `null`.

```sh
echo "2 373 720 5 -0.56 373 720 5 1.570796327" | PROGRAM --rejoin-scan 0900 --data ROOT
PROGRAM --data ROOT --goods MERCHANDISE.txt --offer AUTO_MECCANO 21 --race --entrant-pose 22 1 373.2505187988281 720.2460327148438 5.07489538192749 -0.5589356600769464 --pilot --auto-rescue --radars
```

`--entrant-pose` задаёт слот TECH, первый такт, XYZ и курс кабины. Включает `--navigation`. Разрешено смешивать такие старты с `--entrant`. Машина начинает с нулевой скоростью от найденной проекции. В `reentry` сохраняются исходные измерения дороги. В `travel_m` выводится пробег от старта, в `joined` такт завершения слияния или ноль. `progress_m` отсчитывается по разнице остатка своей дороги и длины основного маршрута. Машина с более длинным возвратом может начать с отрицательного значения.

Для [REF-38](evidence/rejoin-reht2.md) стенд заново читает локальные сохранения, выбирает начальную позу в каждой редакции, проезжает до склада и проверяет повтор по клавишам. После него сравнивает дорожные позиции при одинаковом остатке. В исходном рейсе REF-24 не используйте `--entrant-pose` с промежуточными данными. У этого рейса свои условия старта.

```sh
python research/compare_rejoin.py --extract --out rejoin-check.json
python research/compare_rejoin.py --program PROGRAM --goods MERCHANDISE.txt --strict --out linux.json
python research/compare_rejoin.py --merge win64.json win32.json linux.json --out rejoin.json --strict
python research/compare_rejoin.py --audit coverage/evidence/rejoin-reht2.json --strict --matrix
python research/test_rejoin.py
```

Повторите измерение для каждого исполняемого файла с отдельным именем сводки. Для проверки журнала нужен REF-36 с теми же тремя сборками. Последние две команды работают без исходных сохранений. `--strict` оценивает Steam, отдельные результаты GOG сохраняются при слиянии.

## Ближнее движение

[В REF-39](evidence/activity-original.md) расстояние измеряется по трём координатам от кабины игрока до дороги соперника. Для проверки логики переключений достаточно `reht2_delivery`. Введите число измерений от 1 до 4096, далее пары из номера участника от 1 до 12 и расстояния в миллиметрах.

```sh
echo "6 1 80000 2 81000 1 249999 1 250000 2 0 1 80001" | PROGRAM --activity-scan
```

Ответ `[1,0,1,0,1,0]` показывает, как две машины могут иметь разные состояния на одном расстоянии. В гонке хранится отдельная история на каждого участника. При 120 Гц водитель в ближнем режиме смотрит на 5 м плюс 0,55 с пути вперёд. Выбрав руль, он едет в свободных координатах. Разрешение столкновений предшествует проекции на дорогу. При расхождении с игроком кабина возвращается к целевой полосе постепенно, с поправкой поперечного смещения до 15% пройденного пути на шаг. Неподвижная машина остаётся на месте.

В [REF-40](evidence/activity-reht2.md) стенд проходит весь рейс с теми же условиями, что и REF-34. В полях `race.rivals` выводятся признаки `local` и `aligning`, длительность `local_ticks`, счётчики `activations` и `handoffs`, такт `last_switch`, общий и ближний пробег `driven_mm` и `local_mm`. В итоговом `race.switches` номера машин считаются с единицы в порядке старта в списке. Расстояние `null` обозначает уход игрока после оплаты. Текущее состояние кабины доступно через `--player`.

```sh
ctest --preset headless -L motion --output-on-failure
python research/probe_activity.py --audit coverage/evidence/activity-original.json
python research/probe_rival_use.py --audit coverage/evidence/rival-use-original.json
python research/compare_activity.py --program PROGRAM --goods MERCHANDISE.txt --out linux.json
python research/compare_activity.py --merge win64.json win32.json linux.json --out activity.json
python research/compare_activity.py --audit coverage/evidence/activity-reht2.json --matrix
python research/compare_activity.py --audit coverage/evidence/activity-reht2.json --strict
python research/test_activity.py
```

Для повторного измерения нужны три отдельные программы, таблица товаров и локальный архив. При `--matrix` обновите [общий отчёт](POWER.md) тех же программ или передайте его через `--joint`. В текущем измерении строгая проверка возвращает код 2. Сравнение по истории расстояний проходит на Steam. Расхождение в полном заезде видно при любом исходе этой короткой проверки.

Для проверки темпа перед развязкой сначала соберите `activity-reht2.json`. Затем выполните измерения на тех же трёх программах, меняя имя выходного файла. Этот опыт охватывает исходную гонку и два варианта потока, отдельно по каждой серии и редакции.

```sh
python research/probe_pace.py --program PROGRAM --goods MERCHANDISE.txt --out pace-linux.json
python research/probe_pace.py --merge pace-win64.json pace-win32.json pace-linux.json --out pace.json
python research/probe_pace.py --audit coverage/evidence/pace-reht2.json
```
