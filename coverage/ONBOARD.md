# АКПП, пневмоподвеска и приборы

В [матрице](CASES.md) это DETAIL-01, SERVICE-08 и DETAIL-06. Один и тот же груз меняет разгон и высоту кабины, а на F3 видны состояние машины, накладная и деньги. Условия исходных измерений приведены в [наблюдениях](evidence/onboard-original.md), численные итоги в [отчёте](evidence/onboard-reht2.md).

## Быстрое повторение

```powershell
python research/quick_coverage.py --dev --case ONBOARD
python research/quick_coverage.py --build build/Windows/atomic-ninja --case ONBOARD --case JOURNEY --case CROSSING
```

Команда `python research/quick_coverage.py --build build/Windows/atomic-ninja --case DETAIL-01 --case SERVICE-08 --case DETAIL-06` объединяет ONBOARD и WHEELS. У `SERVICE-08` есть условия в обеих группах. На готовой сборке это 385 проверок в двух процессах без повторов.

В [одном процессе](../tests/onboard.cpp) 189 условий. На готовой Windows x64 получено 0,34 с для ONBOARD и 0,62 с для 592 условий всех трёх групп. Это время запуска тестов без сборки и внешних данных. Если меняется общая физика дороги, добавьте WHEELS, HITCH и VEHICLE. После локальной правки достаточно затронутых групп.

| Участок | Условий | Что ловит |
| --- | ---: | --- |
| Подвеска и седло | 37 + 6 | Разгрузка, неровность, потеря опоры, наклон, высота с прицепом |
| Коробка и клавиши | 29 + 21 | Порог тяги, задержка при трёх частотах, изменение решения в нейтрали, ручной выбор и задний ход |
| История и отклик | 20 + 15 | Холодный пуск, заполнение кольцевых буферов, смена направления, выключение, обороты на табло и расход |
| Мир | 14 | Два разгона с ударом о стену, целость и прогноз оплаты, оборудование, перегрузка |
| F3 и приборы | 40 + 7 | Фактическое шасси, единицы, пустой рейс, заказ, расчёт, длинные значения, десятки передач и движение назад |

## Запуск с игровыми данными

`TABLES` означает каталог внешних таблиц, включая `evehicles.txt`, `merchandise.txt` и `vd.txt`. `GAME` указывает на каталог данных. Стенд сам строит профиль колёс по исходным файлам каждой редакции. Для отдельного запуска подготовьте профиль средствами [WHEELS](WHEELS.md).

```powershell
python research/quick_coverage.py --build build/Windows/atomic-ninja --case ONBOARD --tables TABLES --both
python research/probe_wheels.py --edition steam --out .local/steam.rhtg
build/Windows/atomic-ninja/reht2_trip.exe --headless --data GAME --tables TABLES --world --job 0302 0900 AUTO_MECCANO --vehicle 21 --page 3 --lite --quality 2 --mute --ticks 225 --keys-at 1 CTRL,UP --layout steam --instruments --grip .local/steam.rhtg
```

В окне F3 открывает страницу машины. При `--page 3 --capture NEW.bmp` снимается предложение до первого ввода. В безоконном режиме проверяются команды отрисовки страницы. После закрытия страницы выполняются команды поездки. Поле `instruments` в JSON описывает последний такт. Поэтому у предложения видна максимальная ставка, а в движении оценка зависит от позиции и целости.

`--language ru|en`, `--currency USD|EUR` и `--mph` работают раздельно. Для `--layout steam` исходная пара русская с долларом, для `--layout gog` английская с евро. У обоих стартовая скорость в км/ч. Название модели берётся по варианту и ключу, при отсутствии каталога остаётся ключ. Остальные подписи интерфейса переведены частично. На F3 пока видны коды пунктов и товара.

## Методика

* [Стенд](../research/probe_onboard.py) преобразует границы команд из REF-0 в такты 120 Гц. Один процесс читает каталог машины, геометрию опор и сцепки. Для каждой записи на вход C++ передаются только модификатор, задержка старта, длительности газа, выбега и торможения. Показания оригинала читает сравнивающая сторона.
* На прямой без груза сравниваются пик и остановка. Для Steam требуется отклонение пика не более одного целого деления. Диапазон включает вариацию повторных записей при одинаковой команде. У GOG сохраняются все отклонения с тем же порогом. Последовательность передач пишется отдельно. Первый кадр со ступенью даёт верхнюю границу переключения при разгоне.
* Для 39 шасси используются восемь начальных скоростей от 1 до 75 м/с и старт с высшей передачи. Это проверка выбора и границ TECH, включая заведомо высокую скорость. Для седла независимый разбор B3D и TECH определяет допустимые пары и опорную массу. Используется полная паспортная загрузка, в обычном расчёте заявки действуют собственные ограничения.
* На приёмке сравниваются 225 тактов без перерыва и 108 + 117 с загрузкой RHTU. Обязательны одинаковые накладная, показания и байты журнала внутри каждой редакции. Затем меняются язык, валюта и единицы при тех же клавишах.

## Совместная приёмка

Выполните первую команду для каждого дерева сборки. На WSL пригодится `--local-copy`. Для готовых программ опустите `--compile`. Длинные рейсы JOURNEY входят только в этот заключительный проход с записью результатов.

```powershell
python research/quick_coverage.py --build build/Windows/atomic-ninja --case ONBOARD --case JOURNEY --case CROSSING --with-atomic --check-index --compile --tables TABLES --both --out-dir .local/onboard-final
python research/quick_coverage.py --merge .local/onboard-final/onboard-win64.json .local/onboard-final/onboard-win32.json .local/onboard-final/onboard-linux64.json
python research/quick_coverage.py --merge .local/onboard-final/journey-win64.json .local/onboard-final/journey-win32.json .local/onboard-final/journey-linux64.json --out coverage/evidence/onboard-journey.json
python research/quick_coverage.py --merge .local/onboard-final/crossing-win64.json .local/onboard-final/crossing-win32.json .local/onboard-final/crossing-linux64.json --out coverage/evidence/onboard-crossing.json
python research/quick_coverage.py --audit-all --matrix
python -m unittest discover -s research -p test_quick_coverage.py
```

У двух повторных серий отдельные имена файлов и признак `physics=onboard`. Исторические [JOURNEY](evidence/journey-reht2.json) и [CROSSING](evidence/crossing-reht2.json) сохраняют исходные значения и отпечатки.
