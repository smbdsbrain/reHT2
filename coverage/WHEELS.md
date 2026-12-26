# Колёса, дорожные поверхности и тормоза

[Матрица](README.md) · [Слоты и опоры](FLEET.md) · [Исходные данные](evidence/wheels-original.md) · [Результаты](evidence/wheels-reht2.md)

## Цикл разработки

В подготовленном каталоге CMake собирайте только затронутую группу. Первая команда запускает 196 условий в одном процессе. Вторая повторяет их без компиляции и без чтения игровых файлов. Последняя добавляет смежные системы после серии правок.

```powershell
$b = "build/Windows/headless-x64"
python research/quick_coverage.py --build $b --case WHEELS --compile
python research/quick_coverage.py --build $b --case WHEELS
python research/quick_coverage.py --build $b --case WHEELS --case VEHICLE --compile
```

Имена `FLEET-03`, `DRIVE-04`, `DRIVE-09`, `DRIVE-11`…`14`, `SERVICE-07`, `SERVICE-08`, а также ID семейств WHEEL и GRIP выбирают общую группу. При нескольких `--case` повтор исключается. Для всей группы независимые программы выполняются параллельно до `--jobs` штук, по умолчанию четыре. Порядок внутри программы сохраняется. Ключ `--jobs 1` возвращает последовательный запуск. Ключ `--isolate` передаёт отдельные проверки CTest. Для одного условия подходит `ctest --test-dir $b -C Release -R '^wheels[.]half_abs$' --output-on-failure`.

## Короткие сцены с игровыми данными

Профиль строится один раз из своей проверенной редакции. Для каталога по умолчанию используется `.local/ref0/steam/lab13/game`. При другом расположении укажите корень с `king.exe` через `--data`. Запуску reHT2 достаточно профиля и данных. Без `--grip` остаётся доступен прежний продольный расчёт для сравнения со старыми сериями.

```powershell
$p = "$b/Release/reht2_delivery.exe"
$root = ".local/ref0/steam/lab13/game"
$tables = "../../ML/general/rignroll/game_kb/data/sch_decoded"
$profilePath = ".local/ref0/wave/steam.rhtg"
python research/probe_wheels.py --edition steam --data $root --out $profilePath
$a = @("--data",$root,"--goods","$tables/merchandise.txt","--offer","AUTO_MECCANO","21","--solo","--hud","--grip",$profilePath)
& $p @a --pilot --event cancel@2000
$keys = @("Num+") + (@("120 Up Centre") * 4) + (@("10 Down Left") * 10) + @("Num-")
$keys | & $p @a --wet --equipment 4096 --player
```

Для этих двух коротких сцен ожидается код 3 и событие `forfeited` в конце. `--grip` включает расчёт эксплуатации в `--solo` или `--race`. Маски 512 и 1024 выбирают дорожные и внедорожные шины, 4096 включает блок регулирования. `--wet` задаёт мокрую дорогу на весь опыт. Симулятор допускает разные материалы и влажность справа и слева.

Поле `wheels` выводит число треугольников, колёс и опор. В `touch`, `fallback`, `lock`, `spin`, `abs` и `traction` бит j относится к колесу j. `fallback` отмечает опору по касательной WAY при отсутствии подходящего треугольника. В `contacts[j]` последовательно записаны класс, нагрузка, предел сцепления и продольная сила в ньютонах, сжатие в миллиметрах, угловая скорость в мрад/с, угол вращения и поворот в мрад. Отдельно выводятся вертикальное смещение, тангаж, крен и доступное поперечное ускорение.

## Запись пакета после серии правок

На каждом из трёх уже настроенных каталогов используется один и тот же набор проб. Профиль во временном каталоге формируется независимо для каждого издания. Сценарий проверяет внешний каталог по умолчанию в `.local/ref0/{steam,gog}/lab13/game`.

```powershell
foreach ($arch in "x64","x86") {
    python research/quick_coverage.py --build "build/Windows/headless-$arch" --case WHEELS --compile --tables $tables --both --out ".local/ref0/wave/wheels-$arch.json"
    if ($LASTEXITCODE) { throw "wheels $arch" }
}
```

```bash
python3 research/quick_coverage.py --build build/Linux/headless --case WHEELS --compile --tables ../../ML/general/rignroll/game_kb/data/sch_decoded --both --local-copy --out .local/ref0/wave/wheels-linux.json
```

```powershell
python research/quick_coverage.py --merge .local/ref0/wave/wheels-x64.json .local/ref0/wave/wheels-x86.json .local/ref0/wave/wheels-linux.json
python research/quick_coverage.py --audit coverage/evidence/wheels-reht2.json --matrix
```

Объединение требует совпадения всех записанных чисел между платформами. Подпись отчёта, состав программ, набор опор и ячейки матрицы проверяются офлайн. Для изменения опорного профиля нужны отдельные измерения оригинала.
