# Kingpin: Life of Crime — Android

Порт движка Kingpin на Android. Тот же код, что собирается под Linux и Windows (`sdl/`, `unix/`, `ref_gl/`,
`client/`, `server/`, `qcommon/`), плюс слой Android: платформенные службы, сенсорное управление и настройка
производительности.

```
android/
  app/               приложение (gradle): лаунчер на Java, SDLActivity, CMake проекта
  game/              libgame.so из исходников Kingpin SDK (android/deps/sdk) и NavLib (android/deps/navlib);
  game/compat/       заголовки Windows CRT (stricmp, _mkdir, <direct.h>) для исходников 1999 года
  platform/          android_platform.c + android_local.h: пути, logcat, NG-GL4ES, cvars лаунчера, выход в лаунчер
  touch/             сенсорное управление: раскладки, отрисовка, ввод, редактор, атлас иконок и шрифт 8×8
  perf/              android_perf.c: адаптивное разрешение, счётчик FPS, Android-умолчания настроек
  patches/           правки игры, без которых её исходники не собираются современным clang
  scripts/           fetch-deps.sh (SDL3, NG-GL4ES, SDK, NavLib), build-ng-gl4es.sh, build.sh
```

Игровые данные в репозиторий не входят: нужна ваша собственная копия Kingpin: Life of Crime (папка `main`
с `pak0.pak` и остальными файлами установки).

## Что нужно для сборки

| | |
|---|---|
| JDK | 17 |
| Android SDK | Platform 35, Build-Tools 35, `adb` |
| Android NDK | **r27** (27.2.12479018) — версия прописана в `app/build.gradle` |
| CMake | 3.22+ (в SDK есть) |
| Gradle | 8.12 (wrapper в комплекте: `android/gradlew`) |
| CMake в SDK | **3.31.6** — у движка `CMakeLists.txt` требует 3.28, а дефолтный 3.22.1 из SDK её не даёт |
| Git, Python 3 | для `fetch-deps.sh` |

Устройство: **arm64** (arm64-v8a), Android 5.0 (API 21) и новее, OpenGL ES 3.0 или выше (требование NG-GL4ES).

## Сборка

```sh
export ANDROID_HOME=$HOME/Android/Sdk
export ANDROID_NDK_HOME=$ANDROID_HOME/ndk/27.2.12479018

android/scripts/build.sh            # APK для отладки: android/app/build/outputs/apk/debug/
android/scripts/build.sh release    # APK подписан отладочным ключом этой машины, ставится как обычный
adb install -r android/app/build/outputs/apk/debug/app-debug.apk
```

`build.sh` делает три шага, каждый можно запустить отдельно:

1. **`scripts/fetch-deps.sh`** — кладёт в `android/deps/` (в git не попадает):
   SDL3 `release-3.2.30`, NG-GL4ES (`a5fa799` и его shader submodules), исходники игры `Kingpin-SDK-v1.21` и навигацию ботов
   `drFredz/Kingpin_NavLib` внутрь `gamesrc/NavLib` (в SDK она есть только как `NavLib.lib` под Windows).
   Затем приводит имена файлов SDK к регистронезависимому виду (`G_LOCAL.H` → `g_local.h`, 29 файлов `*.C` →
   `*.c`) и применяет `android/patches/game-*.patch`.
2. **`scripts/build-ng-gl4es.sh`** — собирает NG-GL4ES и копирует его как `libGL.so` в
   `app/src/main/jniLibs/arm64-v8a/`, откуда Gradle пакует его в APK.
3. **gradle** — `:app:assembleDebug`; CMake проекта `app/jni/CMakeLists.txt` собирает SDL3, движок (`libmain.so`),
   рендерер (`libref_gl.so`) и игру (`libgame.so`).

Сборка в CI: `.github/workflows/android.yml` делает то же самое на чистой машине (JDK 17, SDK 35, NDK r27c,
CMake 3.31.6, кеш SDL3/NG-GL4ES/game sources в `android/deps`) и выкладывает APK артефактом
`kingpin-android-debug-<sha>` — без данных игры, они
нужны только на телефоне. Шаг «What was built» заодно проверяет, что в APK лежат `libmain.so`, `libref_gl.so`,
`libgame.so`, `libSDL3.so`, `libGL.so`, `libc++_shared.so` и `assets/main/retail.cfg` (нет — запуск краснеет), и
печатает их размеры в summary запуска и в аннотацию: заголовок «APK» на странице запуска виден и без скачивания
логов. Первый зелёный workflow с NG-GL4ES — run `49642467796`: APK 8,1 МБ в архивированном виде; новый wrapper
заметно крупнее прежнего GL4ES.

