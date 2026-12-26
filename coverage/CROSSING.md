# Ночной рейс и борьба за груз

[Исходные условия](evidence/crossing-original.md) · [Результаты](evidence/crossing-reht2.md) · [Сводка](evidence/crossing-reht2.json)

## Что происходит в игре

В `reht2_trip` для `--job` и `--career` машина открывает скрытую дорогу своим движением. После обнаружения ветвь появляется на карте по Tab. Новое сообщение на панели не закрывает переговоры и предупреждения об опасности. При истечении срока или отказе от груза вместо активного разговора показываются причина и сумма списания. На странице счетов доступны три недавних сообщения. Открыть её можно по F4 в обычной доставке и Shift+F4 в карьере.

Параметры `--map-load FILE` и `--map-save FILE` используют тот же RHTM, что и `reht2_delivery`. История открытий отделена от снимка фирмы. При воспроизведении команд следует указывать ту же начальную карту. Обнаружение ветви не изменяет тариф, положение ворот и граф движения перевозчиков.

Безоконный JSON содержит `diary`. В `events` каждая тройка содержит сквозной такт, имя события и значение. Для денег это миллионные доли единицы, для целости — целые проценты. При равном времени порядок соответствует обработке в журнале. Хранятся последние 256 записей. `missed` сообщает число вытесненных записей. Часы пейджера общие для смены машин и заказов. Пересадка и эвакуация прерывают частичное исследование дороги.

## Быстрые проверки

```text
python research/quick_coverage.py --dev --case FLOW-03 --case FLOW-04
python research/quick_coverage.py --build build/Windows/atomic-ninja --case CROSSING --case TAIL
python research/quick_coverage.py --build build/Windows/atomic-ninja --case CROSSING --tables TABLES
```

В [161 проверке](../tests/crossing.cpp) семь траекторий. Каждый итог в пакетном режиме вычисляется один раз и доступен проверкам только для чтения. Отдельный случай в CTest самостоятельно готовит исходное состояние. Для просмотра всех семи итогов выполните `test_crossing --show`. Без отчёта внешний тест проходит один короткий участок до такта 160.

| Выбор | Условия |
|---|---|
| `via`, `normal`, `compare` | Одинаковый заказ, две дороги, раскрытие ветви, масса груза, место, целость и расчёт |
| `police` | Связь с соперником, отказ, преследование, оплата и смена места |
| `exact`, `late`, `cancel` | Финиш на границе срока, просрочка на такт и отмена на последнем метре |
| `panel`, `memory` | Панель, запись и воспроизведение кадров, сохранение карты, смена участка, часы и переполнение |

## Приёмка с полуприцепами

На каждой платформе укажите своё дерево. При собранных целях опустите `--compile`. Для WSL подходит `--local-copy`.

```text
python research/quick_coverage.py --build build/Windows/atomic-ninja --case CROSSING --case TAIL --with-atomic --check-index --compile --tables TABLES --both --out-dir .local/crossing-final
python research/quick_coverage.py --merge .local/crossing-final/tail-win64.json .local/crossing-final/tail-win32.json .local/crossing-final/tail-linux64.json
python research/quick_coverage.py --merge .local/crossing-final/crossing-win64.json .local/crossing-final/crossing-win32.json .local/crossing-final/crossing-linux64.json
python research/quick_coverage.py --audit-all --matrix
```

Для переноса общих файлов на такте удара используется [отдельная проверка](TAIL.md#один-набор-файлов-на-три-платформы). Для промежуточного изменения экрана или условий сдачи достаточно первой команды из быстрых проверок.
