# Столкновения автопоездов и продолжение поездки

[Источники](evidence/tail-original.md) · [Результаты](evidence/tail-reht2.md) · [Проверки](../tests/tail.cpp) · [Внешние сцены](../research/probe_tail.py)

Пакет объединяет HITCH-18…19, HIT-19…25, TRAFFIC-16…17, OIL-12…14, HIRE-57…58, ORDER-53, SAVE-60…63 и FLOW-53…55. От одного удара проверяется вся цепочка до изменения дохода и восстановления на дороге.

## Быстрый запуск

```text
python research/quick_coverage.py --dev --case TAIL
python research/quick_coverage.py --build build/Windows/atomic-ninja --case TAIL
python research/quick_coverage.py --build build/Windows/atomic-ninja --case TAIL --tables TABLES
```

В первой команде собираются изменённые зависимости. Вторая выполняет 245 условий в одном процессе. Третья добавляет сверку размеров и короткий старт от 0803 до первого удара. `TABLES` означает внешний каталог с открытыми таблицами. Для Linux укажите свою сборку. Для просмотра хода поездки подойдут `reht2_trip --data ROOT --tables TABLES --supply STOCK --world --career 0803 --seed 38 --vehicle 21 --population --free --keys-at 1 UP --ticks 158 --headless --quality 2 --lite --mute` и блок `rig_contacts` в JSON. Файл ассортимента RHTO строится из архива заявок выбранного издания.

| Префикс теста | Что проверяется |
|---|---|
| `shape` | Оси, шкворень, поворот, пересечение полосы и дистанция |
| `hit`, `barrier` | Пары частей, импульс, время удара, нормаль, стена и разнос по высоте |
| `mixed`, `race` | Смешанный поток, соперники, очередь и событие на дороге |
| `dry`, `oil` | Ущерб, цепочка машин, владелец, расчёт счёта, снимок и обмен |
| `fire`, `box`, `tank` | Наклон, фаза пожара и удар игрока полуприцепом |
| `rolling` | Старт с реальной позиции порожней машины и приоритет явного места старта |

## Общая приёмка

Первую команду выполните на каждой платформе в её собственном дереве сборки. На WSL добавьте `--local-copy`. Для готовой сборки можно опустить `--compile`.

```text
python research/quick_coverage.py --build build/Windows/atomic-ninja --case TAIL --compile --with-atomic --check-index --tables TABLES --both --out-dir .local/tail-final
python research/quick_coverage.py --merge .local/tail-final/tail-win64.json .local/tail-final/tail-win32.json .local/tail-final/tail-linux64.json
python research/quick_coverage.py --audit coverage/evidence/tail-reht2.json --matrix
```

Только при записи отчёта добавляются две другие точки, контрольный такт 575, разрез до первого контакта и загрузка снимка на один шаг. Числа для проверки берутся из выхода программы. Ввод ограничен начальным миром и управлением игрока.

## Один набор файлов на три платформы

```text
python research/population_transfer.py --tail --program build/Windows/atomic-ninja/reht2_trip.exe --tables TABLES --create
python research/population_transfer.py --tail --program build/Windows/headless-x86/Release/reht2_trip.exe --tables TABLES
python3 research/population_transfer.py --tail --program build/Linux/headless/reht2_trip --tables TABLES
python research/population_transfer.py --tail --merge
python research/population_transfer.py --tail
```

Производитель сохраняет на такте 158 состояние фирмы и журнал ввода в `.local/tail-transfer`. Потребители используют те же файлы. RHTC переносит положение, скорость, передачу, состояние фирмы и контакта. Для точного продолжения управления, физики и событий среды нужен RHTK. Инструмент отклоняет другую сборку, отличающуюся последовательность байтов журнала или повтор того же удара на следующем такте.
