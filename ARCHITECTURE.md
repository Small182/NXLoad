# Архітектура NXLoad

Карта коду для того, хто відкриває NXLoad уперше або повертається після рефакторингу.
Описує код у `source/` станом на кінець фази D. Поведінка програми та сама, що до рефакторингу:
код лише рознесено по файлах.

## Карта модулів

Один рядок на файл. `.h` поруч із `.c` оголошує те, що інші файли беруть із нього.

### Верхній рівень `source/` (логіка без UI, переважно воркери)

- `main.c` — `main()`: `start()` (сервіси, SDL, шрифти, лог), `run()` (головний цикл), `stop()` (вихід); помічники старту й виходу.
- `catalog.c` — каталоги трьох джерел (`CatalogSource`: NSROMS, ROMSHQ, ROMSNS): сторінки, індекс, кеш, обкладинки, розміри файлів.
- `game_info.c` — метадані ігор (опис, жанри, рейтинг) і їхній кеш на картці.
- `novelty.c` — що нове в каталозі від минулого разу.
- `language.c` — переклад рядків інтерфейсу (`tr()`), українська або англійська.
- `settings.c` — читання і запис налаштувань (`Settings`); `daily_check_due()` — чи пора щоденна перевірка (планує її `app/jobs.c`).
- `fichier.c` — завантаження файлу з хоста: сторінки 1fichier та інших хостів (`DownloadHost`), редиректи, частковий файл.
- `range.c` — паралельне завантаження частинами (HTTP Range) для хостів, що це дозволяють.
- `unpack.c` — розпакування архівів (RAR, ZIP) у пакети.
- `install.c` — встановлення NSP і XCI на консоль (`install_format`, `install_package`).
- `updater.c` — самооновлення NXLoad: перевірка релізу на GitHub, staging, заміна `.nro`.
- `port_ledger.c` — облік файлів homebrew-портів, скопійованих на картку.
- `cover_cache.c` — обкладинки на картці.
- `trailers.c`, `steam_media.c` — трейлери і скриншоти зі Steam для сторінки гри.
- `tls_platform.c` — джерело ентропії й часу для mbedTLS на Switch.
- `json.h`, `storage.h` — розбір JSON; шляхи на картці.

### `app/` (стан програми та робота на UI-потоці)

- `app.h`, `app.c` — `struct App` (єдиний `app`), типи стану, макроси розмітки, переліки екранів і налаштувань.
- `jobs.c` — задачі головного циклу: відкриття і оновлення каталогів, індекс, щоденні перевірки, `finish_jobs()`.
- `view.c` — що бачить бібліотека: ігри жанру, пошук, сортування (`rebuild_view`).
- `grid.c` — прокрутка сітки бібліотеки.
- `game_page.c` — дані сторінки гри: файли джерел і їхні розміри, галерея, трейлери, опис.
- `covers.c` — воркери обкладинок, кеш текстур із LRU, що завантажувати наступним.
- `queue.c` — черга завантажень: додати, вибрати, запустити активну передачу, завершити.
- `queue_file.c` — черга на картці (формат `NXLDQ002`).
- `pipeline.c` — `download_worker()`: завантаження → розпакування → встановлення на воркері.
- `transfer_state.c` — що зараз робить активна передача (стадія, швидкість), для UI.
- `saved.c` — список завантажених файлів і дії з ними.
- `favorites.c` — улюблені ігри (`favorites.txt`).
- `update_flow.c` — самооновлення з боку UI: перевірка на воркері, діалог, запуск.
- `power.c` — екран і сон: затемнення екрана завантажень, хук життєвого циклу аплета.

### `ui/` (кадр, ввід, малювання)

- `frame.c` — один кадр: `input()` роздає кнопки, `draw()` малює; `wait_for_thread()`.
- `layers.c` — модальні шари і їхній порядок для вводу й малювання.
- `navigation.c` — переходи між екранами, вкладки жанрів, `move()` для списків.
- `input.h` — спільні маски кнопок напрямку.
- `input_library.c`, `input_game.c`, `input_downloads.c`, `input_settings.c`, `input_dialogs.c` — кнопки кожного екрана і діалогів.
- `screen_library.c`, `screen_game.c`, `screen_downloads.c`, `screen_settings.c` — малювання екранів.
- `dialogs.c` — діалоги: оновлення і його прогрес, підтвердження виходу, встановлення.
- `header.c` — верхня смуга: батарея, картка.
- `hints.c` — підказки кнопок унизу.
- `widgets.c` — дрібні віджети списків.
- `draw.c` — тема, кольори, прямокутники, текст, кеш текстур тексту.

