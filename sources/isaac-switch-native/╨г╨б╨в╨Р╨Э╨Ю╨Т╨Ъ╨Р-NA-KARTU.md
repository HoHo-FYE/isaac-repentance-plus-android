# The Binding of Isaac: Repentance+ — порт для AISLPC RG52 Mini (dArkOS)

Нативная перекомпиляция x86-версии игры **v1.9.7.20** (Steam build `26934614`)
под aarch64: SDL2 + OpenGL ES 3.0 через KMSDRM (Mali-G52), OpenAL Soft, экран
1280×720 (внутренний кадр 960×540 растягивается с полями). Запускается из меню
Ports, как обычный порт PortMaster.

## Где готовая папка

```
D:\aZATI\AI\chats\project1\isaac-switch-native\dist_darkos_rg52mini\
```

Внутри:

```
ports\
  IsaacRepentance.sh          <- запуск из меню Ports
  isaac-repentance\
    isaac.aarch64             <- бинарник (ELF64 aarch64, 54 880 872 байта)
    isaac.segs.bin            <- образ памяти игры (8 811 965 байт)
    guest\...                 <- resources\ из вашей копии Steam (22 файла, 1,08 ГБ)
    gamecontrollerdb.txt      <- база геймпадов SDL
    libs.aarch64\             <- OpenAL Soft и его библиотеки
      libopenal.so.1
      libsndio.so.7.0
      libbsd.so.0
      libmd.so.0
    README.txt
    saves\                    <- появится при первом запуске
УСТАНОВКА.txt                 <- та же инструкция коротко
SHA256SUMS.txt                <- контрольные суммы всей папки
```

Вся папка — **33 файла, 1,07 ГБ** (`guest/` 1 080 222 935 байт, бинарник
54 880 872 байта, образ памяти 8 811 965 байт, остальное — база геймпадов,
`libs.aarch64` и тексты). На карте нужно около 1,2 ГБ свободного места.
SDL2, EGL и GLESv2 порт берёт из прошивки dArkOS (они там уже есть), поэтому в
`libs.aarch64` только звук. Бинарник уже собран, досборка на ПК не нужна.

## Куда копировать на карту

Раздел с ROMs (`EASYROMS`). Скопировать **содержимое** `dist_darkos_rg52mini`
в корень этого раздела:

- одна карта: **`/roms/`** (получится `/roms/ports/IsaacRepentance.sh`)
- вторая карта (TF2): **`/roms2/`**

На Windows карта видна как диск (например `E:`), тогда путь будет
`E:\ports\IsaacRepentance.sh`. Папка `isaac-repentance` должна лежать рядом со
скриптом, имя — без пробелов.

Проверка копии: `cd /roms && sha256sum -c SHA256SUMS.txt` (для второй карты
`/roms2`). Все строки должны быть `OK`.

## Запуск

1. Вставить карту, включить консоль.
2. EmulationStation → **Ports** → **Isaac Repentance+**.
3. Первый запуск дольше обычного: порт индексирует файлы игры.
4. Выход — **Start + Select** (лаунчер вызывает `pm_finish`).

Управление — с геймпада через SDL_GameController (мёртвая зона 8000, оба стика,
L2/R2 как аналоговые курки). Если геймпад не определился, замените
`isaac-repentance/gamecontrollerdb.txt` на свежий из
https://github.com/mdqinc/SDL_GameControllerDB.

## Сохранения и диагностика

Сохранения пишутся в `isaac-repentance/saves/` (порт подменяет `HOME` на свою
папку, поэтому карта переносится между устройствами вместе с сохранениями).
Рядом с бинарником: `log.txt` (весь вывод, включая `[perf]`-строки),
`crash.txt` (дамп падения с адресом), `prof.txt` (профиль производительности).

## Важно про версию игры

Порт собран из **v1.9.7.20** (Steam build `26934614`, PE SHA-256
`b29ce1c1…79ace`, 9 349 632 байта). Адреса, старты функций и хуки привязаны к
этому PE — другая версия не подойдёт. Проверить: `appmanifest_250900.acf` →
`"buildid" "26934614"`. Как вернуть/сменить версию — см. `DARKOS-RG52MINI.md`.

## Технические детали

- Бинарник: `isaac.aarch64`, 54 880 872 байта, ELF64 `EM_AARCH64`, EXEC, вход
  `0x143bec0`, SHA-256
  `d9cb5074d90ee76bfce1ae6101e2a6a92e8e88d8d8b1836ee48db1ab26b8177c`.
  Требует glibc ≥ 2.29 (используются только `GLIBC_2.17`/`GLIBC_2.29`).
- `DT_NEEDED`: `libSDL2-2.0.so.0`, `libEGL.so.1`, `libGLESv2.so.2`,
  `libopenal.so.1`, `libm.so.6`, `libc.so.6`, `libpthread.so.0`, `libdl.so.2`.
- Символы: `.symtab` сохранён (35 292 символа), профайлер называет функции.
- Сборка: 02.12.2026, 8 стадий за 12 мин 46 с, Zig 0.17.1,
  `-mcpu=cortex_a53+crc -O3 -DNDEBUG`, 126 объектов; лифт 7 воркеров (по
  памяти) — 27 842 функции, 39 TU, `check_lifted: 0 problem(s)`.
- Экран и ввод: гостевой `glBindFramebuffer(…, 0)` перенаправляется в FBO
  960×540 (патч `0012-native-screen-fbo.patch`), `present()` масштабирует его
  в 1280×720 с полями; XInput-шим профиля `darkos` соединён с
  `isaac_native_pad_state`, есть запасное чтение джойстика как raw;
  `gamecontrollerdb.txt` грузится по абсолютному пути (игра делает
  `chdir ./guest`).
- Аудио: OpenAL Soft, `ALSOFT_DRIVERS=alsa` (в dArkOS нет PulseAudio).
- **На RG52 Mini этот билд ещё не запускался.** Проверены преflight, все
  стадии, ELF и состав папки; рендер на Mali-G52, звук и KMSDRM — первые места
  для правок, если что-то пойдёт не так (диагностика выше уже включена).

## Лицензия и распространение

`isaac.aarch64` содержит образ памяти игры из **вашей** копии Steam. Файлы игры
в `guest/` — тоже из вашей копии. Публиковать этот архив нельзя: это
перекомпиляция проприетарной игры. Скрипты порта — GPL-3.0-or-later.
