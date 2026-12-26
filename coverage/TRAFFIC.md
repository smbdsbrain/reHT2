# Дорожное движение на маршруте

[TRAFFIC-01…13](CASES.md#traffic) · [Наблюдения](evidence/traffic-original.md) · [Прогон](evidence/traffic-reht2.md) · [Гонка](RACE.md)

В `--race` и `--solo` можно включить встречное и попутное движение на сети дорог WAY. Для этого нужны обычная установка и две таблицы пользователя. Исполняемый файл оригинала для поездки не нужен. `PROGRAM` означает собранный `reht2_delivery`. Замените `ROOT` и `TABLES` своими путями.

```sh
PROGRAM --data ROOT --goods TABLES/merchandise.txt --vehicles TABLES/evehicles.txt --offer AUTO_MECCANO 21 --race --traffic --pilot --auto-rescue --radars
```

`--density N` ограничивает число активных машин. По умолчанию 12, допустимо от 0 до 14. При нуле остаются соперники в `--race` и водители найма при включённом `--parking`. В `--player` на каждом опросе есть `race.traffic.active`. Строка `traffic-way-v3` состоит из 15 целых чисел.

| Позиции с единицы | Содержание |
|---|---|
| 1…3 | Номер появления, вариант EVEHICLES и слот TECH |
| 4…6 | Собственный пробег в мм, скорость в мм/с, знак направления относительно игрока при появлении |
| 7…9 | Номер цели RNOD, номер RSEG среди открытых участков, знак движения по текущему RSEG |
| 10…12 | Расстояние от начала RSEG в мм, признак общего с игроком отрезка в любом направлении и число посещений комнат с учётом первой |
| 13…15 | Физические координаты кабины X, Y, Z в мм |

В `race.traffic` есть счётчики создания, удаления, встречного движения, максимума, распределения классов и тактов следования, торможения, уступания и остановки. `departures` и `joins` считают смену дороги относительно пути игрока, `links` переходы между отрезками, `renewed` смены цели, `max_rooms` максимум комнат за жизнь машины. `contacts` объединяет последовательные касания двух машин потока или машины с ограждениями в эпизоды, `contact_ticks` считает каждое такое касание за такт. Удары игрока остаются в `race.contacts`. Вложение `traffic` на верхнем уровне пусто в этом режиме.

В `race.traffic.passes` одна запись на начатый манёвр. Поля по порядку — номер появления машины, номер обгоняемого, фаза, сигнал, смещение от обычной полосы в мм и флаг отмены. Фазы 1…5 означают предупреждение влево, выезд, движение рядом, предупреждение вправо и возврат. Сигнал +1 означает влево, −1 вправо, 0 выключен. Счётчик `pass_started` равен сумме `pass_completed`, `pass_cancelled` и числа текущих манёвров. При удалении машины из потока незавершённый манёвр учитывается как отменённый. `pass_blocked` считает отказы до сигнала. В `pass_rejected` указаны семь причин по порядку — нехватка длины или времени, ограничение дороги, перекрёсток, изгиб или перелом уклона, скорость, ограждение, занятый зазор.

Для прежних проверок с рацией и гонкой оставлен отдельный контроль с тремя машинами без `--traffic`. Флаг `--lead-speed 9001` меняет только скорость первой из них. Допустимо 1000…40000 мм/с. Контроль с нулевой плотностью в новом режиме и старый контроль различаются также выбором полосы соперников и пилота.

## Светофоры

Добавьте `--signals` к команде выше. Для отдельной начальной фазы можно указать `--signal-offset 900`. Допустимы 0…3599 тактов частотой 120 Гц. Без явного сдвига используется остаток от деления начального `--world-tick` на длину цикла или ноль. Сдвиг сам по себе не меняет стартовый состав.

В `race.traffic.signals` выводятся число комнат с событиями, начальный сдвиг, фаза и два кадра. Объекты `player`, `rivals` и `traffic` содержат число остановок у запрещающей линии в пределах 15 м при скорости ниже 0,1 м/с, суммарные такты ожидания, трогания при разрешении, пересечения и запрещённые пересечения. Управление в `--player` остаётся ручным. [Стенд](evidence/signals-reht2.md) повторяет клавиши, выбранные пилотом. Светофор пока не выводится в графике.

Для одиночной пробы подайте в `PROGRAM --signal-scan --data ROOT` число строк от 1 до 65 536, затем комнату, X, Y, Z в метрах, курс в радианах и такт. Например, `1 room_ap_048 -2980 -4650 0 0 600` даёт запись `[2,0,3,20,20000,20000,0]`. После фазы и двух кадров идут код направления, расстояния до ветви события и до плоскости действия в мм, затем разрешение. При отсутствии подхода возвращаются только первые три числа. Различие двух расстояний описано в [измерениях владельца](evidence/signals-original.md).

## Выезд со стоянки

[TRAFFIC-08](evidence/parking-reht2.md) включается флагом `--parking` вместе с `--traffic`. Для отдельной поездки можно задать начальный такт `--world-tick` и начальное состояние генератора `--seed`. Смещение меняет часы на старте, без симуляции прошлых поездок. Для сохранения между рейсами откройте гараж. Замените `SAVE` новым путём за пределами каталога данных.

```sh
PROGRAM --garage TABLES/vd.txt --data ROOT --goods TABLES/merchandise.txt --vehicles TABLES/evehicles.txt --owned 63 --opening-micro 100000000000 --populate 42 --company-save SAVE
PROGRAM --data ROOT --goods TABLES/merchandise.txt --vehicles TABLES/evehicles.txt --offer AUTO_MECCANO 21 --race --traffic --signals --parking --company-load SAVE --company-save SAVE --pilot
```

Повторите вторую команду ещё дважды. При этих начальных данных в гараже остаются 12, 2 и 1 место найма. Уехавшие водители в новом рейсе не появляются повторно. В `race.traffic.parking` строка содержит RNOD места, вариант машины, абсолютный срок найма, состояние, RNOD выбранного склада или `null`, абсолютный такт освобождения или 0, число тактов блокировки, путь и XYZ оси дороги в мм. Скорость фонового водителя при свободном выезде вдали от игрока 50 км/ч. Рядом с игроком машина разгоняется с места.

Для короткой проверки `--parking-scan --data ROOT --vehicles TABLES/evehicles.txt` читает стартовый такт, число участников (1…12) и число срезов (1…512), затем по тройке «RNOD места, вариант, срок найма» и возрастающие такты. Укажите все времена в тактах мира с частотой 120 Гц. Длительность до двух часов. Пример для проверки границ переходов в четырёх срезах без движения игрока и соседнего потока.

```text
0 1 4
333 76 100
0 100 2499 2500
```

Последовательность состояний `offer`, `preparing`, `preparing`, `driving`. Удержание места при блокировке проверяют `ctest --preset headless -L parking` и [тесты](../tests/departure.cpp). У оригинала в [сохранениях](evidence/parking-original.md) есть свободный выезд, встреча с препятствием на выезде не зафиксирована.

## Алгоритм

1. [Построитель пути](../src/assets/itinerary.cpp) нумерует RSEG по открытым комнатам и RNOD по всем комнатам, в том числе закрытым. Для каждой цели RNOD с флагом 2 запускается обратный поиск Дейкстры. На исходной карте 2 259 участков и семь целей. Штраф класса дороги влияет на выбор пути, пробег считается по геометрии. Для трафика запреты направления обязательны. Стыки соседних комнат продолжают путь. Ограждения читаются со всей сети, всего 22 786 отрезков. В режиме барьеров [чтение B3D](../src/formats/b3d.cpp) пропускает по размеру служебные данные узлов 29 и 34 и проверяет границы файла.
2. У каждого варианта собственные TECH, масса и роль. Легковой требует `dumb`, грузовик или тягач требуют `trucker`. Полиция, мафия и полуприцепы как отдельные водители исключены. У тягача без грузовой платформы при столкновении используется габарит грузовика. Выбор класса 65/12/23 процентов округлён по срезам, доля созданных машин и доля одновременно наблюдаемых различаются.
3. [Генератор](../src/sim/traffic.cpp) выделяет до трёх машин при появлении игрока, затем пробует добавить одну каждые пять секунд. Участки в кольце 160…320 м выбираются с весом по длине, ширине и классу дороги. Для одностороннего отрезка вероятность допуска уменьшена вдвое. На машину даётся восемь попыток. Кабина должна находиться не ближе 160 м к игроку и 28 м к другим участникам. Машина покидает поток на расстоянии свыше 700 м или через 72 с без сближения до 100 м. После оплаты движение продолжается без пополнения.
4. [Путь автомобиля](../src/sim/traffic_path.cpp) начинается на выбранном участке. Начальное направление выбирается по стоимости до цели с учётом двух концов участка. Машина едет по правой стороне. Окно пути до 600 м обновляется на той же сетке через 2,5 м, повороты и разрывы ширины сглажены. Перед поворотом ограничение скорости учитывает будущий тормозной путь. За 28 м до узла ищется продолжение без немедленного разворота. Цель в журнале меняется при фактическом переходе. В тупике машина завершает путь и освобождает слот.
5. Водители принимают решения по прежним позициям. Для попутчиков на одном пути вычисляется расстояние до 95 м вперёд через границы отрезков. Учитывается внезапная остановка игрока при помощи на дороге. На пересечениях каждые 100 мс сопоставляются будущие полосы двух машин, высота, время подхода и возможность остановки. Учитывается выезд с примыкания и помеха справа. При малом угле запас до пересечения увеличивается. Пилот отдельно проверяет встречную полосу при левом повороте. На каждом такте [гонка](../src/sim/race.cpp) разрешает физические контакты. Радиостанция различает владельцев одного слота по номеру появления.
6. Отступ по умолчанию равен половине ширины WAY за вычетом 1,5 м, в пределах от нуля до 9 м. Узкий односторонний проезд проходит по оси. На внутренней стороне крутого поворота отступ уменьшается, чтобы полоса не заворачивала назад. При слиянии видимость общего узла и время подхода позволяют пропустить первую машину, даже когда траектории идут почти параллельно. Если есть реальная точка пересечения перед въездом, остановка рассчитывается по ней.
7. [Обгон](../src/sim/traffic_pass.cpp) доступен водителям потока, когда свободный ход быстрее лидера хотя бы на 3 м/с и расстояние до него 11…40 м. Сначала прогнозируется продольное движение с шагом 0,2 с на срок до 20 с и дальность до 400 м. По всему манёвру проверяются дорога, повороты, поперечные препятствия и зазор до других участников. На предупреждение отводится 0,5 с. Смещение на 4 м занимает от трёх секунд. Перед возвратом проверяется запас в 15 м и прогноз сближения. Исчезновение лидера или новая угроза до опережения отменяют попытку. На каждом такте положение и угол кабины участвуют в общей проверке столкновений.
8. При выезде грузовика под углом водитель потока проверяет положение кабины и её заднюю часть на прогнозируемом пути. Перед слиянием двух дорог дополнительно измеряется длина участка, где между полосами меньше 4,5 м. [Проверены](evidence/traffic-lanes-reht2.md) выход из зоны, мост и пересечение под острым углом.
9. В режиме `--signals` [часы](../src/sim/signals.cpp) задают кадры и разрешения отдельно. Если при текущей скорости машина не успевает к концу разрешающего интервала, водитель начинает тормозить заранее. Проверяется путь в следующих комнатах, когда область действия текущего события короче тормозного пути. Новая машина появляется на скорости, с которой ещё может остановиться перед красным.

Радиусы, коэффициенты движения, смысл флага 16, распределение целей и интервалы пополнения остаются гипотезами. Запрет `no_passing` задаётся в модели участка. Чтение сплошной линии из карты, показ поворотников в графике, знаки, оригинальная реакция на светофор и камеру, реакция на затор и решения оригинальных водителей при обгоне открыты. См. [проверку пути](evidence/traffic-paths-reht2.md), [проверку полосы и смены ряда](evidence/traffic-lanes-reht2.md) и [сравнение с предыдущим вариантом](evidence/traffic-reht2.md).

## Заторы

[TRAFFIC-09](evidence/congestion-reht2.md) действует с `--traffic`. Раз в 9,2 секунды учитываются физические машины, едущие медленнее 5 м/с и имеющие такого же соседа ближе 20 м. Три и более участника приостанавливают пополнение потока. Длительное ожидание за неподвижным препятствием включает событие клаксона. Если есть свободный проезд, водитель сигналит влево, смещается, проезжает и возвращается. При помехе до начала движения сигнал отменяется. В `race.traffic.congestion` видны опросы, участники, заторы, пропущенные пополнения, сигналы и манёвры. Подробный формат приведён в [справке](../packaging/README.txt).

```sh
echo "734 1 28 4200 10800 10800" | PROGRAM --jam-scan --data ROOT --vehicles TABLES/evehicles.txt
echo "1 3 0 0 0 0 1 19999 0 0 4999 1 31000 0 0 0 1" | PROGRAM --congestion-scan
```

В первом опыте на реальной дороге открывается только левая полоса. Во втором проверяется порог на трёх машинах без карты и файлов игры. В [семи повторах](evidence/traffic-jams-reht2.md) больше нет продолжительных контактов. Для случаев с ударом сохраняется требование продвижения каждого из тех же участников на 12 м за 10 секунд после последнего прироста контактов. Сначала соберите сводку `traffic-passes-reht2.json` на тех же программах.

## ДТП без участия игрока

В [TRAFFIC-10](evidence/incidents-reht2.md) стенд задаёт начальное состояние, перекрытие и движение наблюдателя. Дальше работают обычные водители потока и решатель контактов. Для короткой проверки на внешних данных выполните

```sh
echo "734 1 28 28 0 20000 1800 300 480 1440 3600" | PROGRAM --incident-scan --data ROOT --vehicles TABLES/evehicles.txt
echo "3 room_aa_000 0 0 447 0 0 room_aa_000 0 0 446.9 0 0 room_aa_000 0 0 446.9 0 1" | PROGRAM --water-scan --data ROOT
```

В первой строке указаны номер дороги, индекс цели, варианты передней и задней машины, обе скорости в мм/с, конец перекрытия, отъезд наблюдателя в метрах от отметки 36 м, такты отъезда, возвращения и конца опыта при 120 Гц. В срезе идут такт, серии контактов пар, серии ударов об ограждения, число выбывших, число погружённых, смещение наблюдателя и записи участников. В каждой записи указаны номер появления, присутствие, признак ближней физики, пройденный путь в мм, скорость со знаком в мм/с, фаза, номер второго участника и координаты x и y в мм. Фазы от 0 до 5 соответствуют обычной езде, торможению, остановке, движению назад, разгону после остановки и смене передачи.

В обычном рейсе с `--traffic` поле `race.traffic.incidents.pairs` считает непрерывные серии импульсов между двумя машинами, `barriers` — удары об ограждения. В сумме это `contacts`. В `episodes` повторный удар той же пары в течение 60 тактов остаётся в том же ДТП. В `last` хранится сильнейший удар последнего эпизода с тактом, двумя номерами, импульсом в тысячных Н·с, двумя изменениями скорости в мм/с и положением x и y в мм. `withdrawn` учитывает выбывших во время восстановления, `submerged` — погрузившиеся машины ближнего потока. Для выезжающих со стоянки удаление по воде пока не действует. В `traffic-way-v3` сохранены поля активных машин. При заднем ходе скорость отрицательная.

Вторая команда проверяет [уровень воды](evidence/incidents-original.md). После количества проб передаются комната, x, y, z в метрах, кадр затопления и признак понижения уровня на метр. Для указанной комнаты ожидаются `[0,1,0]`. Равенство уровню воды не считается погружением.

## Полицейский патруль

Для [TRAFFIC-11](evidence/patrol-reht2.md) добавьте `--patrols` к рейсу с `--traffic`. Для наблюдения реакции на нарушение включите `--signals --radars`. На данных владельца можно проехать до Горного или проверить один участок за несколько секунд.

```sh
PROGRAM --data ROOT --goods TABLES/merchandise.txt --vehicles TABLES/evehicles.txt --offer AUTO_MECCANO 21 --race --traffic --patrols --radars --signals --fuel --auto-rescue --seed 13 --pilot
echo "223 1 10000 45 0 14000 0 0 1350 0 1000 0 1800" | PROGRAM --patrol-scan --data ROOT --vehicles TABLES/evehicles.txt
echo "223 1 10000 45 0 14000 1 0 1350 0 1000 0 1800" | PROGRAM --patrol-scan --data ROOT --vehicles TABLES/evehicles.txt
echo "223 1 10000 45 0 14000 1 180 1350 0 1000 0 1800" | PROGRAM --patrol-scan --data ROOT --vehicles TABLES/evehicles.txt
echo "1 2 1000 39999 1 1300 0 0 0" | PROGRAM --patrol-rules
```

В `--patrol-scan` укажите RSEG, индекс цели, скорость патруля в мм/с, отрыв и боковое смещение игрока в метрах, его скорость в мм/с, такты приказа, отмены и конца, порог поста в км/ч, состояние в тысячных долях, вариант следующей машины и сдвиг светофора в тактах. При нуле приказ, отмена, пост или следующая машина отсутствуют. Патруль начинает на 60 м, следующая машина на 30 м. Игрок движется с заданной скоростью по тому же маршруту. Срез включает такт, ближний режим, приоритет, торможение, стадию предупреждения, путь и скорость патруля, путь и скорость следующей машины. Путь в мм отсчитывается от старта каждой машины. Скорости в мм/с. При отсутствии машины два последних поля равны −1.

В примерах на дороге 223 ожидаются остановка, проезд на красный с приоритетом и остановка после отмены. В полном рейсе `race.traffic.patrols` содержит общие счётчики и `units`. Формат строки — номер, вариант, цель RNOD, RSEG, координата на нём в мм, направление, пробег в мм, скорость в мм/с, признаки ближнего режима, приоритета и торможения, тройка координат в мм. Звонки и повторы учитываются один раз на требование независимо от числа включившихся экипажей.

В `--patrol-rules` после количества проб идут стадия, состояние в тысячных долях, дистанция в мм, признак нахождения патруля впереди, скорости патруля и игрока в мм/с, порог поста в км/ч и сглаженный темп в мм/с. В ответе — приоритет, торможение, совместная остановка, неисправность, обнаружение превышения и дальняя скорость в мм/с. Пример без карты даёт `[1,1,0,0,0,18056]`.

## Камнепад

В [TRAFFIC-13](evidence/travel-reht2.md) активный кадр B3D определяет столкновения на каждом из 11 участков. При закрытии сегмента 181 маршрут потока меняется у доступной развилки. Если поворачивать поздно, машина ждёт открытия на подходе. [Короткие проверки](TRAVEL.md) охватывают состояние карты, предупреждение и повтор после загрузки. У этой серии своя версия сборок.

## Дорожные работы

Для [TRAFFIC-12](evidence/roadworks-reht2.md) добавьте `--roadworks` к рейсу с `--traffic`. `--world-tick` позволяет сместить начало отсчёта для моделирования времени мира. Чтение снимка состояния таймера и генератора остаётся отдельной задачей. По умолчанию действует прежний режим без переключений.

```sh
echo "9 0 2 71999 0 0 0 72000 0 0 0" | PROGRAM --works-map --data ROOT
echo "13 10800 0 2 28 1468 70000 0 12000 28 1516 67000 1 12000" | PROGRAM --works-scan --data ROOT --vehicles TABLES/evehicles.txt
echo "14 4200 2200 2 28 1472 6000 0 12000 28 1475 132000 1 12000 120" | PROGRAM --works-scan --data ROOT --vehicles TABLES/evehicles.txt
echo "12 4500 2100 1 28 1394 170000 0 12000" | PROGRAM --works-scan --data ROOT --vehicles TABLES/evehicles.txt
```

В `--works-map` введите начальное значение генератора, выбранное событие, число проб, затем возрастающие такты и координаты игрока в метрах. Номер 0 задаёт свободный путь. Номера 1…17 соответствуют порядку записей OBST в [снимке F8](evidence/roadworks-original.md). В результате видны знаки, рабочие, точки сварки, число отрезков, положения катков, направления перестроения и состояние таймера.

В `--works-scan` сначала введите номер события, длительность в тактах, такт снятия или 0, число машин. У каждой машины укажите вариант, номер дороги RSEG, расстояние от начала в мм, цель и скорость в мм/с. Последним можно передать общий такт установки преграды. Если опустить его, перекрытие уже действует при старте. Пробы возвращают такт, номер активного события и по каждой машине порядковый номер, RSEG, направление, накопленный путь, скорость, координаты и признак движения по маршруту. Числа расстояний и координат в мм, время в тактах по 1/120 с. Проверка не требует окна или управления оригинальной программой.

## Проверить

```sh
ctest --preset headless -L traffic --output-on-failure
ctest --preset headless -L incident --output-on-failure
ctest --preset headless -L patrol --output-on-failure
ctest --preset headless -L roadworks --output-on-failure
python research/probe_roadworks.py --audit
python research/compare_roadworks.py --audit coverage/evidence/roadworks-reht2.json --strict
python research/test_roadworks.py
python research/probe_patrol.py --audit
python research/compare_patrol.py --audit coverage/evidence/patrol-reht2.json --strict
python research/test_patrol.py
python research/probe_incidents.py --audit
python research/compare_incidents.py --audit coverage/evidence/incidents-reht2.json --strict
python research/test_incidents.py
python research/test_traffic.py
python research/test_signals.py
python research/probe_signals.py --audit coverage/evidence/signals-reht2.json --strict
python research/compare_parking.py --audit coverage/evidence/parking-reht2.json --strict
python research/test_parking.py
# Дополнительная сверка по локальным копиям двух редакций
python research/probe_signals.py --audit coverage/evidence/signals-reht2.json --strict --verify-data
python research/probe_traffic.py
python research/compare_traffic.py --audit coverage/evidence/traffic-reht2.json --matrix
python research/compare_traffic_routes.py --audit coverage/evidence/traffic-paths-reht2.json --strict --matrix
python research/probe_traffic_pace.py
python research/probe_traffic_stalls.py --audit coverage/evidence/traffic-stalls-reht2.json --strict
python research/compare_traffic_lanes.py --audit coverage/evidence/traffic-lanes-reht2.json --matrix
python research/probe_traffic_passes.py --audit coverage/evidence/traffic-passes-reht2.json --strict
python research/probe_congestion.py --audit
python research/compare_congestion.py --audit coverage/evidence/congestion-reht2.json --strict
python research/probe_traffic_jams.py --audit coverage/evidence/traffic-jams-reht2.json --strict
python research/probe_traffic_edges.py --audit coverage/evidence/traffic-edges-reht2.json --strict
```

На Windows замените `headless` на `headless-x64` или `headless-x86`. Быстрая проверка геометрии читает число пар, затем две строки по четыре числа в метрах и радианах на пару. Положение наблюдателя передаётся первым. Выход содержит продольное и боковое расстояния в мм, признак встречного направления и признак попутчика в пределах поля следования.

```sh
echo "2 0 0 0 0 12 0 0 0 0 0 0 0 12 0 0 3.14159265" | PROGRAM --traffic-scan
```

`--traffic-route-scan --data ROOT [--close ROOM]` читает число строк 1…1024 и для каждой номер цели RNOD, две тройки координат в метрах. Путь строится по первой точке. Формат ответа и критерии приведены в [отчёте](evidence/traffic-paths-reht2.md).

`--traffic-lane-scan --data ROOT [--close ROOM]` получает только цель и одну позицию на оси WAY. Выход — номер RSEG, направление, ширина в мм, флаги, три координаты кабины в мм и курс в микрорадианах. Привязка вне карты возвращает `null`. Физические координаты из F8 используются в Python после ответа.

Для повторения на данных владельца используется локальный архив `.local/ref0/wave`. `TABLES` указывает на каталог `sch_decoded` рядом с `evehicles.json`. Извлечение проверяет контрольные суммы всех серий F8. После сборки выполните замер на трёх целях с отдельными файлами результата. При обновлении сводки повторите также [контроль темпа](NAVIGATION.md#ближнее-движение) теми же программами.

```sh
python research/probe_traffic.py --tables TABLES
python research/probe_traffic_targets.py
python research/compare_traffic_routes.py --extract --out coverage/evidence/traffic-paths-original.json
python research/compare_traffic_lanes.py --extract --out coverage/evidence/traffic-lanes-original.json
python research/compare_traffic_lanes.py --program PROGRAM --out LANES.json
python research/compare_traffic_lanes.py --merge lanes-win64.json lanes-win32.json lanes-linux64.json --out coverage/evidence/traffic-lanes-reht2.json
python research/compare_traffic_routes.py --program PROGRAM --out PATHS.json
python research/compare_traffic_routes.py --merge paths-win64.json paths-win32.json paths-linux64.json --out coverage/evidence/traffic-paths-reht2.json --strict
python research/compare_traffic.py --program PROGRAM --tables TABLES --out RESULT.json
python research/compare_traffic.py --merge win64.json win32.json linux64.json --out coverage/evidence/traffic-reht2.json
python research/probe_signals.py --program PROGRAM --tables TABLES --out SIGNALS.json
python research/probe_signals.py --merge signals-win64.json signals-win32.json signals-linux64.json --out coverage/evidence/signals-reht2.json --strict
python research/compare_parking.py --extract --out coverage/evidence/parking-original.json
python research/compare_parking.py --program PROGRAM --tables TABLES --out PARKING.json
python research/compare_parking.py --merge parking-win64.json parking-win32.json parking-linux64.json --out coverage/evidence/parking-reht2.json --strict --verify-data
python research/probe_congestion.py
python research/compare_congestion.py --program PROGRAM --tables TABLES --out QUEUE.json
python research/compare_congestion.py --merge queue-win64.json queue-win32.json queue-linux64.json --out coverage/evidence/congestion-reht2.json --strict
python research/test_congestion.py
python research/probe_incidents.py
python research/compare_incidents.py --program PROGRAM --tables TABLES --out INCIDENTS.json
python research/compare_incidents.py --merge incidents-win64.json incidents-win32.json incidents-linux64.json --out coverage/evidence/incidents-reht2.json --strict
python research/test_incidents.py
python research/probe_patrol.py
python research/compare_patrol.py --program PROGRAM --tables TABLES --out PATROL.json
python research/compare_patrol.py --merge patrol-win64.json patrol-win32.json patrol-linux64.json --out coverage/evidence/patrol-reht2.json --strict
python research/probe_roadworks.py
python research/compare_roadworks.py --program PROGRAM --tables TABLES --out ROADWORKS.json
python research/compare_roadworks.py --merge roadworks-win64.json roadworks-win32.json roadworks-linux64.json --out coverage/evidence/roadworks-reht2.json --strict
python research/probe_traffic_edges.py --program PROGRAM --tables TABLES --out EDGES.json
python research/probe_traffic_passes.py --program PROGRAM --tables TABLES --out PASSES.json
python research/probe_traffic_passes.py --merge passes-win64.json passes-win32.json passes-linux64.json --out coverage/evidence/traffic-passes-reht2.json
python research/probe_traffic_jams.py --program PROGRAM --tables TABLES --out JAMS.json
python research/probe_traffic_jams.py --merge jams-win64.json jams-win32.json jams-linux64.json --out coverage/evidence/traffic-jams-reht2.json --strict
python research/test_traffic_jams.py
python research/compare_traffic.py --audit coverage/evidence/traffic-reht2.json --matrix
python research/probe_traffic_edges.py --merge edges-win64.json edges-win32.json edges-linux64.json --out coverage/evidence/traffic-edges-reht2.json
python research/probe_traffic_pace.py --out coverage/evidence/traffic-pace.json
python research/probe_traffic_stalls.py --program PROGRAM --tables TABLES --out STALLS.json
python research/probe_traffic_stalls.py --merge stalls-win64.json stalls-win32.json stalls-linux64.json --out coverage/evidence/traffic-stalls-reht2.json
python research/compare_traffic.py --audit coverage/evidence/traffic-reht2.json --strict
```

Код 2 при `--strict` означает незакрытое расхождение Steam. Он ожидается у `compare_traffic.py` по численности и составу, `compare_traffic_lanes.py` по положению кабин. У `probe_traffic_passes.py`, `probe_traffic_jams.py`, `compare_congestion.py`, `compare_incidents.py`, `compare_patrol.py` и `compare_roadworks.py` ожидается код 0. У [короткой проверки](evidence/traffic-lanes-reht2.md#короткое-воспроизведение-ударов) `probe_traffic_edges.py`, у `probe_signals.py` и у `probe_traffic_stalls.py` ожидается код 0. Стенд сначала завершает поездку, затем дробит удержания уже выданных клавиш на границах наблюдений. Ни позы потока, ни его численность из последующих сохранений в гонку не передаются.
