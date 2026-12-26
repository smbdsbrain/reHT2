# Рынок, конкуренция фирм и победа

[Журнал проверок](evidence/competition-reht2.md) · [Наблюдения Steam и GOG](evidence/competition-original.md) · [Сценарии](CASES.md) · [Быстрые проверки](ATOMIC.md)

## Действия в карьере

* В `reht2_trip` с `--world --career 0104 --population` на F2 видны доля компании и победитель. При первом достижении 51% окно открывает страницу итогов. После загрузки уже объявленный результат не вызывает повторную паузу.
* На F4 есть совет по текущим вакансиям. Учитываются цена, аванс, доступность машины, лицензия и возможность закончить игру этим договором. Номер узла используется для поиска стоянки. Само предложение не резервируется. Там же виден последний уход и возможный последующий найм в другую фирму.
* На странице Y видно последнее проданное перевозчику шасси, место и покупателя. Вариант `--buyers` включает автоматические покупки при старте нового мира. Его можно выключить, начав обычную карьеру. У сохранённого мира режим входит в RHTC. Событие `--business 1 buyers` запускает одно решение рядом с игроком, в том числе в обычной населённой карьере.

## Быстрый цикл

```powershell
python research/quick_coverage.py --dev --case COMPETITION
python research/quick_coverage.py --build build/Windows/atomic-ninja --case DEAL-19 --case HIRE-16 --case FLOW-08
```

Обе команды выбирают 205 условий в одном процессе. Вторая использует ранее собранные файлы. Одна изолированная граница доступна через `ctest --test-dir build/Windows/atomic-ninja -R "^competition.career.below$" --output-on-failure`. На данных Steam добавьте `--tables TABLES`. Без записи отчёта внешний запуск проверяет две очередности на одной площадке. Карьера из 84 перевозок выполняется только при приёмке с записью.

## Приёмка

Переменная `TABLES` обозначает каталог внешних таблиц с `merchandise.txt`, `evehicles.txt` и `vd.txt`. Команды используют локальные данные редакций и архивы предыдущих измерений. Для новой сборки добавьте `--compile`.

```powershell
python research/quick_coverage.py --build build/Windows/atomic-ninja --case COMPETITION --with-atomic --check-index --tables TABLES --both --out-dir .local/competition-final
python research/quick_coverage.py --build build/Windows/headless-x86 --case COMPETITION --with-atomic --check-index --tables TABLES --both --out-dir .local/competition-final
```

```sh
python3 research/quick_coverage.py --build build/Linux/headless --case COMPETITION --with-atomic --check-index --tables TABLES --both --local-copy --out-dir .local/competition-final
```

```powershell
python research/quick_coverage.py --merge .local/competition-final/competition-win64.json .local/competition-final/competition-win32.json .local/competition-final/competition-linux64.json
python research/quick_coverage.py --audit coverage/evidence/competition-reht2.json --matrix
```

При изменении поведения сохраняйте старую сводку и создавайте отдельную серию с новым идентификатором. Набор `CAREER` включает эту группу. Для изменений рынка не требуется каждый раз загружать установку или проходить сезон.

## Границы проверки

[Агент в тестах](../tests/competition.cpp) выбирает заявки и сделки через публичные операции движка. Выбор опирается на текущее состояние рынка и фирмы. Агент получает фактические цены, время и соперников из симуляции. Между погрузкой и приёмкой действует автоматическое движение по WAY. Переезд к стоянке и маневрирование во дворе заменены прямой передачей позиции выбранного объекта. Для игрока в этом режиме не включены расход и износ физической машины. Для финиша нужны лицензии, положительный баланс и достаточная доля, все полученные деньги проходят через кассу.

[Стенд](../research/probe_competition.py) сравнивает транзакции, последовательность городов, порог по массе, повтор команд, сохранения и последнюю операцию через обычный CLI. Идентичность всех решений оригиналу, физический проезд между всеми объектами и работа оконной паузы на разных устройствах остаются открытыми.
