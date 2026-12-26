# Графика в поездке

[Матрица](README.md) · [Наблюдения по оригиналу](evidence/display-original.md) · [Результаты reHT2](evidence/display-reht2.md) · [216 проверок](../tests/display.cpp) · [Сцены](../research/probe_display.py) · [Скрытая графика](../research/display_pixels.py)

## Управление

В графической сборке запустите `reht2_trip --data ROOT --menu --preferences PATH.rhti`. ROOT указывает на каталог игры. Для файла настроек выберите путь вне него. В «Вид и звук» доступны качество RES, позиция камеры, звук, широкий экран, проба разрешения, зеркала, дальность, эффекты и ограничение памяти текстур. Стрелки или кнопки «−» и «+» меняют вариант, Enter в строке пробы включает выбранный размер. Подтвердить можно второй клавишей Enter или щелчком по первой строке. По истечении десяти секунд, при потере фокуса во время пробы или выборе возврата устанавливается 1024 × 768. Уход из самого раздела через Esc отменяет черновик. Tab возвращает к списку разделов. Настройки записываются при начале игры.

В обычном окне используются шрифт и язык меню из каталога установки. `--fonts` явно запрашивает проверку семи таблиц и включает их загрузку в облегчённом и безоконном режиме. Без этого ключа при отсутствии основного файла доступен встроенный шрифт. Подержите указатель над командой для подсказки. В поездке V переключает вид. Зеркала видны из кабины.

| Параметр | Действие |
| --- | --- |
| `--screen 0…4` | 0 сохраняет широкое окно, 1…4 выбирают 640 × 480, 800 × 600, 1024 × 768, 1600 × 1200 |
| `--mirrors 0…2` | Отключены, одно центральное, пара боковых |
| `--detail 0…3` | Видимость до 115, 210, 320 или 480 м. В тумане учитывается меньшая дальность |
| `--effects 0…3` | Бит 1 включает следы и частицы, бит 2 включает воду и блики |
| `--texture-mib N` | 0 без ограничения. 2…4096 ограничивают объём RGBA материалов сцены. Буферы геометрии, окна и отражения считаются отдельно |
| `--visual-report` | Включает расчёт дополнительных видов без устройства, печатает числа команд, текстур и частиц в JSON |

В `--lite` без расширенных настроек и отчёта сохранён облегчённый путь. Для воспроизведения сцены долины достаточно двух команд. Вторая требует графической сборки, путь к BMP должен быть свободен.

```text
reht2_trip --data ROOT --headless --world --from room_aa_000 --vehicle 21 --quality 2 --lite --ticks 35 --mirrors 2 --texture-mib 2 --visual-report
reht2_trip --data ROOT --world --from room_aa_000 --vehicle 21 --quality 2 --lite --ticks 35 --mirrors 2 --texture-mib 2 --visual-report --bonnet --capture cab.bmp
```

## Проверка после правок

```text
python research/quick_coverage.py --dev --case DISPLAY
python research/quick_coverage.py --build build/Windows/atomic-ninja --case DISPLAY --tables TABLES --both
```

Для общей правки представления есть `python research/quick_coverage.py --dev --case VISUAL`. С добавлением POPULATION группа включает 1 913 условий. При измерении до расширения на Windows x64 вместе с проверкой зависимостей Ninja 1 760 условий заняли 0,58 с. Дополнительные `--case DISPLAY --case CAM-04` не создают повторных запусков.

В примере выше первый вызов запускает 216 условий одним процессом. Второй дополнительно разбирает две карты и шрифты, проверяет меню, запись профиля и два старта по 35 тактов для каждой редакции. Для изменений старого меню или проигрывателя добавьте `--case MENU --case VIDEO`. Для приёмки примените к каждому из трёх собранных деревьев следующую команду. `--compile` нужен только для обновления программ. Под WSL можно добавить `--local-copy`.

```text
python research/quick_coverage.py --build BUILD --case DISPLAY --with-atomic --check-index --tables TABLES --both --out-dir .local/display-final
python research/quick_coverage.py --merge .local/display-final/display-win64.json .local/display-final/display-win32.json .local/display-final/display-linux64.json
python research/quick_coverage.py --audit coverage/evidence/display-reht2.json --matrix
```

При записи отчёта выполняются четыре конфигурации графики. В журнале один режим sim. Порядок ввода, параметры физики и начальная поза общие. Графический контроль запускается отдельно на трёх версиях `reht2_trip` с GLES. Для WSL использовались `SDL_VIDEODRIVER=offscreen` и `LIBGL_ALWAYS_SOFTWARE=1`. Временные файлы удаляются самим стендом.

```text
python research/display_pixels.py --program PROGRAM
python research/display_pixels.py --merge .local/display-pixels-win64.json .local/display-pixels-win32.json .local/display-pixels-linux64.json
python research/display_pixels.py
```

В ходе редактирования C++ достаточно первого вызова по DISPLAY. Сцену и графические сравнения стоит повторять при смене форматов, команд рисования или поведения окна.