В Android Studio: `File → Open` → папка `android/`. Studio сама предложит Gradle 8.7 и NDK. Перед первой сборкой
всё равно нужен `scripts/fetch-deps.sh` и `scripts/build-ng-gl4es.sh` (Studio их не запускает).

Чистая сборка: `android/scripts/build.sh clean`.

### Нужны ли игровые файлы для сборки

Нет. APK собирается только из кода: движок, `ref_gl`, `libgame.so` (исходники SDK + NavLib), SDL3, NG-GL4ES и
Java-лаунчер. `pak`-файлов, карт, моделей и звуков в APK нет — игра берёт их с устройства (раздел «Первый запуск»),
а без них лаунчер просто не даст нажать «ИГРАТЬ» (проверяет `main/pak0.pak`).

Единственный файл игровой папки, который едет в APK, — `main/retail.cfg`: тот же, что десктопная установка кладёт
рядом с `kingpin` (`ship/main/retail.cfg`). Задача `shipAssets` в `app/build.gradle` кладёт его в assets на этапе
сборки (в git он не дублируется), а лаунчер записывает в папку игры при первом запуске, если там его ещё нет
(`GameData.ensureRetailCfg`). Дальше его можно применить командой `exec retail.cfg`.

Размеры arm64 APK, показанные CI в run `49642467796` (байты, не округлены): `libGL.so` (NG-GL4ES) 12 592 616,
`libSDL3.so` 2 932 744, `libc++_shared.so` 1 292 904, `libgame.so` 2 169 232, `libmain.so` 1 135 376,
`libref_gl.so` 1 341 232, `main/retail.cfg` 1 892; APK сжат до 8 063 117 байт. Данных игры в нём нет.

### Библиотека игры (`libgame.so`)

