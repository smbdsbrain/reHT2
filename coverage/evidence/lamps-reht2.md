# HUD-05 · Два сигнала в одном рейсе

[Источники](lamps-original.md) · [Протокол](lamps-reht2.json) · [Проверка](../../research/probe_lamps.py) · [Атомарные тесты](../../tests/lamps.cpp)

Серия `lamps-20261226` проверяет одну существующую карточку матрицы в режиме `sim`. На Windows x86, Windows x64 и Linux x64 выполнены 52 коротких условия и поездки на данных Steam и GOG. В каждой из шести комбинаций проверены три состава, всего 18. Внутри каждой редакции журналы отдельного состава совпадают между платформами.

| Слоты TECH | Груз, кг | Скорость после снятия тормоза и 180 тактов газа, м/с |
|---|---:|---:|
| 26 и 39 | 16 150 | 2,573 |
| 37 и 40 | 17 000 | 3,186 |
| 31 и 42 | 10 200 | 2,248 |

## Короткий контроль

* На такте 1 выдаётся накладная 33 со сроком 63417. На такте 2 включается B. При нажатом газе тягач стоит.
* На такте 123 команда T освобождает прицеп. Заказ и груз остаются на нём, бортовая масса груза тягача становится нулевой. В этот момент записан RHTT. Номер, срок, масса, опоры и индикаторы после загрузки сверяются с прямым заездом.
* На такте 1323 сигнал отцепки ещё виден, на 1324 гаснет. Стояночный тормоз включён в обоих состояниях. Сцепка восстановлена на 1325, тормоз снят на 1326. На 1507 проверяется единственный штраф за намеренный отказ.
* Сравнение охватывает все состояния между командами и шесть переходов индикаторов, включая соседние такты между периодическими кадрами HUD. На HTML-панели отцепленный груз обозначен «На прицепе». В JSON у него отдельное поле `trailer_load`. Индикаторы переключаются независимо.
* Для отдельной проверки аварийного разрыва короткий тест `cab_loss` превышает допустимый наклон. В браузере проверены совместный показ ламп, перемещение по повтору и снятие сигналов на ширинах 390, 800 и 1280 пикселей. Это проверка автономного HTML и безоконного режима. Управление автопоездом в открытом мире GLES этой серией не проверяется.

## Повтор

```powershell
python research/quick_coverage.py --dev --case HUD-05 --case HITCH --case HUD
python research/check_hud_view.py --browser "$env:ProgramFiles/Google/Chrome/Application/chrome.exe"
python research/quick_coverage.py --audit coverage/evidence/lamps-reht2.json --matrix
```

Для повторного получения отчёта на каждом дереве Release соберите `test_lamps` и `reht2_delivery`. Укажите путь к таблицам в `TABLES`. Подготовка локальных данных такая же, как в [проверке гонки](field-reht2.md).

```powershell
New-Item -ItemType Directory -Force .local/lamps-check
python research/probe_lamps.py --build build/Windows/atomic-ninja --tables "$env:TABLES" --out .local/lamps-check/win64.json
python research/probe_lamps.py --build build/Windows/headless-x86 --tables "$env:TABLES" --out .local/lamps-check/win32.json
```

```sh
python3 research/probe_lamps.py --build build/Linux/headless --tables "$TABLES" --local-copy --out .local/lamps-check/linux64.json
python3 research/probe_lamps.py --merge .local/lamps-check/win64.json .local/lamps-check/win32.json .local/lamps-check/linux64.json --out .local/lamps-check/lamps-reht2.json
```
