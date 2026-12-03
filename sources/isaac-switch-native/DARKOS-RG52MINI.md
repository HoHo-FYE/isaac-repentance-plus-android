# Порт The Binding of Isaac: Repentance+ для dArkOS / AISLPC RG52 Mini

Ветка `darkos-rg52mini`, в неё влит `origin/main` (`66e069c`, система версий и
NSP-инсталлер). Сборка привязана к **v1.9.7.20** — той, что стоит у вас.

## Статус: собрано утилитой и проверено на устройстве

Полный прогон `build-rg52.cmd` 03.12.2026 (13 мин 10 с): 8 стадий, без Ghidra
и Emscripten — список функций версии `1.9.7.20` лежит в репозитории,
`upstream.patch` правит `pe.py` сам. Готовое дерево — 33 файла, 1 145 740 590
байт (1 092,7 MiB), 32 строки в `SHA256SUMS.txt`.

На карте RG52 Mini: `sha256sum -c` — все строки `OK`; 300 кадров меню,
`crash.txt` не появился, лаунчер вернул 0. Рендер Mali-G52, звук OpenAL и
KMSDRM работают.

| Что | Значение |
| --- | --- |
| Игра | v1.9.7.20, Steam build `26934614`; PE `b29ce1c1…79ace`, 9 349 632 байта |
| Бинарник | `isaac.aarch64`, 54 884 856 байт, **ELF64 AArch64 EXEC** |
| SHA-256 | `0004b9849ca7b676d1a7322fa4dc4e29ffa95980ebfba1f63f0e97a7a32ad59b` |
| Интерпретатор | `/lib/ld-linux-aarch64.so.1`; нужны только `GLIBC_2.17` и `GLIBC_2.29` |
| DT_NEEDED | `libSDL2-2.0.so.0`, `libEGL.so.1`, `libGLESv2.so.2`, `libopenal.so.1`, `libm.so.6`, `libc.so.6`, `libpthread.so.0`, `libdl.so.2` |
| `libs.aarch64` | `libopenal.so.1` 921 024, `libsndio.so.7.0` 67 760, `libbsd.so.0` 133 944, `libmd.so.0` 67 704; SDL2/EGL/GLESv2 берутся из прошивки |
| Образ памяти | `isaac.segs.bin` 8 811 965 байт, SHA-256 `8674ca3870a4801fc9d22c2818b5a7aa2e5db735d537c014a0413613b410a48c` |
| Данные игры | `guest/` — 22 файла, 1 080 222 935 байт (`resources/packed/*.a` + `resources/scripts/**`) |
| Символы | `.symtab` сохранён: 35 292 символа (нужен `prof.txt`) |
| Сборка | Zig 0.17.1, `-mcpu=cortex_a53+crc -O3 -DNDEBUG`, 126 объектов, 9 компиляций параллельно |
| Лифт | 7 воркеров (по памяти): 27 842 функции, 39 TU, `check_lifted: 0 problem(s)` |

Стадии и время: prepare 1 с, функции 0 с (готовый `functions.txt`), таблицы
2:56, старты 24 с, лифт 5:34, индексация ассетов 12 с, компиляция 4:01,
раскладка 0 с.

Хэш бинарника зависит от пути сборки: в ELF попадают пути объектов, поэтому
та же игра в другой папке даёт другой SHA-256 при том же коде. Сверяйте не
один хэш, а `SHA256SUMS.txt` из своей папки. `afterbirthp.a` в `guest/` тоже
не совпадает с файлом Steam побайтно: пайплайн штатно пересобирает его,
вставляя сгенерированные ассеты меню (`page_assets.py`); размер от этого
меняется на пару килобайт.

## Установка на карту

Скопируйте **содержимое** `dist_darkos_rg52mini/` в корень карты — туда, где
уже лежит `ports/` (на dArkOS это `/roms/ports/`, для второй карты
`/roms2/ports/`):

```
ports/IsaacRepentance.sh
ports/isaac-repentance/isaac.aarch64
ports/isaac-repentance/isaac.segs.bin
ports/isaac-repentance/guest/…
ports/isaac-repentance/gamecontrollerdb.txt
ports/isaac-repentance/libs.aarch64/…
ports/isaac-repentance/README.txt
УСТАНОВКА.txt                     (та же инструкция по-русски)
SHA256SUMS.txt                    (контрольные суммы: sha256sum -c)
```

Папка `isaac-repentance` должна лежать рядом с `IsaacRepentance.sh`.
`IsaacRepentance.sh` — в LF (0 байт CR); не редактируйте его в Блокноте.
Сохранения (`isaac-repentance/saves/`) создаются при первом запуске и остаются
внутри порта.

Проверка копии: рядом с `ports/` лежит `SHA256SUMS.txt`. На устройстве
`cd /roms && sha256sum -c SHA256SUMS.txt` (для второй карты `/roms2`) — все
строки должны быть `OK`; так видно, что 1 ГБ скопировался целиком.

