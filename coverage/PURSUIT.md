# Преследование, потеря управления и помощь

[Атомарные условия](../tests/pursuit.cpp) · [Сценарии приёмки](../research/probe_pursuit.py) · [Сведения об оригинале](evidence/pursuit-original.md) · [Результаты](evidence/pursuit-reht2.md)

## Запуск

Внутри итерации достаточно одной группы. Соседние правила взысканий и переговоров можно добавить в ту же команду.

```powershell
python research/quick_coverage.py --dev --case PURSUIT
python research/quick_coverage.py --build build/Windows/atomic-ninja --case PURSUIT --case INTERVENTION --case LAW
```

Внешняя проверка с `--tables` выполняет три короткие сцены. Для приёмки с записью отчёта включаются также отрицательные примеры, разбор ресурсов, опрокидывание, повтор в четырёх точках и сверка состояния. Независимые процессы внутри одной редакции выполняются параллельно, максимум три одновременно. Большая поездка до Горного здесь не требуется.

```powershell
$tables = "../..\ML\general\rignroll\game_kb\data\sch_decoded"
python research/quick_coverage.py --build build/Windows/atomic-ninja --case PURSUIT --tables $tables
python research/quick_coverage.py --build build/Windows/atomic-ninja --case PURSUIT --compile --with-atomic --check-index --tables $tables --both --out-dir .local/pursuit-accept
python research/quick_coverage.py --build build/Windows/headless-x86 --case PURSUIT --compile --with-atomic --check-index --tables $tables --both --out-dir .local/pursuit-accept
```

```sh
python3 research/quick_coverage.py --build build/Linux/headless --case PURSUIT --compile --with-atomic --check-index --tables ../../ML/general/rignroll/game_kb/data/sch_decoded --local-copy --both --out-dir .local/pursuit-accept
python3 research/quick_coverage.py --merge .local/pursuit-accept/pursuit-win64.json .local/pursuit-accept/pursuit-win32.json .local/pursuit-accept/pursuit-linux64.json
python3 research/quick_coverage.py --audit coverage/evidence/pursuit-reht2.json --matrix
```

## За рулём

Пример использует внешнюю копию Steam. Для GOG замените имя каталога. В графической сборке используйте `build/Windows/gles-x64/Release/reht2_trip.exe` без `--headless` и `--ticks`. В интерактивной поездке водителю нужно принять груз. Для управления по раскладке Steam укажите `--layout steam`.

```powershell
$trip = "build/Windows/atomic-ninja/reht2_trip.exe"
$road = @("--data",".local/ref0/steam/lab13/game","--world","--lite","--quality","2","--vehicle","21","--job","0302","0900","AUTO_MECCANO","--goods","$tables/merchandise.txt","--fleet","$tables/evehicles.txt","--traffic","1","--rival","21")
& $trip @road --headless --mix --post 10 --keys-at 1 "ENTER,UP" --keys-at 2 "UP,CTRL" --keys-at 420 DOWN --ticks 720
& $trip @road --headless --mix --gang --ticks 940
& $trip @road --headless --mix --gang --at 820 cb-toggle --at 821 cb-call --at 822 cb-truce --at 823 cb-confirm --ticks 990
& $trip @road --headless --mix --keys-at 1 "ENTER,UP" --keys-at 2 "UP,CTRL" --keys-at 750 "UP,CTRL,RIGHT" --keys-at 1031 F12 --keys-at 1032 UP --ticks 1199
```

* `--patrols` оставляет обычное дежурство. `--post KPH` ставит один неподвижный патруль на свободном месте начального участка с заданным порогом 6…360 км/ч. Порог уже учитывает допуск. Нарушение возникает только после фактического превышения в зоне контроля. Оба варианта требуют `--traffic`.
* `--gang` занимает место в потоке. Угроза относится к конкретному участнику до его ухода. Условие обстрела учитывает фактическое движение, расстояние и прямую видимость. Через рацию доступны F5, F6, цифры и F11. В строке `MAFIA DEMAND` показано требование за груз. Для перемирия выберите 7 при связи с мафией. Его стоимость зависит от заработка за рейс и показывается перед подтверждением. F12 вызывает помощь.
* В `--keys-at` передавайте весь набор зажатых клавиш. Команда действует перед очередным шагом. Так, F12 на шаге 1031 попадает в журнал обслуживания на границе 1030. У `--at` номер соответствует уже завершённому шагу. Изменения, относящиеся к одному моменту времени, задавайте одним способом.
* В `road.pursuit` видны состояние полёта, предупреждение, число попаданий, закрытых траекторий и попыток подрезания. `road.notice` указывает активный заголовок. Поле `rollover` содержит сторону поворота в виде знака угла в радианах и признак падения на крышу.

## Рамки модели

Внутренние правила моделируют два независимых источника опасности. Полиция использует общий сигнал и одну квитанцию. Вертолёт может заметить остановку после ухода патруля, но теряет игрока в тоннеле. У мафии остаются срок на ответ и возможность перемирия. Из активных стрелков выбирается ближайший. Видимость проверяется при выстреле. Генератор рассеивания отделён от переговоров и досмотра. Элементы защиты уменьшают ущерб, пожар проходит через обычную систему тушения.

Поперечное ускорение и боковой удар создают момент относительно внешних колёс. При недостаточной энергии машина возвращается на подвеску, после потери опоры скользит без тяги. Ущерб грузу при опрокидывании начисляется один раз. Встреча со стеной учитывается отдельно. Помощь восстанавливает опору и при оплате ремонтирует автомобиль, целость груза сохраняется. Полноценная динамика объёмного кузова и контакты крыши с рельефом остаются открытыми.

RHTU и RHTK v3 добавляют к журналу с активным вводом 24 байта перед контрольной суммой. В них хранятся логические клавиши, выбранная передача и зажигание, длительность газа и тормоза, нагрузка, задержки педалей и клавиши служб. Старые v1 и v2 читаются и записываются при отсутствии такого состояния. Зажатые клавиши восстанавливаются для сценарного управления. В окне актуальные физические нажатия сообщает адаптер. При повторе прошлые звуки не воспроизводятся.

См. [проверенные ограничения](evidence/pursuit-original.md). Вылет, темп атаки, траектория, ущерб и пороги опрокидывания остаются рабочей моделью до независимых измерений.
