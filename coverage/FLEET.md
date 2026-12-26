# Сопоставление активных слотов с корнями моделей

[Матрица](README.md) · [Проверки автопарка](CASES.md#fleet) · [Проверки объектов](TYPES.md)

Таблица пересчитывается из inventory.json. Номера отсчитываются от нуля. Слот 00 открывается по TECH.00. Для корня с номером N ключом будет TRUCK.COMMON.TRUCKS.N или CAB.COMMON.CABINES.N с четырьмя цифрами. Первые два столбца получены из TECH. Связь с корнем TRUCKS проверена по точному имени. Опоры Wheel и дополнительные AddWheel определены по именам корней типа 24 и сверены [на стенде](WHEELS.md). Для Booth взято поле cockpit_space_name, для Cab проверено совпадение prefix_cab с суффиксом CabSpace. Знак ∅ означает отсутствие точного совпадения. М и К дают длины списков модулей и колёс рига. Они не определяют число реальных осей или опор.

| Слот | Узел | TRUCKS | Booth в TRUCKS | Cab в CABINES | М | К из KB | Опоры | AddWheel | Категория KB под вопросом |
|---|---|---|---|---|---:|---:|---:|---:|---|
| 00 | Gazelle | 2298 | GazelleBoothSpace → 0362 | Gazel → 0004 | 2 | 4 | 4 | 0 | lorry |
| 01 | Gazelle1C | 2299 | Gazelle1CBoothSpace → 0373 | Gazel → 0004 | 2 | 4 | 4 | 0 | lorry |
| 02 | Offroad | 2295 | OffroadBoothSpace → 0320, 0321 | Offroad → 0036, 0037 | 2 | 4 | 4 | 0 | lorry |
| 03 | Pickup | 2296 | PickupBoothSpace → 0335, 0336 | Pickup → 0033, 0034, 0035 | 2 | 4 | 4 | 0 | lorry |
| 04 | Patrol | 2297 | PatrolBoothSpace → 0350 | Patrol → 0031, 0032 | 2 | 4 | 4 | 0 | lorry |
| 05 | Cayman | 2294 | CaymanBoothSpace → 0307 | Scorpion → 0025, 0026 | 2 | 4 | 4 | 0 | lorry |
| 06 | BmwM5 | 2293 | BmwM5BoothSpace → 0296 | BMW → 0027, 0028 | 2 | 4 | 4 | 0 | lorry |
| 07 | BmwM5police | 2292 | BmwM5policeBoothSpace → 0285 | BMWpolice → 0029, 0030 | 2 | 4 | 4 | 0 | lorry |
| 08 | Bus | 3588 | BusBoothSpace → 0781 | Mercedes → 0011, 0012 | 2 | 0 | 4 | 0 | lorry |
| 09 | Marera | 3587 | MareraBoothSpace → 0767 | Marera → 0038, 0039 | 2 | 0 | 4 | 0 | lorry |
| 10 | Megan | 3590 | MeganBoothSpace → 0809 | Megan → 0040, 0041 | 2 | 0 | 4 | 0 | lorry |
| 11 | Mini | 3586 | MiniBoothSpace → 0753 | Mini → 0042, 0043 | 2 | 0 | 4 | 0 | lorry |
| 12 | Oka | 3591 | OkaBoothSpace → 0823 | Oka → 0044, 0045 | 2 | 0 | 4 | 0 | lorry |
| 13 | Van | 3592 | VanBoothSpace → 0837 | Van → 0046, 0047 | 2 | 0 | 4 | 0 | lorry |
| 14 | Avensis | 3593 | AvensisBoothSpace → 0851 | Avensis → 0048, 0049 | 2 | 0 | 4 | 0 | lorry |
| 15 | Volga | 3594 | VolgaBoothSpace → 0865 | Volga → 0050, 0051 | 2 | 0 | 4 | 0 | lorry |
| 16 | Fiat | 3595 | FiatBoothSpace → 0879 | Fiat → 0052, 0053 | 2 | 0 | 4 | 0 | lorry |
| 17 | Sobol | 2300 | SobolBoothSpace → 0384 | Gazel → 0004 | 3 | 4 | 4 | 0 | tractor |
| 18 | ScaniaR | 3171 | ScaniaRBoothSpace → 0437 | Scania → 0007 | 6 | 0 | 4 | 0 | tractor |
| 19 | KamazR | 3170 | KamazRBoothSpace → 0414 | Kamaz → 0005 | 6 | 0 | 6 | 0 | tractor |
| 20 | RenaultR | 3169 | RenaultRBoothSpace → 0397 | Reno → 0006 | 6 | 0 | 6 | 0 | tractor |
| 21 | ZilR | 3172 | ZilRBoothSpace → 0452 | Zil → 0021, 0022 | 6 | 0 | 6 | 0 | tractor |
| 22 | MercedesR | 3173 | MercedesRBoothSpace → 0468 | Mercedes → 0011, 0012 | 6 | 0 | 6 | 0 | tractor |
| 23 | VolvoR | 3174 | VolvoRBoothSpace → 0483 | Volvo → 0009 | 5 | 0 | 4 | 0 | tractor |
| 24 | DafR | 3175 | DafRBoothSpace → 0496 | Mack → 0010 | 6 | 0 | 4 | 0 | tractor |
| 25 | StormR | 3176 | StormRBoothSpace → 0516 | Storm → 0008 | 4 | 0 | 4 | 4 | tractor |
| 26 | Renault | 0889 | RenaultBoothSpace → 0112 | Reno → 0006 | 10 | 4 | 4 | 0 | trailer |
| 27 | Freightliner | 0886 | FreightlinerBoothSpace → 0059 | Freightliner → 0019, 0020 | 10 | 4 | 4 | 0 | trailer |
| 28 | Scania | 0888 | ScaniaBoothSpace → 0097 | Scania → 0007 | 7 | 4 | 4 | 0 | trailer |
| 29 | Mack | 0891 | MackBoothSpace → 0149 | Daf → 0017, 0018 | 8 | 6 | 6 | 0 | trailer |
| 30 | Kenworth | 0890 | KenworthBoothSpace → 0127 | Kenworth → 0015, 0016 | 6 | 6 | 6 | 0 | trailer |
| 31 | Kamaz | 0887 | KamazBoothSpace → 0074 | Kamaz → 0005 | 15 | 6 | 6 | 0 | trailer |
| 32 | Zil | 0885 | ZilBoothSpace → 0044 | Zil → 0021, 0022 | 10 | 4 | 4 | 0 | trailer |
| 33 | Peterbilt | 0892 | PeterbiltBoothSpace → 0171 | Peterbilt → 0013, 0014 | 8 | 6 | 6 | 0 | trailer |
| 34 | Daf | 0893 | DafBoothSpace → 0191 | Mack → 0010 | 11 | 4 | 4 | 0 | trailer |
| 35 | Mercedes | 0894 | MercedesBoothSpace → 0211 | Mercedes → 0011, 0012 | 7 | 4 | 4 | 0 | trailer |
| 36 | Volvo | 0895 | VolvoBoothSpace → 0224 | Volvo → 0009 | 7 | 4 | 4 | 0 | trailer |
| 37 | Storm | 0896 | StormBoothSpace → 0237 | Storm → 0008 | 3 | 8 | 4 | 4 | trailer |
| 38 | International | 0897 | InternationalBoothSpace → 0257 | International → 0023, 0024 | 8 | 5 | 6 | 0 | trailer |
| 39 | STrailerM | 3404 | STrailerMBoothSpace → 0560 | STrailerM → ∅ | 1 | 0 | 2 | 4 | helicopter |
| 40 | STrailerStorm | 3405 | STrailerStormBBoothSpace → ∅ | STrailerStorm → ∅ | 1 | 0 | 2 | 2 | helicopter |
| 41 | STrailerT | 3403 | STrailerPBoothSpace → 0534 | STrailerT → ∅ | 1 | 0 | 2 | 4 | helicopter |
| 42 | STrailerP | 3402 | STrailerPBoothSpace → 0534 | STrailerP → ∅ | 1 | 0 | 2 | 4 | helicopter |

При нескольких кандидатах проверить все экземпляры, их тип и родителя. Нельзя разрешать неоднозначную связь выбором первого имени. Классификацию KB нельзя напрямую переносить в симуляцию. См. [разбор расхождений](../docs/LOGIC.md#fleet).