### `platform/` (обгортки над libnx)

- `thread.c` — `start_worker()`: потік зі стеком 128 KiB.
- `log.c` — лог на картці.
- `safe_file.c` — запис файлу через тимчасовий файл.
- `keyboard.c` — системна екранна клавіатура.

## Одне завантаження: від каталогу до встановленої гри

1. **Каталог.** `open_catalogs()` (`app/jobs.c`) читає кеш (`catalog_read_cache`, `catalog.c`) і, коли
   настав час, запускає індекс на воркері (`index_worker` → `catalog_build_index`). `pump_index()` забирає
   готовий індекс на UI-потоці, `rebuild_view()` (`app/view.c`) оновлює бібліотеку.
2. **Сторінка гри.** Вибір гри відкриває екран `GAME`. `request_game_files()` (`app/game_page.c`)
   запускає `catalog_worker` для кожного джерела (`catalog_request`); `pump_file_sizes()`, `pump_gallery()`,
   `pump_trailers()` дотягують розміри, скриншоти і трейлери. Малює `ui/screen_game.c`.
3. **Вибір файлу.** Кнопка на вкладці файлів (`ui/input_game.c`) збирає `DownloadRequest` і викликає
   `choose_transfer()` (`app/queue.c`); діалог вибору (`ui/input_downloads.c`) викликає `enqueue_transfer()`.
4. **Черга.** `enqueue_transfer()` додає запит у чергу. Якщо передача вже йде, лише зберігає чергу
   (`app/queue_file.c`); інакше бере перший запит і викликає `start_active_transfer()`, який готує
   `FichierJob`, запускає `download_worker` через `start_worker()` і зберігає чергу.
5. **Конвеєр.** `download_worker()` (`app/pipeline.c`) на воркері: `fichier_download()` (`fichier.c`)
   проходить сторінки хоста; великий файл (від 32 MiB) `parallel_download()` у `fichier.c` качає
   частинами через `range_probe()` / `range_download()` (`range.c`).
6. **Розпакування.** Архів іде в `unpack_archive()` (`unpack.c`), що віддає список пакетів.
7. **Встановлення.** Кожен пакет іде в `install_package()` (`install.c`) за `install_format()`.
8. **Завершення.** На UI-потоці `finish_jobs()` (`app/jobs.c`) бачить, що воркер закінчив, викликає
   `finish_download()` і `continue_queue()` (`app/queue.c`): наступний запит черги стартує сам.
   Стан для екрана завантажень дає `app/transfer_state.c`, малює `ui/screen_downloads.c`.

## Потоки

UI-потік (головний цикл у `run()`) — єдиний, хто малює, читає кнопки і змінює стан екранів.
Воркери стартують через `start_worker()` (`platform/thread.c`) і кожен має свою частину `app`:

| Воркер | Де стартує | Чим володіє |
| --- | --- | --- |
| `index_worker` | `app/jobs.c` | `app.index_job`, `app.index_thread` |
| `catalog_worker` (по одному на джерело) | `app/game_page.c` | `app.pending[source]`, `app.catalog_thread[source]` |
| `size_worker` | `app/game_page.c` | `app.size_job` |
| `gallery_worker` | `app/game_page.c` | `app.gallery_job`, `app.gallery_thread` |
| `trailer_worker` | `app/game_page.c` | `app.trailer_job`, `app.trailer_thread` |
| `cover_worker` (`COVER_WORKERS` штук) | `app/covers.c` | `app.cover_jobs[i]` |
| `download_worker` | `app/queue.c` | `app.download`, `app.download_thread` |
| `update_check_worker` | `app/update_flow.c` | `app.update_check`, `app.update_thread` |
| `apply_update_worker` | `main.c` (лише при виході) | заміна `.nro` |

Поки воркер працює, його прапорець `*_busy` (або `update_checking`) стоїть, і UI-потік не чіпає його
задачу. Воркер повідомляє результат через поля задачі; UI-потік забирає його у `finish_jobs()`,
`pump_*()` і `finish_catalog_jobs()`, а потім закриває потік (`threadWaitForExit`, `threadClose`).
Скасування — атомарні прапорці `cancel` / `cancelled` у задачі.

**Вихід.** `+` або діалог виходу ставлять `app.close`; цикл у `run()` завершується, далі `stop()`
(`main.c`) по черзі:
1. записує в лог, які воркери ще працюють;
2. ставить `cancel` індексу, галереї, трейлерам і перевірці оновлення, зупиняє трейлер;
3. чекає воркер розмірів, потім воркери каталогів;
4. для завантаження просить паузу (щоб продовжити наступного разу), чекає його, зберігає чергу;
5. скасовує і чекає воркери обкладинок;
6. чекає перевірку оновлення, індекс, галерею, трейлери;
7. якщо оновлення готове — застосовує його (`apply_update_worker`), далі звільняє SDL, curl, сервіси.