## Управление

Порт читает геймпад сам через `SDL_GameController` (база
`gamecontrollerdb.txt`, абсолютный путь), мёртвая зона 8000; если SDL не знает
GUID — устройство открывается как обычный джойстик и переводится в XInput-биты.
`gptokeyb` на время игры останавливается, иначе он забирает устройство.

Стики, D-Pad, A/B/X/Y, L1/R1, L2/R2 (аналоговые 0…255), Start, Select.
**Выход: Start + Select.**

## Как пересобрать

### Windows: одна команда, всё остальное скачивается само

Пайплайн целиком нативный: Ghidra не нужна (список функций версии уже в
репозитории), Emscripten, Docker и WSL не нужны.

Утилите нужна только ваша копия игры — папка с `resources/` и распакованный
PE-образ `isaac-ng.exe.unpacked.exe` версии из `host/versions/` (сегодня
1.9.7.20). Закреплённый CPython 3.13, пакеты для него, Zig 0.17.1, Git и GNU
patch, исходники upstream (коммит `22be498`), Lua 5.3.3 и 12 arm64-пакетов
Debian bookworm скачиваются при первом запуске в `.tools/` и дальше
переиспользуются. Папку игры утилита по хэшу не сверяет: берите ту копию,
из которой собираете, — важно только, чтобы в ней были `resources/packed/`
и `savedatapath.txt`. Хэш проверяется лишь у PE-образа: адреса, старты и
хуки привязаны к нему, и с чужим образом сборка была бы нерабочей.

```bat
cd D:\aZATI\AI\chats\project1\isaac-switch-native
build-rg52.cmd --game "D:\SteamLibrary\steamapps\common\The Binding of Isaac Rebirth"
```

Без `--game` утилита сама ищет игру в библиотеках Steam (в том числе на
других дисках). В конце она печатает SHA-256 бинарника и складывает готовое
дерево в `dist_darkos_rg52mini/`, добавив `libs.aarch64/`, проверив ELF,
переведя лаунчер в LF и записав `SHA256SUMS.txt`. Скопируйте содержимое этой
папки в корень карты — это и есть готовая сборка.

| Ключ | Что делает |
| --- | --- |
| `--check-only` | проверить игру, образ, диск и память, скачать недостающие инструменты, но ничего не собирать |
| `--work D:\...` | папка сборки (по умолчанию `..\isaac-build`; обрыв продолжается) |
| `--dist D:\...` | куда сложить готовую карту |
| `--tools D:\...` | где хранить скачанное (по умолчанию `.tools`) |
| `--upstream D:\...` | готовый чекаут upstream вместо скачивания |
| `--jobs N` | число параллельных задач (по умолчанию — по памяти) |
| `--clean` | начать сборку с нуля |
| `--refresh` | перекачать инструменты и исходники |
| `--zip` | дополнительно упаковать результат в zip |

Первый запуск скачивает около 350 МБ; сборка на 16 ГБ занимает ~15 минут
(на медленном CPU — до 45). Прерванный запуск продолжается с той же стадии:
повторите ту же команду. `-Jobs` не передавайте без нужды: пайплайн сам
считает воркеров по памяти (на 16 ГБ это 7 лифт-воркеров и 9 компиляций;
число CPU даёт MemoryError).

Старый вход `tools\build_darkos_windows.ps1` остался и принимает те же
параметры (`-Game`, `-Exe`, `-Work`, `-Dist`, `-Jobs`, `-CheckOnly`,
`-Refresh`), но внутри запускает ту же утилиту.

Если написано «this executable is not the image the build needs», значит
образ не той версии: адреса, старты и хуки привязаны к `v1.9.7.20`, а
утилита ничего не распаковывает и не обходит защиту. Что именно подавать на
вход — `BUILDING.md`, раздел 2.

### Linux / Docker

```bash
GAME="/mnt/e/SteamLibrary/steamapps/common/The Binding of Isaac Rebirth" \
EXE="$HOME/isaac-ng.unpacked.exe" \
tools/build_darkos.sh
```

Образ собирается с `--build-arg WITH_DARKOS=1` (multiarch arm64,
`gcc-aarch64-linux-gnu`, `libsdl2-dev:arm64`, `libopenal-dev:arm64`,
`libgles-dev:arm64`, `libegl-dev:arm64`).

## Что пришлось поправить для этой версии и для Windows

- **Версия.** Ветка поддерживала 1.9.7.17, а Steam поставил 1.9.7.20. В
  `origin/main` появилась `host/versions/1.9.7.20/` (хэш PE, список 25 309
  функций, `upstream.patch`); .19 помечена `supported: false`. Ветка слита с
  `origin/main`, darkos-профиль сохранён: `--profile darkos` выбирает
  SDL2/GLES3-хост, `nro_path`/`sd_card` знают профиль и раскладывают папку
  PortMaster вместо Switch-дерева.
