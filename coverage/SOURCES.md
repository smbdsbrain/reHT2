# Где проверять предположения

Ключи из [матрицы](CASES.md) ссылаются на эту таблицу. Источник группы даёт контекст. Не каждая крайняя ситуация описана в нём. Для границ, отрицательных опытов и неизвестных причин нужен отдельный замер. Идентификаторы разделов соответствуют локальным экземплярам `king.chm`. Например, `4roi` означает `king4roi.htm`. В колонке справки сначала Steam, затем GOG.

| Ключ | Справка RU / EN или материал | Границы свидетельства |
|---|---|---|
| base | [P2](../docs/P2.md), [P3](../docs/P3.md), [P4](../docs/P4.md), [P5](../docs/P5.md), [P6](../docs/P6.md), [P7](../docs/P7.md) | Фактические внутренние проверки reHT2 |
| probe | [План опытов](README.md) | Поставленный вопрос, предположение не подтверждено |
| hIntro | 1caa / 1nzi | Цель карьеры, отрасль, лицензии, особые точки |
| hOrder | 04j7 / 04j7 | Диспетчер, приём, отмена, груз в пути, цистерны |
| hFirm | 090l / 3ibd | F4, диаграмма капитала, обмен и увольнение |
| hDealer | 0j8z / 50dv | Заказ, цвет, оплата услуги, риски |
| hTrade | 92es / 2563 | Обмен, выкуп, сцепка |
| hHire | 82cm / 686r | Договор, аванс, конкуренты |
| hHud | 976u / 2a9f | Постоянная панель и информационные экраны |
| hCB | 4roi / 1gdr | Классы абонентов и ветки переговоров |
| hRing | 64hc / 6jub | Приглашение, старт, круги, награда |
| hFuel | 688k / 6ag7 | АЗС, режимы, количество |
| hShop | 7y5y / 2exx | Ремонт, действие улучшений |
| hRoad | 3tcx / 404k | Пейджер, карта, события по дороге |
| hLevel | 7e05 / 7e05 | Параметры мира и начала игры |
| hInput | 646t / 3p64 | Настройка ввода |
| hKeys | 7tbr / 14c3 | Управляющие команды, расхождения раскладок |
| hCam | 2tdm / 4703 | Виды и движение камеры |
| hDevice | 2bqu / 8ygj | Контроллеры |
| hStart | 4nzq / 635h | Главное меню |
| hPause | 2qgb / 74ol | Пауза, сохранения, 911, звук и руль |
| hPlay | 6cpz / 004y | Запись и транспортные кнопки видеоповтора |
| hNet | 4lyo / 9qk2 | Сессия, участники, ведущий, старт |
| hVideo | 0zc3 / 0uk3 | Графические опции |
| hProfile | 7veg / 7veg | Игрок и идентичность |
| hInfo | 3kxi / 7fcc и 8po3 / 8po3 | Установка и авторы |
| mess | Локальные `mess.txt`, GOG строки 13–22, 25–51, 64–76, 97, 121–135, 192–194, 234–254, 256–298, 334 | Интерфейс, подписи действий, форматы и подсказки. Наличие текста не гарантирует показ |
| inv | [Генератор](../research/coverage_inventory.py), [срез](inventory.json), [схема B3D для сравнения](https://github.com/reRNR/RNRFileFormats/blob/f4890fda9f96644a75ee6d5dc70e17986bfc37c0/formats/ksy/hard_truck_2_b3d.ksy) | Рамки, идентификаторы и количество, без декодирования всех свойств |
| way | `ENV/*.way`, `MENV/dr.way`, `MTR/tr.way`, [сводка P2](../docs/P2.md) | Группы комнат, участки и имена RNOD |
| kb | `RIGNROLL/game_kb/data/{vehicles,vehicle_rig,evehicles,dealers,cargo,messages,names,upgrades,surface_grip,params}.json` | Производная база неизвестной редакции. Проверять отдельно для GOG и Steam |
| guide | [Игромания, руководство по игре](https://www.igromania.ru/article/348/Rukovodstvo_i_prohozhdenie_po_%27Dalnoboyschiki_2%27.html) | Ориентиры, маршруты, парковки, сомнительные места на кольце. Иная редакция возможна |
| atlas | [Дальнобойщики 2 в пяти картах](https://dtf.ru/id23924/81880-dalnoboishiki-2-v-pyati-kartah) | Кандидаты по рельефу и скрытым дорогам. Изображения не распространяются |
| fan | Локальная `knowledge_base/data/chat.db`, `chat_src=main`. № 21777, 21252, 44390, 51660, 52000, 44088, 52849, 44081, 10001, 11842 | Гипотезы о срезках, ИИ, трибунах, наградах, штрафах, нападениях и редких машинах. Проверить редакцию, моды и воспроизводимость |
| script | `script/{natives,runtime,evaluator}.cpp` | Обработчики и условия, вход от наблюдений. Защищённые сценарии не извлекались |
| scene | `truck/{scenery,world_objects,moving_bodies,moving_items,effects}.cpp`, `terrain/`, `marine/` | Видимость, подвижные предметы, рельеф, вода |
| vehicle | `truck/vehicle.cpp` строки 4006, 4452, 4577, 10571, 11428, 12194, 14784, `truck/{drivetrain,vehicle_engine,vehicle_physics,hitch_solver,force_feedback}.cpp` | Фары, приборы, пригодность, сцепка, управление и опоры |
| weather | `truck/weather.cpp` около 1476 и 1623 | Гроза и суточный свет |
| hud | `truck/helicopter.cpp` около 2730, 2794 и 6994, `truck/vehicle_setup.cpp` около 323 и 2548, `ai/ai_world.cpp` около 13672 и 13766, `ai/ai_drivers.cpp` около 279 | [Приборы, F3, тахометр и ближайшая лицензия](HUD.md). Другие окна — `truck/game_shell.cpp` около 7017, 11784, `truck/vehicle.cpp` около 4452 |
| rescue | `truck/vehicle.cpp` около 369, `truck/vehicle_setup.cpp` около 530 и 2865, `truck/vehicle_physics.cpp` около 1217, 3473, 3584 и 6646, `truck/game_shell.cpp` около 1238, 6557 и 8133, `truck/helicopter.cpp` около 7132 | [Измерения 911 и ресурса](RESCUE.md), поля anm, расход по оборотам, пробег, шины и ветви оплаты |
| power | `truck/drivetrain.cpp` около 10–83, `truck/vehicle_setup.cpp` около 323, 2355, 2548–2857 и 2932, `truck/vehicle_physics.cpp` около 1661, 2354, 3427–3507, 3584 и 6610–6652 | [Передачи, тяга, сопротивления и износ](POWER.md). Численные поля сверены с TECH и наблюдениями [HUD](evidence/power-original.md) |
| radar | `truck/helicopter.cpp` около 2047–2055 и 6845–6899, `ai/ai_world.cpp` около 18273, узлы `ch.b3d` действия 30 | [Стационарные радары](evidence/power-original.md), направление, таймер и тарифы. Проверенная ветвь ограничена первым списанием |
| map | `truck/game_shell.cpp` около 10683, `ai/road_graph.cpp` | Построение дорожной карты и графа |
| cuts | [Условия видимости и геометрия](evidence/shortcuts-original.md), [проверки](evidence/shortcuts-reht2.md), `ai/ai_world.cpp` в точках привязки, построения графа и отслеживания игрока | Сопоставление двух оригинальных исполняемых файлов и независимый проход WAY. Границы открытия в движении, следы вне графа и роли водителей требуют динамического контроля |
| radio | [game_shell.cpp, 9139–9319](https://github.com/KudryavtsevDmitry/ht2-rev/blob/53627ed25560a0958b5c5a4525dde652bb2a8ed3/src/truck/game_shell.cpp#L9139-L9319) | Обработка ответов, пять категорий, фильтр и ближайший кандидат |
| negotiation | [ai_world.cpp, 9152–9302](https://github.com/KudryavtsevDmitry/ht2-rev/blob/53627ed25560a0958b5c5a4525dde652bb2a8ed3/src/ai/ai_world.cpp#L9152-L9302), там же 13411–13503, 17960–17996 и 19910–19937, `ai/cargo_orders.cpp` 139–151, `truck/game_shell.cpp` 8386–8477 и 9140–9235 | Расчёт предложения, смена темпа, штраф и исключение соперника. Сопоставлены с `mess.txt` Steam 236–237 и GOG 245–246. [Неопределённости](evidence/negotiation-reht2.md) |
| ring | [Данные DR и условия в двух версиях](evidence/ring-original.md), [проверки](evidence/ring-reht2.md), `truck/vehicle.cpp` около 4176, `truck/helicopter.cpp` около 6481 и 6806, `ai/ai_world.cpp` около 13064, 16698, 17909, 18788, 18814 и 24578 | Объявление, вход, старт, точки ИИ и игрока, финиш, награда. Порядок при ничьей и физическая блокировка до старта требуют наблюдения |
| stations | [Список услуг и геометрия Steam и GOG](evidence/stations-original.md), [проверки](evidence/stations-reht2.md), `truck/game_shell.cpp` и `truck/helicopter.cpp` | Состав, цены, подача топлива, ремонт и оборудование. Динамика оплаты в оригинале открыта. |
| devices | [Поля и константы](evidence/devices-original.md), [отчёт](evidence/devices-reht2.md), [стенд](../research/probe_devices.py) | Приборы, защита, кабина и прогресс повреждений, сканер, вода и пожар. Расхождение с подсказкой hShop сохранено. |
| wheels | [Исходные данные](evidence/wheels-original.md), [проверки](evidence/wheels-reht2.md), [чтение](../research/probe_wheels.py) | TECH, TRUCKS и поверхности ENV. Роли опор, таблицы шин, раздельные ослабления для кузова и груза. |
| depots | [Снимки и структура](evidence/depots-original.md), [проверки](evidence/depots-reht2.md), [считывание](../research/probe_depots.py) | 133 сохранения F8, 29 записей городов, 96 предложений в каждом снимке, WAY и B3D. Данные не задают последовательность следующего розыгрыша. |
| manifest | [Накладные и правила](evidence/manifest-original.md), [проверки](evidence/manifest-reht2.md), [индекс пар](pairs.json), [стенд](../research/probe_manifest.py) | Совместимость по TECH, грузам и наблюдавшемуся ассортименту. Прямых записей оригинала с двумя активными накладными пока нет. |
| hitch | [Сцепка](evidence/hitch-original.md), [проверки](evidence/hitch-reht2.md), [стенд](../research/probe_hitch.py) | Значения в двух king.exe, привязки TECH и TRUCKS, каталог EVehicles. Динамика и поведение с грузом проверены в reHT2. |
| oil | [Оригиналы](evidence/oil-original.md), [проверки](evidence/oil-reht2.md), [стенд](../research/probe_oil.py) | Объявления из F8, восемь чисел в двух king.exe и объекты TECH, WAY, B3D. Выгрузка и пожар проверены в reHT2. |
| streak | [Эталоны](evidence/streak-original.md), [проверки](evidence/streak-reht2.md), [стенд](../research/probe_streak.py) | Условия подбора и начисления в двух исполняемых файлах, четыре стартовых состава по F8 и независимая проверка по таблицам машин. |
| firm | [Распределение в F8](evidence/firm-original.md), [проверки](evidence/firm-reht2.md), [стенд](../research/probe_firm.py) | Полные списки водителей с прицепами, доли по TECH, порог 51 %, ставки, расторжение договора и подбор соперников в обеих редакциях. |
| visual | [Внешние деревья и архивы](evidence/atlas-original.md), [отчёт](evidence/atlas-reht2.md), [независимый читатель](../research/probe_visual.py) | 45 сцен, привязка всех материалов, 43 слота, 28 кабин и команды кадра |
| dispatch | [Работа в одном мире](DISPATCH.md), [источники](evidence/road-fleet-original.md), [проверки](evidence/road-fleet-reht2.md) | События складов и стоянок, порядок погрузки, переходы между заказами и расчёты автопарка. |
| continuity | [Продолжение карьеры](CONTINUITY.md), [источники](evidence/continuity-original.md), [проверки](evidence/continuity-reht2.md) | Обмен дорожными журналами между сборками, подъезд к продавцу, передача машины и первый самостоятельный выезд. |
| handover | [Обмен кабинами в пути](HANDOVER.md), [источники](evidence/handover-original.md), [проверки](evidence/handover-reht2.md) | Переключение между грузовиками, передача накладных, служебный пробег, возврат в кабину и сравнение журналов. |
| field | [Гонка после обмена](FIELD.md), [источники](evidence/field-original.md), [проверки](evidence/field-reht2.md) | Резервные участники, финиш и расчёт при передаче рейса, сделки по рации и восстановление соревнования. |
| sound | [Справки и секция SOUNDFILES](evidence/soundscape-original.md), [отчёт](evidence/soundscape-reht2.md), [стенд](../research/probe_soundscape.py) | Эффекты на дороге, плеер на пользовательских метках, профиль и сила на руле. Аппаратные измерения остаются открыты |
| menu | [Различия справок Steam и GOG](evidence/menu-original.md), [проверки](evidence/menu-reht2.md), [стенд](../research/probe_menu.py) | Начало игры и продолжение, раскладки, клавиши, ручная КПП, выбор варианта, управление и расчёты на станциях. Поведение издательских версий в этой серии не измерялось. |
| lamps | [Сигналы тормоза и прицепа](evidence/lamps-reht2.md), [источники](evidence/lamps-original.md) | Совместная работа B и T, ограничение времени индикации и восстановление ввода. |
| shift | [Смена водителя](SHIFT.md), [источники](evidence/shift-original.md), [проверки](evidence/shift-reht2.md) | Сохранения и наблюдения услуг, внешние данные двух редакций и повтор управления в reHT2. |
| journey | [Заказ в мире](JOURNEY.md), [первичные данные](evidence/journey-original.md), [стенд](evidence/journey-reht2.md) | Условия погрузки 0302 в сохранениях двух редакций. Поведение управления, камеры и расчёта 0104 проверяется внутри reHT2. |
| roam | [Загрузка регионов и дорожные пробы](ROAM.md), [данные](evidence/roam-original.md), [проверки](evidence/roam-reht2.md), [читатель](../research/probe_roam.py) | Независимая сверка WAY и B3D, связи комнат, проезд по мосту, тоннелю и через АЗС. Статус internal. |
| climate | [Погода в файлах игры](evidence/weather-original.md), [проверки](evidence/weather-reht2.md), [стенд](../research/probe_weather.py) | Восемь секций, часы, осадки, дорога, свет, стекло и звук |
| sales | [Измерения торговли](evidence/commerce-original.md), [проверки](evidence/commerce-reht2.md), [стенд](../research/probe_commerce.py) | Цены выкупа, доставка, мошенничество и документы автомобиля |
| street | [Проверка констант](evidence/intervention-original.md), [проверки](evidence/intervention-reht2.md), [стенд](../research/probe_intervention.py) | Досмотр и розыск, услуги по рации, угроза и защита |
| fines | [Данные двух редакций](evidence/law-original.md), [проверки](evidence/law-reht2.md), [стенд](../research/probe_law.py) | Условия взысканий, обе ветви светофора и столкновения разных участников |
| encounter | [Границы наблюдений](evidence/encounter-original.md), [проверки](evidence/encounter-reht2.md), [стенд](../research/probe_encounter.py) | Общая дорога, повреждения двух грузов, профили и быстрый слот |
| swap | [Правило смены места](evidence/swap-original.md), [проверки F4](evidence/swap-reht2.md), [стенд](../research/probe_swap.py) | Обмен в пути, управление машиной сотрудника и RHTC v12 |
| haulage | [Накладные F8](evidence/haulage-original.md), [переходы карьеры](evidence/haulage-reht2.md), [стенд](../research/probe_haulage.py) | Продолжение перевозки после оплаты игрока, выбор следующей работы, расход, расчёт, локальное движение и RHTC v11 |
| economy | [Счета F8 и сроки](evidence/economy-original.md), [проверки](evidence/economy-reht2.md), [стенд](../research/probe_economy.py) | Долг и повторная проверка, денежный аванс, расходы на движение водителей, лицензии и найм в других компаниях. |
| orders | [ai_world.cpp](https://github.com/KudryavtsevDmitry/ht2-rev/blob/53627ed25560a0958b5c5a4525dde652bb2a8ed3/src/ai/ai_world.cpp#L3868) около 258, 3868, 4922, 4949, 10831, `ai/ai_drivers.cpp` около 1268, `ai/cargo_orders.cpp` | Дистанция, заказы, прицепы и прибытие участников |
| retrace | [ai_world.cpp, 16877–16893](https://github.com/KudryavtsevDmitry/ht2-rev/blob/53627ed25560a0958b5c5a4525dde652bb2a8ed3/src/ai/ai_world.cpp#L16877-L16893), там же 16686 и 19917 | Условное изменение точки пути относительно игрока. Причина движения 80 на юг в [REF-24](evidence/north-original.md) остаётся неизвестной |
| navigation | [Формат и срезы](evidence/navigation-original.md), [проверка](../research/compare_navigation.py), `ai/ai_drivers.cpp` около 593 и 2270, `ai/ai_world.cpp` около 5835 и 12930 | Гипотеза об отрицательном остатке пути в SBLK и двух видах записей DSST проверена на одном заказе. Период пересчёта и выбор маршрута открыты |
| position | [Измерения F8](evidence/rank-original.md), [проверка](../research/compare_rank.py), `ai/ai_drivers.cpp` около 1624 и `ai/ai_world.cpp` около 17264 и 17364 | Место и состав в сохранении, возможная задержка при близком следовании. Удержание не проверено на оригинале |
| rejoin | [Активные матрицы кабины](evidence/rejoin-original.md), [проверка](../research/compare_rejoin.py), [границы движения](evidence/activity-original.md), `ai/ai_drivers.cpp` около 1590 и `ai/ai_world.cpp` около 12753, 19341 и 21384 | Отдельная физическая поза и положение на дороге, гипотеза о захвате соседней полосы по курсу. Радиус и момент переключения требуют отдельного замера |
| activity | [Дистанции в F8](evidence/activity-original.md), [показания ANM](evidence/rival-use-original.json), [стенд](../research/compare_activity.py) | Признак физического движения на 585 срезах. Из двух соседних снимков нельзя получить точное время переключения и непрерывный пробег |
| freight | [Накладные F8](evidence/orders-original.md), пользовательские `vehicle.tech`, `ENV/*.way`, `game_kb/data/sch_decoded/merchandise.txt` и [проверка](../research/compare_orders.py) | В четырёх сериях проверены 20 ключей грузов. Порядок товаров взят из таблицы, ключ машины связан с TECH через `evehicles.json`. Происхождение остальных строк в каждой редакции требует сверки. |
| traffic | [Ремонт, смена события и катки](evidence/roadworks-original.md), [Трафик F8](evidence/traffic-original.md), [полицейские патрули](evidence/patrol-original.md), [495 пар позиций](evidence/traffic-paths-reht2.md), [проверки](evidence/traffic-reht2.md), `ai/{ai_traffic,ai_task,route_search,road_graph}.cpp` | Роли, состав, цели и сменяемость потока. Наблюдается состояние срезов, точный момент решения о манёвре неизвестен |
| dealers | `truck/game_shell.cpp` около 7522 и 8388, `ai/ai_world.cpp` около 5048 | Экран предложения и позиции продавцов |
| drivers | [ai_drivers.cpp, 2346–2401](https://github.com/KudryavtsevDmitry/ht2-rev/blob/53627ed25560a0958b5c5a4525dde652bb2a8ed3/src/ai/ai_drivers.cpp#L2346-L2401), там же 2019, Player_ExpireLicences и [ai_world.cpp, 5073–5083](https://github.com/KudryavtsevDmitry/ht2-rev/blob/53627ed25560a0958b5c5a4525dde652bb2a8ed3/src/ai/ai_world.cpp#L5073-L5083) | Найм, смена управления, лицензии и назначение проверки банкротства |
| law | [Пороги, роли и 304 снимка F8](evidence/patrol-original.md), `ai/ai_world.cpp` около 3794 и 12641, `truck/{helicopter,copter_step}.cpp` | Состояние мафии, штрафы и полёт. Для полиции отдельно проверены условия приоритета и дальнего хода, момент включения сигнала требует наблюдений |
| persist | `ai/ai_drivers.cpp` около 1541 и 1801, `ai/ai_saveload.cpp` | Группы сохраняемых полей |
| sound | `sound/{directsound,sound_gate,timer}.cpp` | Категории событий и время. В индекс не входят аудиозаписи |

Все относительные пути к реконструкции даны от [ht2-rev/src](https://github.com/KudryavtsevDmitry/ht2-rev/tree/53627ed25560a0958b5c5a4525dde652bb2a8ed3/src) на ревизии из [refs.json](../research/refs.json). Для локальной проверки открой `.refs/ht2-rev/src/` и найди функцию по имени или указанному диапазону строк. [openHT2](https://github.com/LakoMoor/openHT2/tree/44d7ca688e419fa7621dd4be93a3c4dcee88660d/crates/ht2-sim/src) даёт независимые варианты разбиения на компании, заказы, соревнования, приборы и полицию. Ни одна реконструкция не заменяет контрольный запуск издательской версии. Материалы и ограничения перечислены в [PROVENANCE](../PROVENANCE.md).
| pursuit | [Модели, сообщения и числа](evidence/pursuit-original.md), [проверки](evidence/pursuit-reht2.md), [методика](PURSUIT.md) | Полицейские, вертолёт, нападение, опрокидывание, помощь и непрерывность управления. Поведение проверено внутри движка |
| roadside | [Снимки и числа](evidence/roadside-original.md), [проверки](evidence/roadside-reht2.md), [стенд](ROADSIDE.md) | Объекты у дорог, подбор, сцепка, сроки, стоимость пути и повтор управления. Для цены, лицензий и динамики нужны новые наблюдения |
| access | [Снимки и числа](evidence/access-original.md), [проверки](evidence/access-reht2.md), [стенд](ACCESS.md) | Алмазный, охрана и грузы, рельеф и вода. Отдельно записана разница высоты WAY на подъезде к складу и в одной скрытой точке |
| video | [Оригинальные команды](evidence/video-original.md), [проверки](evidence/video-reht2.md), [стенд](VIDEO.md) | Кнопки и ступени скорости. Запись RHTV и показ собственной сцены проверяются отдельно от оригинальных файлов TR |
| sport | [Установки и правила](evidence/sport-original.md), [проверки](evidence/sport-reht2.md), [стенд](SPORT.md) | Геометрия MENV, MTR, MTB, пороги и порядок мест. Матчи и UDP относятся к reHT2 |
| display | [Шрифты, RAW и режимы](evidence/display-original.md), [проверки](evidence/display-reht2.md), [стенд](DISPLAY.md) | Значения из двух установок. Графический вывод проверен в reHT2 на трёх платформах |
| population | [Автопарк, прицепы и рейсы](evidence/population-original.md), [проверки](evidence/population-reht2.md), [стенд](POPULATION.md) | Две серии F8 на редакцию, четыре версии TRUCKS, рантайм и скрытые кадры |
| relay | [Смена кабин с полуприцепом](evidence/relay-original.md), [проверки](evidence/relay-reht2.md), [стенд](RELAY.md) | Девять предложений, настройки сцепок, расчёты и две редакции данных |
| tail | [Габариты и сцепки](evidence/tail-original.md), [проверки](evidence/tail-reht2.md), [стенд](TAIL.md) | Полуприцеп в столкновении, движение в потоке, грузы и перенос состояния |
| crossing | [Условия](evidence/crossing-original.md), [проверки](evidence/crossing-reht2.md), [стенд](CROSSING.md) | Маршрут через четыре участка, рация, преследование и срок. Отдельно обмен RHTM с интерактивной картой. |
| onboard | [Первичные наблюдения](evidence/onboard-original.md), [проверки](evidence/onboard-reht2.md), [стенд](ONBOARD.md) | Диапазон скорости, клавиши и F3 оригиналов. Геометрия седла и показания движка проверяются отдельно. |
| competition | [Первичные наблюдения](evidence/competition-original.md), [проверки](evidence/competition-reht2.md), [стенд](COMPETITION.md) | Справка и проверка занятости, две серии F8 для каждой редакции, собственные правила выбора машины и стратегия развития. |
