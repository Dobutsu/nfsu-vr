# NFSU VR: наш форк

Форк [DR-89/nfsu-vr](https://github.com/DR-89/nfsu-vr) (база `a75d5c3`, v0.6.0-preview.1, 2026-11-06).
Отдельный проект с 2026-11-29. До этого работа шла в Wheel VR (`~/orca/projects/Wheel VR`, этап 3 в его `PLAN.md`).

**Цели:**
1. Руль Logitech G923 PS проводом к Quest 3: оси, педали, кнопки, FFB.
2. Дальнейшее развитие порта на Quest 3 (своя производительность и удобство), по мере надобности.

Драйвер и библиотека остаются в Wheel VR: SDL3-патч, `lg4ff-hid` ([Dobutsu/lg4ff-hid](https://github.com/Dobutsu/lg4ff-hid)).
Здесь только то, что относится к игре.

## Что есть

| Что | Где | Статус |
|---|---|---|
| SDL2 `release-2.32.10` с lg4ff-драйвером G29/G923 | `patches/sdl2-g923-lg4ff.diff` | в игре на Quest 3 проверено 2026-11-24 |
| Патч официального APK v0.6.0: `libSDL2.so` + импортёр из исходника | `tools/nfsu-wheel/build.sh` → `build/wheel/NFSU-VR-wheel.apk` | то же |
| Интеграция `lg4ff-hid` на стороне игры | ветка `usb-racing-wheel`, PR [DR-89/nfsu-vr#2](https://github.com/DR-89/nfsu-vr/pull/2) | собирается, юнит-тест проходит, на шлеме не запускалась |
| Официальные APK (0.3.0, 0.6.0) и `game-manifest.json` | `build/release/` (не в git) | |
| Релиз с рулём `v0.6.0-wheel.1` (pre-release, 2026-11-29) | [Dobutsu/nfsu-vr releases](https://github.com/Dobutsu/nfsu-vr/releases/tag/v0.6.0-wheel.1), тег на `49d3664`, APK = установленный на шлеме 24.11 (`build/wheel/NFSU-VR-wheel-2026-11-24-installed.apk`, sha256 `782e17f4…`) | опубликован, пост в Telegram - черновик в Избранном |
| Релиз `v0.6.0-wheel.2` (pre-release, 2026-11-30): `wheel.1` + импортёр HDD-копий | [releases](https://github.com/Dobutsu/nfsu-vr/releases/tag/v0.6.0-wheel.2), APK sha256 `f28c7dcb…`, отличается от `wheel.1` только `classes4.dex` | на шлеме проверено (см. «Импорт HDD-копий») |

Проверено в игре через сборку `tools/nfsu-wheel`: руль с компенсацией 24 % deadzone, ограничение поворота по
настройке игры (900°), педали, лепестки, кнопки, Options/Share, камера на R3, вибрация игры трясёт руль (rumble -> constant force), автоцентровка.
Раскладка (нумерация G29): 0 Cross, 1 Square, 2 Circle, 3 Triangle, 4 правый лепесток, 5 левый, 6 R2, 7 L2,
8 Share, 9 Options, 10 R3, 11 L3, 19 плюс, 20 минус, 23 Enter, 24 PS.

`build.sh` сам скачивает APK релиза (`gh release download`), проверяет sha256, клонирует SDL в
`build/wheel/SDL2` и каждый раз накладывает патч заново. Запуск только через
`~/orca/projects/mac-build-lock.sh run "nfsu-vr: wheel APK" -- tools/nfsu-wheel/build.sh`.
Подпись не официальная: официальный APK придётся удалить, вместе с ним пропадут импортированные данные.

## Шаги

- [x] 1. Руль в официальном APK через наш `libSDL2.so` (2026-11-24).
- [x] 2. PR в upstream с интеграцией на стороне игры (2026-11-24, ждёт ревью).
- [x] 3a. Сборка из исходников на Маке (2026-11-30). Наш `default.xbe` из HDD-архива отличается от розничного
      полями сертификата и одним байтом кода (jge после DVD-проверки -> jmp, 0x1556A7). Подписанный SHA-1 секции
      `.text` это доказывает: `tools/xbe_identity.py <xbe> --restore <out>` откатывает байт, и все 10 секций
      совпадают с розничными дайджестами. Проверка в `inspect_game.py`, `patch-vr-timing.py` и
      `make-steering-fixture.py` теперь по дайджестам секций, а не по sha256 файла. Сборка:
      `.venv/bin/python tools/regen.py game`, затем `tools/build-quest.sh --keystore ~/.android/wheelvr-debug.keystore`
      (обе через `mac-build-lock.sh`). Набор функций и экспортов `libnfsu1_quest.so` совпадает с официальным v0.6.0
      (15681 символ), APK подписан тем же ключом, что колёсная сборка. На шлеме ещё не запускалась.
- [ ] 3b. Сборка ветки `usb-racing-wheel` из исходников и проверка на шлеме (SDL с патчем lg4ff).
- [ ] 4. FFB: центровка от скорости и демпфер, потом удары из Xbox-вибрации (`quest_haptics.h`), потом
      self-aligning torque из физики машины (структуры авто в рекомпилированном коде, см. `FEATURE_PARITY.md`).
- [ ] 5. Виртуальный руль в кокпите синхронно с физическим.

## Импорт HDD-копий (2026-11-30)

Жалоба: `v0.6.0-wheel.1` не принимает `Need For Speed Underground.7z` (наш архив из Downloads). Две причины:
- в архиве 386 файлов из 417 манифеста: нет 8 чужих языков, 13 локалей `MEMCARD`, речи FR/DE/IT/ES в `SOUND`,
  роликов `MOVIES/NFL.mad`, `SSX.mad`. `inspect()` требовал все 417 -> «No complete Xbox USA game data found»;
- его `default.xbe` (`cdd562ff…`) не розничный и не `be08944f` (тот на шлеме, из другого полного набора):
  другое имя, region и media в сертификате, та же правка DVD-проверки.

Исправлено в `GameDataImporter.java` (только для розничного манифеста): xbe принимается по подписанным SHA-1
секций (как `tools/xbe_identity.py`, .text также с откатом байта 0x1556A7), эти 31 файл необязательны
(`OPTIONAL`, при наличии импортируются). Нативный загрузчик проверяет только Title ID и сам переписывает media.
`tools/nfsu-wheel/build.sh` собирает импортёр из исходника (javac + d8) вместо `patch_importer.py`; исходник
совпадает с официальным `classes4.dex` до деталей компилятора. Проверено на Маке: 32 юнит-теста, `RetailImportSmoke`
на нашем 7z проходит (386 файлов), исходный код на нём падает с той же ошибкой; оба HDD-xbe принимаются, правка
любого другого байта .text/.data отклоняется.
`build/wheel/NFSU-VR-Quest3-v0.6.0-wheel.2.apk` = APK `wheel.1` с новым `classes4.dex` (SDL байт в байт прежний).
Шлем 2026-11-30: `wheel.2` поставлен поверх, данные приведены к результату импорта 7z (386 файлов, xbe `cdd562ff`).
Стартовая проверка `installed()` прошла (старый код её не пропустил бы), игра дошла до Quick Race, 34 fps.
Отличие лога от полного набора: 6 разовых FILEOPENFAIL `LANGUAGE_*.BIN` при старте. Потом полный набор вернул.
Импорт через интерфейс шлема (выбор файла) не прогонялся, тот же код импортёра проверен на Маке.

## Android-нюансы для любого SDL-приложения

HIDAPI на Android выключен по умолчанию (патч включает lg4ff), `hid_set_nonblocking` возвращает -1, нужен хинт
`SDL_JOYSTICK_ALLOW_BACKGROUND_EVENTS=1`: панели Quest постоянно забирают фокус, и без хинта SDL отпускает USB, а
записи FFB падают. G923 PS загружается как `c267` и переключается в `c266` командой `30 f8 09 07 01 01 00 00`;
Android дважды спрашивает разрешение на USB.

## Производительность

Проверено 2026-11-29: в v0.6.0 автор вшил принятый набор оптимизаций в сборку по умолчанию
(`quest/performance.env`: multiview, фовеация, специализации шейдеров и дескрипторов, пакетная загрузка
команд, 72 Гц). В логе установленной сборки с рулём всё это включено, `quest-env.txt` не нужен.
Последняя сессия на шлеме: 167 окон по 120 кадров, медиана 38 FPS, от 18 до 60. В NFSU2 0.7.2-dev те же флаги
выключены, для него их включает `android/quest-env-fast.txt` в форке Dobutsu/nfsu2-vr.

Разбор GPU и CPU 2026-11-29 и план до 60/72 FPS: [docs/quest-performance.md](docs/quest-performance.md).
Коротко: GPU ~24 мс и поток рендера ~26 мс на кадр, из них копирование кадра в OpenXR стоит ~8 мс CPU и ~4 мс GPU.

## Открытые вопросы

- Ответ автора по PR #2.
