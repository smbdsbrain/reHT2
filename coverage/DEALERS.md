# Продавцы и обмен автомобиля

Продолжение этой серии приведено в [торговле и выдаче](COMMERCE.md). Для заказа с расчётом платы и адреса используйте `--order-car` после вызова по рации. Ниже описана исходная проверка с заданной вручную платой.

[Матрица](README.md) · [Результаты](evidence/dealer-reht2.md) · [Компания](COMPANY.md) · [Проверка](../research/compare_dealers.py)

`dealer-v1` — безоконный режим `reht2_delivery`. Из него можно выбрать машину, оплатить заказ, отдельно выкупить его, сохранить состояние и выполнить оплачиваемую перевозку на купленном автомобиле. Для прямого обмена доступна отдельная команда. Входные файлы принадлежат пользователю, в пакет они не включены.

## Быстрый пример

В PowerShell из корня проекта после сборки `headless-x64`. Укажите через `HT2_STEAM` и `RIGNROLL` пути к предоставленной установке и базе. Подставьте отдельный каталог для пробных сохранений.

```powershell
$bin = "build/Windows/headless-x64/Release"
$t = Join-Path $env:RIGNROLL "game_kb/data/sch_decoded"
$work = ".local/ref0/wave/garage"
New-Item -ItemType Directory -Force $work | Out-Null
$inputs = @("--data",$env:HT2_STEAM,"--goods","$t/merchandise.txt","--vehicles","$t/evehicles.txt")
$shop = @("--garage","$t/vd.txt") + $inputs
$first = @("--owned","63","--opening-micro","40000000000")
& "$bin/reht2_inspect.exe" $env:HT2_STEAM --vehicles "$t/evehicles.txt" --dealers "$t/vd.txt"
& "$bin/reht2_delivery.exe" @shop @first --browse NNNNNNNNNN+
& "$bin/reht2_delivery.exe" @shop @first --reserve 72 120000000 --company-save "$work/order.rhtc"
& "$bin/reht2_delivery.exe" @shop --company-load "$work/order.rhtc" --collect --company-save "$work/truck.rhtc"
& "$bin/reht2_delivery.exe" @inputs --company-load "$work/truck.rhtc" --solo --pilot --offer AUTO_MECCANO 19 --company-save "$work/paid.rhtc"
& "$bin/reht2_delivery.exe" @shop --company-load "$work/paid.rhtc" --trade 63 --company-save "$work/returned.rhtc"
```

| Параметр | Действие |
|---|---|
| `--garage VD.txt` | Первый параметр команды. Выбирает режим сделок между рейсами. |
| `--owned ID --opening-micro N` | Новая сессия с машиной по номеру варианта EVEHICLES и балансом в миллионных долях. |
| `--company-load FILE` | Продолжение с ранее сохранённой машиной, балансом, персоналом и резервом. |
| `--browse KEYS` | Переход от первой позиции. `N` и `P` меняют модель и возвращают первую окраску, `+` и `-` меняют окраску внутри модели. Перебор циклический. |
| `--reserve ID FEE` | Зарезервировать вариант. Сразу списывается только явно заданная плата. Второй заказ при активном резерве отклоняется. |
| `--collect` | Выкупить зарезервированный вариант за разницу цен. При нехватке средств сохраняются заказ и прежняя машина. |
| `--trade ID` | Прямой обмен без платы за заказ. В текущем опыте обе машины целые, пустые, без дополнительных опций. |
| `--company-save FILE` | Записать RHTC v2, включая идентификатор машины, резерв и его оплаченную стоимость. Для обычных кадровых снимков без гаража по-прежнему пишется v1. |

`--offer` принимает **слот TECH**, а `--owned`, `--reserve` и `--trade` принимают **номер варианта EVEHICLES**. Номер строки VD относится к таблице имён. Идентификаторы отсчитываются от нуля. После загрузки с гаражом попытка начать рейс с чужим слотом отклоняется. Продолжить карьеру из файла v1 по-прежнему можно через [режим компании](COMPANY.md). В v1 нет сведений о собственной машине, поэтому гараж не угадывает её из баланса.

## Воспроизведение

```powershell
ctest --preset headless-x64 -L dealer --output-on-failure
ctest --preset headless-x64 -R company.flow.garage --output-on-failure
python research/compare_dealers.py --program "$bin/reht2_delivery.exe" --inspect "$bin/reht2_inspect.exe" --kb-data "$env:RIGNROLL/game_kb/data" --out .local/ref0/wave/dealer-x64.json
python tests/check_package.py build/Windows/cli-x64 --local --tables $t
```

Для Windows x86 используйте `headless-x86` и суффикс `x86`. Для проверки пакетов обеих редакций также задайте `HT2_GOG`. Для стенда нужны подготовленные срезы обеих редакций `lab13` или аналогичные с тем же паспортом через `--stage`. Порядок под WSL после сборки Linux и подготовки двух отчётов Windows приведён ниже.

```sh
bin=build/Linux/headless
python3 research/compare_dealers.py --program "$bin/reht2_delivery" --inspect "$bin/reht2_inspect" --kb-data "$RIGNROLL/game_kb/data" --cache --out .local/ref0/wave/dealer-linux.json
python3 research/compare_dealers.py --merge .local/ref0/wave/dealer-x64.json .local/ref0/wave/dealer-x86.json .local/ref0/wave/dealer-linux.json --out .local/ref0/wave/dealer-merged.json
```

`--cache` ускоряет только перебор вариантов при медленном доступе к файловой системе. Во временный каталог переносятся TECH, WAY, маркер редакции и текстовые таблицы со сверкой SHA-256. После завершения каталог удаляется. Сценарий с оплатой, гаражом и рейсом обращается к исходному срезу.

## Что требует сверки

`vd.txt` задаёт названия. Текущий список предложений выводится из совпадения ключа с вариантом и роли дальнобойщика. Индивидуальные списки по площадкам, цены подержанных машин, рынок конкурентов, адрес, время доставки, ограничение резерва, посредники и условия обмена с грузом остаются открытыми. Ставка 120 введена для проверки двух раздельных транзакций. Для равенства цены и денег используется ветвь с разрешением покупки. [Ранее зафиксированное противоречие](../docs/LOGIC.md#рация-и-продавцы) требует парной пробы Steam. Новых наблюдений за сделками оригинала в этой серии нет.