- **Хэш в `pe.py` больше не правится руками.** Оверлей версии сам ставит
  `EXPECTED_SHA256`, `build_all.py` это проверяет; старая замена хэша 1.9.7.17
  в Windows-скрипте удалена.
- **Lua 5.3.3.** Dockerfile распаковывал её в `tools/`, Windows-скрипт — нет;
  теперь распаковывает (bsdtar: GNU tar из Git читает `D:\…` как удалённый хост).
- **`python` в подпроцессах.** На Windows голое имя резолвилось в
  машино-глобальный Python 3.14 без `pefile`/`capstone`, и census падал. Все
  стадии теперь запускаются через `sys.executable`.
- **Read-only файлы.** Копия git-чекаута на Windows хранит pack-файлы
  read-only; `rmtree(ignore_errors=True)` их не удалял и `copytree` падал с
  `WinError 183`. Добавлен `remove_tree()` со снятием атрибута.
- **Память лифта.** `-Jobs` по умолчанию был `CPU-1` и всегда передавался:
  11 воркеров на 16 ГБ → `MemoryError` в `emit.py`. Теперь `--jobs` не
  передаётся, и `build_all.py` считает воркеров по памяти.
- **`savedatapath.txt`.** Пайплайн требует его в папке игры (Steam создаёт при
  первом запуске). Если файла нет — создать с содержимым
  `Documents/My Games/Binding of Isaac Repentance+`.
- **Экран и геймпад (от предыдущей итерации, осталось в силе).**
  `0012-native-screen-fbo.patch` перенаправляет гостевой
  `glBindFramebuffer(…, 0)` в FBO 960×540, который `present()` масштабирует в
  1280×720 с полями; XInput-шиму профиля `darkos` добавлен мост в
  `native_window_sdl.c` и запасной raw-джойстик; `gamecontrollerdb.txt` грузится
  по абсолютному пути (игра делает `chdir ./guest`).
- **Диагностика на устройстве.** `ISAAC_PERF=1` и `ISAAC_PERF_SAMPLES=1`
  (включены в лаунчере) пишут `[perf]`-строку каждые 60 кадров и `prof.txt`
  каждые 200 Гц; `ISAAC_CRASH_LOG=crash.txt` пишет дамп падения с адресом.
  В `present()` перед кадром стоит `glFinish`, так что `[perf]` показывает и
  время ожидания GPU (`gpu …`).

## Если версия игры другая

Нужна ровно **1.9.7.20** (Steam build `26934614`) — адреса, старты и хуки
привязаны к её PE. Обновление игры в Steam ломает сборку: появится версия,
которой нет в `host/versions/`, и `build_all.py` скажет, что оверлей не ожидает
этот исполняемый файл.

- Проверить: `appmanifest_250900.acf` → `"buildid"`.
- Если Steam обновил игру, а нужна .20 — `download_depot` через
  `steam://open/console` для её манифеста (номер сборки `26934614`).
- Если нужна другая версия — добавьте `host/versions/<версия>/` с
  `version.json`, `functions.txt` и `upstream.patch` (или возьмите её из
  `origin/main`) и пересоберите: стадии пересчитаются по хэшу PE.

## Файлы, которые это делает

| Файл | Назначение |
| --- | --- |
| `host/native/native_window_sdl.c` | SDL2-окно + GLES 3.0: `FULLSCREEN_DESKTOP`, FBO 960×540 → letterbox 1280×720, ввод, Start+Select, `[perf]` |
| `host/build_native.py` | профиль `darkos`: `-mcpu=cortex-a53+crc -O3 -DNDEBUG`, `-lSDL2 -lEGL -lGLESv2 -lopenal`, имя `isaac.aarch64`, `ISAAC_DARKOS_SYSROOT` |
| `host/build_all.py` | `--profile switch\|darkos`; для `darkos` собирает ELF и раскладывает `ports/…` (`make_port_dist`) |
| `host/darkos/IsaacRepentance.sh` | лаунчер PortMaster/dArkOS (LF): `control.txt`, `get_controls`, `PORTMASTER_FULLSCREEN=1`, `pm_finish`, сохранения внутри порта, профиль CPU/GPU |
| `host/darkos/gamecontrollerdb.txt` | база SDL GameControllerDB |
| `build-rg52.cmd` | вход «одна команда»: ставит Python и запускает автосборку |
| `tools/rg52_build.py` | автосборка: проверка входа, скачивание инструментов, пайплайн, раскладка карты |
| `tools/bootstrap_python.ps1` | скачивает закреплённый CPython 3.13 для `rg52_build.py` |
| `tools/build_darkos_windows.ps1` | старый вход с именованными параметрами, теперь обёртка над `build-rg52.cmd` |
| `tools/build_darkos.sh` | то же в Linux/Docker |
| `tools/fetch_arm64_libs.py` | распаковка arm64-заголовков и библиотек из .deb |
| `tools/zigcc.c`, `tools/bin/zigcc.exe` | gcc-совместимый драйвер `zig cc` (собирается утилитой из `zigcc.c`) |