Игровой код — не часть движка: это `android/deps/sdk/gamesrc` (GPL-исходники Kingpin) плюс навигация
`android/deps/navlib`, которую SDK содержит только как `NavLib.lib` под Windows; репозиторий
[drFredz/Kingpin_NavLib](https://github.com/drFredz/Kingpin_NavLib) даёт четыре `g_nav*.c` (MIT), и они
компилируются в ту же библиотеку — они включают игровой `g_local.h` и вызывают `gi.TagFree`, `gi.cvar` и т.д.

Три вещи делают исходники 1999 года собираемыми:

* **имена файлов** — `fetch-deps.sh` создаёт `g_local.h` и `G_LOCAL.H` (и так для всех заголовков), а `.C`
  переименовывает в `.c`: CMake иначе считает их C++;
* **`game/compat/`** — `game_compat.h` (подключается через `-include` в каждый файл) даёт `stricmp`,
  `strnicmp`, `_mkdir`, а `compat/direct.h` подменяет MSVC-заголовок `<direct.h>`;
* **`patches/game-*.patch`** — то, что не компилируется в принципе: в `G_items.c` три переменные объявлены
  `static`, хотя заголовок объявляет их `extern`.

Собирается с `-std=gnu89 -fcommon` и `-Wl,--no-undefined`: у библиотеки нет внешних зависимостей, кроме libc и
libm, и она экспортирует `GetGameAPI` — ровно то, что ищет движок. Проверено на x86-64 Linux (gcc 12.2, CMake,
2 МБ, ~1630 символов); под arm64 идёт тот же код и те же флаги, но сборкой NDK ещё не проверялось.

### Навигация ботов (NavLib)

Боты Kingpin ходят по заранее просчитанной навигации. Она живёт в NavLib — в SDK это `NavLib.lib` под Windows, в
порте — четыре `g_nav*.c` из `drFredz/Kingpin_NavLib`, собранные внутрь `libgame.so`. Значит для движка это
обычная часть игры: `G_spawn.c` при загрузке карты вызывает `NAV_ReadActiveNodes`, ИИ — `NAV_GetClosestNode`,
`NAV_Route_*`, `NAV_Reachable` и остальное.

Что важно знать на Android:

* **файлы навигации читаются напрямую с диска**: NavLib использует `fopen`, а не файловую систему движка, и ищет
  `<папка игры>/<game>/navdata/<карта>.nav` (`basedir` = `.`, рабочий каталог процесса — папка игры). Внутри
  `pak`-файлов `.nav` не ищутся, поэтому нужны распакованные `navdata/*.nav` из установки игры. Импорт в память
  приложения копирует их вместе со всем остальным; если их нет — карта просто грузится без готовых узлов, игра не
  падает.
* **динамическая навигация** (`nav_dynamic 1`, команда `nav_save`) **пишет** в ту же папку. Опубликованный NavLib
  создаёт `navdata` только под Windows (`#ifdef _WIN32` вокруг `_mkdir`), а при неудачной записи зовёт
  `gi.error` — то есть вылет. Поэтому порт сам создаёт `<папка игры>/<game>/navdata` при старте
  (`Android_MakeNavFolder` в `android/platform/android_platform.c`), для активного модификации `game`.
  Папка игры при этом должна быть записываемой: импорт в память приложения — да, `/sdcard` через «Доступ ко всем
  файлам» — да.
* `nav_debug 1`, `nav_optimize`, `nav_aipath` — как на PC, через консоль.

## Первый запуск

1. Положите папку с игрой на устройство, например `/sdcard/Kingpin` (внутри — `main/pak0.pak`), либо оставьте
   как есть и воспользуйтесь импортом.
2. Лаунчер запускается первым. Кнопка **«Папка игры»** — путь к папке с `main` (для чтения реальных путей
   Android 11+ требует разрешение «Доступ ко всем файлам»: приложение попросит его один раз).
   Кнопка **«Импорт из «Файлов»»** — выбрать папку в системном проводнике, приложение скопирует её в свою
   память (`/data/data/com.kingpin.lifeofcrime/files/Kingpin`). Импорт работает всегда, но занимает место.
3. **ИГРАТЬ**.

Лаунчер пишет настройки в `launcher.cfg` рядом с `home` движка — тот же файл читает игра
(`android/platform/android_platform.c`), и то, что игра меняет сама (разрешение рендера, FPS), лаунчер
показывает при возврате.

## Сенсорное управление

В игре: слева — аналоговый стик движения, справа — обзор и действия: огонь, прыжок, присесть, использовать,
переключить оружие, перезарядить, бежать/идти, включить фонарик, управлять инвентарём и отвечать персонажам. На HUD используются только
пиктограммы — текстовые подписи убраны. В меню появляются стрелки и подтверждение, кнопка меню вызывает Escape.
Кнопка с шестерёнкой открывает редактор. Старые `touch.cfg` обновляются: сохраняют положение игрока и получают
недостающие действия и управление меню.

**Редактор** (шестерёнка, или кнопка «Раскладка» в лаунчере) останавливает одиночную игру и позволяет:

* перетаскивать элементы, менять размер (уголок), прозрачность;
* удалять и добавлять кнопки, назначать им консольную команду или клавишу;
* **SAVE** — записать в `<home>/touch.cfg`, **X** — вернуть сохранённое, **RESET** — раскладка по умолчанию.

Раскладки: профили `default`, `lefty` (для левой руки) и `classic` (крестовина вместо стика), выбор — в лаунчере
или `touch_profile`. Файл `touch.cfg` текстовый:

```
version 3
profile "default"
look 0.26 0.0 0.74 1.0
button fire cmd 0.865 0.735 0.150 0.210 1.0 12 0 "" "+attack" "-attack"
```

## Настройки лаунчера

| в лаунчере | в `launcher.cfg` | что делает |
|---|---|---|
| Детализация рендера | `render_scale` 0.5…1.0 | `r_render_scale`: 3D-вид рисуется в кадр меньшего размера и растягивается |
| Адаптивное разрешение | `dyn_res` | `r_dyn_res`: просадки FPS уменьшают масштаб (0.55…1.0), запас — возвращает |
| Ограничение FPS | `fps_cap` | `cl_maxfps` и `r_maxfps` (0 — без ограничения) |
| Счётчик FPS | `show_fps` | `r_showfps`: «FPS» и график кадра |
| Сенсорное управление | `touch_enabled`, `touch_scale`, `touch_alpha`, `touch_look_speed`, `touch_profile` | кнопки, их размер, прозрачность, чувствительность обзора, профиль |
| Импорт/папка | `basedir` | папка игры |

Пресеты **«Производительность» / «Баланс» / «Качество»** ставят `render_scale`, `dyn_res`, `gl4es_mipmap` и
`gl4es_shrink` (имена этих настроек оставлены для совместимости сохранённого `launcher.cfg`). NG-GL4ES использует
совместимые `LIBGL_*` параметры; Android-порт пока задаёт `LIBGL_BATCH=0` (объединение GL draw-вызовов отключено),
сохранённая настройка `gl4es_batch` это значение не меняет.

## Производительность

* Рендерер — OpenGL 1.x, Android предоставляет GLES: между ними **NG-GL4ES** (`libGL.so`; `ref_gl/qgl_sdl.c`
  получает точки входа через `dlsym`). До первого GL-вызова `android_platform.c` задаёт совместимые `LIBGL_*`
  параметры, включая `LIBGL_ES=3`, `LIBGL_MIPMAP`, `LIBGL_SHRINK`, `LIBGL_BATCH=0`,
  `LIBGL_STACKTRACE=1`, `LIBGL_SILENTSTUB` и `LIBGL_NOBANNER`. При SIGSEGV NG-GL4ES может дописать адреса
  native-стека в `kingpin-android.log`; для полной символизации всё равно потребуется tombstone из Android.
* `r_post`, `r_bloom`, `gl_multisample` на телефоне выключены (`android/perf/android_perf.c`): пост-обработка и
  MSAA на мобильном GPU стоят дороже, чем дают.
* Адаптивное разрешение трогает только 3D-вид; HUD и меню всегда рисуются в родном разрешении.
* Кадры ограничиваются `cl_maxfps` / `r_maxfps`; на Android swap не блокируется `gl_swapinterval`, чтобы очередь EGL
  не снижала видимую частоту меню на SurfaceFlinger.

## Отладка и лог

Лог включён всегда. Если игра вылетела (чёрный экран и возврат в лаунчер — это она), лаунчер при возвращении сам
показывает диалог «Игра завершилась с ошибкой» с последними строками лога и кнопками **«Отправить лог»** и
**«Скопировать»**. То же в любой момент — карточка **«Лог и диагностика»**: «Показать» (диалог, текст можно
выделить), «Скопировать» (в буфер обмена), «Отправить» (любой мессенджер через системное меню «Поделиться»),
«Сохранить» (файл в `Загрузки/Kingpin`).

Что попадает в отчёт: `kingpin-android.log`, `last-run.log` и `last-run.prev.log`, отчёты `crash/*.log`,
`java-crash.txt`, `launcher.cfg`, устройство (модель, Android, ABI, экран, GLES, память) и версия сборки. Всё это
один текстовый файл ≤192 КБ, приватные пути заменены на `~` (`log_private 1`).

| файл | что в нём |
|---|---|
| `<home>/kingpin-android.log` | распечатка порта: параметры запуска, прочитанный `launcher.cfg`, и **stdout/stderr процесса** (SDL, драйвер GLES, сообщения C-библиотек) |
| `<home>/.kingpin/last-run.log`, `.prev.log` | лог движка (KPLog): файловая система, рендерер, игровая библиотека, ошибки |
| `<home>/.kingpin/crash/kingpin-*.log` | отчёт о нативном падении: сигнал, адрес, стек (`_Unwind_Backtrace`); лаунчер включает заголовок со стеком и хвост лога |
| `<home>/session.run` | создаётся при старте игры, удаляется при нормальном выходе; если остался — прошлый запуск не дошёл до конца |
| `<home>/java-crash.txt` | исключение Java до/во время старта движка |

`<home>` — это `/data/data/com.kingpin.lifeofcrime/files/home` (заглянуть без root: `adb shell run-as
com.kingpin.lifeofcrime ls files/home`).

* `android_log_file 0` в консоли — выключить файл на сессию (logcat остаётся).
* `gl4es_verbose 1` в `launcher.cfg` — NG-GL4ES перестаёт молчать (`LIBGL_SILENTSTUB=0`; ключ сохранён для совместимости).
* `adb logcat -s Kingpin SDL libGL` — то же самое в logcat, если телефон подключён.
* Чёрный экран или падение при загрузке карты — обычно нет `libGL.so`/`libgame.so` в APK: проверьте
  `unzip -l app-debug.apk | grep lib/`.

## Ограничения

* Только arm64-v8a; 32-битные устройства и x86-эмуляторы не собираются.
* Игровая библиотека — 64-битная (как и в Linux-сборке): SDK считает смещения полей через `(int)&`, что для
  небольших смещений верно и здесь.
* Нет воспроизведения CD-музыки (как и в Linux-сборке без CD), звук эффектов — SDL3.
* Мультиплеер по сети работает (UDP), но интерфейс серверов не адаптирован под телефон: пользуйтесь консолью
  (`connect <ip>`), клавиатура — экранная, через `console`.
* Игровые данные не входят в APK и не скачиваются.

## Лицензия

Движок и порт — GPL v2 (см. `LICENSE`), как и исходники игры. Kingpin: Life of Crime и его данные принадлежат
правообладателям; порт неофициальный и требует вашей собственной копии игры.
