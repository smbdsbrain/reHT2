# <img src="site/badge.svg" alt="reHT2" width="216">

**reHT2** — открытый движок для «Дальнобойщиков 2» (Hard Truck 2 / King of the Road). Мы заново пишем игровую логику на C++17. Наша цель — воспроизвести на разных платформах управление грузовиком, поведение соперников и экономику оригинала.

[Матрица совместимости](https://smbdsbrain.github.io/reHT2/) · [Как помочь](CONTRIBUTING.md) · [План разработки](ROADMAP.md) · [WTFPL v2](LICENSE)

## Что уже работает

**Свободная поездка** доступна на Windows и Linux. В меню можно выбрать машину, настроить управление и погоду.

**Карьера пока экспериментальная.** Можно брать заказы, покупать машины и нанимать водителей. Для [запуска карьеры](coverage/MENU.md#запуск) нужны дополнительные таблицы и список предложений складов. Импортёр их не создаёт.

**Насколько близко к оригиналу?** В двух рейсах до Горного у reHT2 и [оригинала из Steam](https://smbdsbrain.github.io/reHT2/#id=REF-15) совпали место на финише, сохранность груза и оплата. В обоих [сравнениях с GOG](https://smbdsbrain.github.io/reHT2/#game=gog&id=REF-15) reHT2 завысил выплату. Для русского CD 8.0 пока проверили импорт и короткую поездку.

## Быстрый старт

**Хотите помочь без копии игры?** [Запустите тесты рации](CONTRIBUTING.md#проверить-код) или [улучшите карточку](CONTRIBUTING.md#улучшить-карточку).

Для поездки нужна ваша копия игры. Модели, текстуры, звуки и музыка в репозиторий не входят. Скачайте исходники reHT2 через **Code → Download ZIP**, распакуйте архив и откройте папку с `CMakeLists.txt` в терминале.

### 1. Подключите данные

Нужен Python 3.9+. Выберите **одну** команду и подставьте свой путь. В Linux используйте `python3`.

```sh
python tools/import_game.py steam "путь к папке игры в Steam"
python tools/import_game.py gog "путь к папке игры в GOG"
python tools/import_game.py cd "путь к диску.iso"
```

Скрипт скопирует данные в `.local/game/` и оставит оригинал без изменений. Ниже показан запуск для Steam. Для GOG или CD подставьте `.local/game/gog` или `.local/game/cd`.

### 2. Соберите и запустите движок

Нужны CMake 3.21+, компилятор C++17 и [библиотеки SDL2, EGL и OpenGL ES 2.0](docs/P4.md#окно-и-графические-тесты).

**Windows x64** · PowerShell и Visual Studio 2022 с поддержкой C++

```powershell
cmake --preset gles-x64
cmake --build --preset gles-x64 --target reht2_trip --parallel 4
.\build\Windows\gles-x64\Release\reht2_trip.exe --data .local/game/steam --menu
```

**Linux**

```sh
cmake --preset gles
cmake --build --preset gles --target reht2_trip --parallel 4
./build/Linux/gles/reht2_trip --data .local/game/steam --menu
```

В меню «Игра» выберите машину и нажмите «Начать поездку». Стрелки управляют машиной, **F1** показывает клавиши, **F5** открывает рацию.

---

[Сообщить о расхождении](https://github.com/smbdsbrain/reHT2/issues/new?template=observation.md) · [Подключение данных](docs/PUBLISHING.md) · [Справочник команд](docs/GUIDE.md) · [Архитектура](ARCHITECTURE.md) · [Происхождение материалов](PROVENANCE.md)

Собственный код reHT2 распространяется по [WTFPL v2](LICENSE). Условия оригинальной игры и сторонних компонентов сохраняются.