Чекає `wait_for_thread()` (`ui/frame.c`): поки чекає, малює спінер оновлення, якщо NXLoad закривається
для самооновлення.

## Шари: хто отримує кнопки і кадр

Екран (`app.screen`: `LIBRARY`, `GAME`, `DOWNLOADS`) — нижній шар. Над ним бувають модальні шари
(`enum layer` у `ui/layers.h`): оновлення, підтвердження виходу, затемнення, встановлення, діалог
оновлення, трейлер, скриншот на весь екран, вибір завантаження, видалення файлу, налаштування, фільтри.

- `layer_open(layer)` (`ui/layers.c`) — чи відкритий шар зараз; одна перевірка на шар.
- `top_layer(order, count)` — перший відкритий шар у заданому порядку, інакше `LAYER_SCREEN`.
- Порядки: `input_layers` для вводу, `draw_base_layers`, `draw_settings_layers`, `draw_panel_layers`
  для малювання. Вони різні, бо так було в старому `main.c`; їх збережено один-в-один.

`input()` (`ui/frame.c`) бере верхній шар із `input_layers` і віддає кнопки обробнику цього шару
(`input_dialogs.c`, `input_game.c`, `input_settings.c` ...); якщо шарів немає — обробнику екрана.
Особливі випадки, порядок яких важливий: під час оновлення (`LAYER_UPDATING`) кнопки ігноруються;
підтвердження виходу отримує кнопки першим; `+` (вихід) перевіряється раніше за інші шари;
`−` належить екрану лише тоді, коли жоден шар не відкритий.
`draw()` спершу викликає `prepare_frame()` (усі зміни стану для кадру), потім малює нижній шар за
`draw_base_layers` і діалоги над ним. Код малювання в `ui/screen_*.c` і `ui/dialogs.c` стан лише читає.

## Куди додавати

**Новий екран.**
1. Значення в `Screen` (`app/app.h`) і стан екрана в `struct App`.
2. `ui/screen_<name>.c` з `draw_<name>()`; явна гілка в `draw()` (`ui/frame.c`): зараз останній
   варіант там `else draw_downloads()`. Якщо екран змінює стан для кадру — гілка в `prepare_frame()`.
3. `ui/input_<name>.c` з `input_<name>()`; виклик у `input()` (`ui/frame.c`).
4. Перехід — у `ui/navigation.c` (як `open_downloads()`). Рядок підказок унизу — гілка
   `draw_help_footer(...)` у `draw()` (`ui/frame.c`); `ui/hints.c` лише малює їх.
5. Якщо це модальне вікно, а не екран: шар у `enum layer`, гілка в `layer_open()` і місце в
   потрібних порядках у `ui/layers.c`.
6. Новий `.c` — у список `OFILES` у `Makefile`.

**Нове налаштування.**
1. Поле в `Settings` (`settings.h`), читання і запис у `settings.c`.
2. Рядок у переліку `SETTINGS_*` (`app/app.h`).
3. Прапорець у `setting_flags[]` і, якщо треба, дія в `apply_setting()` (`ui/input_settings.c`).
   Рядки-дії (`SETTINGS_REFRESH_CATALOG`, `SETTINGS_UPDATE`) прапорця не мають.
4. Підпис у `labels[]` і значення у `values[]` (`ui/screen_settings.c`), на тому самому місці.
5. Переклад у `translations[]` (`language.c`): `tr()` шукає двійковим пошуком, тож порядок сортування
   треба зберегти.

**Нове джерело каталогу.**
1. Значення в `CatalogSource` (`catalog.h`) і розбір його сторінок у `catalog.c`.
2. Назва в `source_name()` (`app/view.c`), перемикач `SETTINGS_*` (див. вище).

**Новий файловий хост.**
1. Значення в `GameFileSource` (`catalog.h`), де `catalog.c` розпізнає посилання.
2. Значення в `DownloadHost` і перевірка домену в `resolve_host_url()` (статична, `fichier.c`).
   Прапорець хоста у `FichierJob` (`fichier.h`): для DLArchive, ROMsHQ і DataNodes його ставить
   `start_active_transfer()` (`app/queue.c`) за `GameFileSource` запиту.
3. Якщо хост віддає Range — шлях через `range.c`, як у `parallel_download()` (`fichier.c`).
