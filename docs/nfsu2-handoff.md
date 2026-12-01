# Передача в NFSU2 VR: производительность Quest 3 из NFSU1

Для агента проекта NFSU2 VR (`~/orca/projects/NFSU2 VR`, Dobutsu/nfsu2-vr). Всё, что сделано в NFSU1 VR
(`~/orca/projects/NFSU VR`, Dobutsu/nfsu-vr) с 2026-11-29 по 2026-12-01: что дало, где в коде, как мерить.
Подробный журнал с сырыми таблицами: [quest-performance.md](quest-performance.md), логи в `docs/perf/`.

## Итог в NFSU1

Quest 3, 1680x1760 на глаз (разрешение не снижали), CPU/GPU на максимуме через QGO, Quick Race, старт.

| Шаг | Кокпит FPS | Погоня FPS | GPU, мс |
|---|---|---|---|
| Исходно (v0.6.0 автора с его профилем) | 40 | 43.5 | 20-21 |
| + вывод в XR полноэкранной отрисовкой, мипы | 44-45 | 52-53 | 18-20 |
| + отражения и зеркало реже, загрузки до кадра, инстансинг с multiview | 58 | 58 | 15.8-16.3 |
| + кольца фовеации, потоковые текстуры, куб между проходами, blur вполовину | 63-65 | 65-68 | 14.2-14.5 |
| + отложенные очистки целей | **70** | **71** | 12.7-13.5 |

Живые гонки за рулём (две гонки, человек в шлеме): медиана 64 FPS. Там упор уже в CPU, поток рендера
(запись Vulkan ~10 мс + разбор pushbuffer). Релиз `v0.6.0-wheel.3`.

NFSU2 сейчас (FORK.md NFSU2, 2026-11-29): с `android/quest-env-fast.txt` медиана 38 FPS, GPU 24.5 мс. Упор в GPU,
то есть первые шаги ниже должны дать в NFSU2 примерно столько же.

## Как переносить

Рендерер один и тот же по происхождению, но файлы разошлись:

| NFSU1 | NFSU2 |
|---|---|
| `xboxrecomp/src/nv2a_vk/nv2a_vk_vr.c` (VR-рендерер отдельно от Switch `nv2a_vk.c`) | `xboxrecomp/src/nv2a_vk/nv2a_vk.c` (VR внутри, 6300 строк) |
| `xboxrecomp/src/nv2a_vk/quest_xr_present_vk.inc` (новый файл) | нет, добавить |
| `xboxrecomp/src/nv2a_vk/quest_cockpit_vk.inc` | `xboxrecomp/src/nv2a_vk/quest_cockpit_vk.inc` |
| `quest/runtime/quest_xr.c`, `quest_xr.h`, `quest_entry.c` | `android/runtime/quest_xr.c`, `quest_vr_runtime.inc` |
| `quest/performance.env` (вшивается в сборку, CMake -> `quest_performance_config.h`) | `android/quest-env-fast.txt` (кладётся руками) |
| `src/recomp_manual.c`, `sub_00016050` (гоночный рендер) | свои адреса, искать заново |

Патчи напрямую не лягут. Переносить по функциям: имена совпадают (`begin_rendering_clear`, `end_rendering`,
`surf_get`, `depth_get`, `cube_from_surfaces`, `bind_stage`, `vk_clear_eye`, `tex_fill`, `xr_rate_attachment`,
`s_multiview`, `s_pend`, `xr_checked_instances`). Код смотреть так:

```sh
cd ~/orca/projects/"NFSU VR" && git fetch -q origin && git show <commit> -- xboxrecomp/src/nv2a_vk/nv2a_vk_vr.c
```

Проверено по коду NFSU2 (5ddf3c8): `ci.mipLevels = 1` и `maxLod = 0` (мипов нет), отдельного буфера загрузок нет,
`NFSU2_VR_CHECKED_INSTANCES` и `NFSU2_VR_SHARED_INSTANCES` есть, `gpu-passes.csv`, `XR tracked race` и
`RECOMP_PAD_CMD` есть (скрипты замеров подойдут), лог тоже `files/nfsu2.log`, активити `.QuestActivity`.

## Шаги по порядку выгоды

Коммиты в Dobutsu/nfsu-vr, `main`. Все флаги читаются из окружения (`quest-env.txt` принимает только `NFSU2_*` и
`RECOMP_*`), у каждого шага есть выключатель для A/B.

### 1. Вывод глаз в OpenXR одной отрисовкой (a9ea2ff, `NFSU2_VR_XR_DRAW`)

- Находка: `quest_xr_copy` делал на каждый глаз `vkCmdBlitImage` (BGRA UNORM игры -> промежуточная) и
  `vkCmdCopyImage` в swapchain (RGBA8 sRGB). Драйвер Adreno на каждый такой blit выделяет память в ядре
  (`kgsl_sharedmem_alloc` через ioctl): 30 % потока рендера (~8 мс CPU) и стадия Blit 4.2-4.4 мс GPU.
- Сделано: `xr_present_draw` в `quest_xr_present_vk.inc`, один полноэкранный треугольник на глаз прямо в
  swapchain. Swapchain создаётся с `MUTABLE_FORMAT` (`NFSU2_VR_XR_MUTABLE`), рисуем через UNORM-вид поверх sRGB,
  копия побитовая (nearest при равных размерах). Без mutable: sRGB-вид и декод в шейдере.
- В логе: `XR present: full-screen draw into format 37 (UNORM view, bit-exact)`. Цвета сверить в меню и гонке.
- Дало: кадр стал ≈ GPU elapsed (раньше CPU рендера был длиннее GPU).

### 2. Мипы текстур (a9ea2ff, `RECOMP_VK_MIPS`, `RECOMP_VK_ANISO`, `RECOMP_VK_LOD_BIAS`)

- Было `mipLevels = 1`, `maxLod = 0`: дальняя дорога зернит и мерцает. В NFSU2 так же.
- DXT: уровни игры (поле формата [19:16]). Остальные форматы: усреднение 2x2 на CPU, все уровни одной копией
  (в NFSU1 без GPU-блитов: копии и блиты на Adreno дорогие, см. шаг 1). Фильтры `*_MIPMAP_*` = трилинейка + аниз 8x.
- FPS в пределах шума, GPU не хуже, картинка вдали сильно чище. Switch-рендерер NFSU2 (`nv2a_vk.c` для Switch,
  2026-10-09) это уже умеет, можно брать оттуда.

### 3. Инстансинг вместе с multiview (a476090, `NFSU2_VR_MULTIVIEW_INSTANCES=1`)

- Почему был выключен: `s_multiview` требовал `RECOMP_VK_INSTANCE=0`. Режим shared instances рассчитан на рендер
  без multiview и даёт хуже (36-41 FPS, проходов 20 -> 36).
- Пакет повторов (`gl_InstanceIndex * 192` констант) от `gl_ViewIndex` не зависит, глаза берут матрицы из
  `u_vr` / `u_vr_right`. Новый гейт:
  ```c
  int inst_ok = (instances && *instances=='0') ||
      (both && *both=='1' && xr_checked_instances() && !shared_instances());
  s_multiview = mv.multiview && limits.maxMultiviewViewCount>=2 && inst_ok && !state_cache_enabled();
  ```
  Нужны `RECOMP_VK_INSTANCE=1` и `NFSU2_VR_CHECKED_INSTANCES=1` (побайтная проверка вершин повторов). В NFSU1 из
  `quest_entry.c` убран `setenv("RECOMP_VK_INSTANCE", "0", 0)`. В NFSU2 он есть (`android/runtime/quest_entry.c:120`),
  и `android/quest-env-fast.txt` ставит `RECOMP_VK_INSTANCE=0`: оба убрать.
- Дало: 2270 draw -> 1250 вызовов, 0 отказов проверки. Кокпит 50 -> 58 FPS, GPU -2.7 мс (binning).

### 4. Отложенные очистки целей (a6627db, `NFSU2_VR_DEFER_CLEAR`)

- Находка (CSV проходов): кадр начинается с прохода, который только очищает цель глаз (0 draw). Потом blur и грани,
  и проход мира грузит цвет и глубину обоих глаз обратно (LoadColor/LoadDepth ~0.8-1 мс на полноразмерный проход).
- Сделано: до 4 ожидающих полных очисток (`PendingClear s_pc[4]`: surf, depth, `VkClearAttachment ca[2]`).
  Очистка становится load op CLEAR следующего прохода на ту же пару цвет/глубина. Отложенная очистка пишется
  отдельным проходом, если поверхность до этого читают: `clear_pending_use(s)` в `bind_stage` (как текстура),
  `cube_blit`, снимок, `surface_feedback_swap`, `xr_feedback_verify`, дамп. В начале `vk_flip` всё сбрасывается.
  Вытеснение в `surf_get` удаляет запись, в `depth_get` сбрасывает записи с этой глубиной.
- Первая версия держала одну очистку, следующая очистка blur её выталкивала, выигрыша не было. Нужно несколько.
- В логе: `XR deferred clears/frame: 4.5, recorded as their own pass 1.0`. Дало: проходов -1, GPU -1.8..-2 мс,
  64 -> 70 FPS в кокпите.

### 5. Кольца фовеации (975fafb, `NFSU2_VR_FOV_INNER/OUTER/MID_RATE/EDGE_RATE`)

- Фовеация через VRS-вложение (R8_UINT, значение `(log2 w << 2) | log2 h`) уже была, только с жёстким радиусом.
  Теперь радиусы и рейты настраиваются, маска поддерживаемых рейтов из `vkGetPhysicalDeviceFragmentShadingRatesKHR`.
- Выкл. -> по умолчанию (0.65, 2x2): 54.5 -> 61.4 FPS. Агрессивнее даёт ещё 0.1-0.45 мс, оставили умолчание.
- FDM (`VK_EXT_fragment_density_map2`, `VK_QCOM_fragment_density_map_offset` у Quest 3 есть) отложен: выигрыш
  сверх VRS маленький, переход большой.

### 6. Загрузки текстур в своём командном буфере (a476090, `NFSU2_VR_UPLOAD_CB`)

- `tex_upload` делал `end_rendering()` + `barrier_all()` посреди мира: проход рвался. Копии и переходы новых
  картинок идут в `Frame.upload`, который отправляется перед кадром.
- FPS сам по себе не поднял, но возобновлений прохода 2.9 -> 1.0. Нужен для 4 и для будущего MSAA.

### 7. Куб отражений между проходами (a658039, `NFSU2_VR_CUBE_EARLY`)

- Как найти разрывы: `end_rendering` noinline, пишет `__builtin_return_address(0)`; при возобновлении прохода лог
  `XR pass resumed after end_rendering from .so+0x...`, потом `addr2line` по unstripped `.so`. В NFSU1 единственный
  источник был `cube_from_surfaces` из `bind_stage` (куб собирался при первой привязке материала машины).
- Сделано: `cube_prepare(next)` в `begin_rendering_clear` копирует изменённые грани перед любым проходом, который
  не их грань. Проходов -1, GPU -0.1..-0.2 мс.

### 8. Blur/bloom вполовину (89ab02f, `NFSU2_VR_BLUR_SCALE=0.5`)

- Буфер 320x240 игры (только blur/bloom) хранился в масштабе глаза, 840x880. В `surf_get` для `w == 320` масштаб
  умножается на флаг. GPU -0.5..-0.6 мс, свечение то же. В NFSU2 размеры буферов blur свои, найти по CSV проходов.
- Ловушка: первый замер без повтора показал «нет выигрыша», с повтором -0.5 мс. Мерить подряд и с повтором.
- Попутно: регэксп в `quest/runtime/CMakeLists.txt` принимал только целые значения, теперь `[0-9]+(\.[0-9]+)?`.

### 9. Отражения и зеркало реже (9812d40, `NFSU2_VR_ENVMAP_EVERY=3`, `NFSU2_VR_MIRROR_EVERY=2`)

- Специфично для игры. В NFSU1 обёртка гоночного рендера `sub_00016050` на время вызова гасит байт `+8` у видов,
  которые в этом кадре не рисуются (так работает родная опция Car Reflections Off): грани 10-15 по две за кадр,
  зеркало (вид 3) через кадр. Вид id = `0x2C5F20 + id*0x60`. Пропущенная цель хранит прошлую картинку.
- Зеркало кабины (`quest_cockpit_vk.inc`) принимает картинку, камеру и глубину возрастом до двух кадров.
- Мелкие проходы 4.5 -> 1.8 мс GPU, запись Vulkan -1.2..-2.2 мс. В NFSU2 искать свой рендер видов и флаг видимости.

### 10. Потоковые текстуры (975fafb, `NFSU2_VR_STREAM_TEX`)

- В NFSU1 игра каждый кадр перерисовывает SZ_I8 512x512. Текстура, изменённая 3 раза подряд с промежутками до
  4 кадров, переходит на три линейные картинки в памяти, видимой CPU, с полной цепочкой мипов (драйвер разрешает
  до 15 уровней у LINEAR): декод и мипы пишутся прямо в них, по кругу. Без мипов GPU рос на 0.6 мс.
- Запись Vulkan -1 мс, GPU без изменений. Нужно, только если в NFSU2 тоже есть текстуры, которые меняются каждый
  кадр (в логе `uploads/frame`, в профиле `kgsl_sharedmem_alloc` под `vkCmdCopyBufferToImage`).

### 11. Поток записи Vulkan отдельно от разбора pushbuffer (`RECOMP_VK_THREAD=1`)

- Коммит после `92b8c33` в Dobutsu/nfsu-vr (`Quest: record Vulkan on a thread of its own`). Код в конце
  `nv2a_vk_vr.c`: `q_draw`, `q_clear`, `q_flip`, `q_vk_thread`, `s_backend_q`; правки `vertex_identity`,
  `reg_dirty`, `xr_copy_draw`; `quest_xr_render_worker_thread` в `quest_xr.c`.
- Образец: `RECOMP_GL_THREAD` в `nv2a_gl.c` (в NFSU2 тоже есть) и Switch cherepavel/nfsu1-android 99ead072.
- Ловушки: инстансинг сравнивает указатели вершин, а в записи очереди они свои, поэтому исходные указатели
  хранятся в записи; будить исполнителя только по флипу (иначе ~1500 futex за кадр); исполнитель не больше
  одного кадра впереди.
- Старт в одной сцене: 62.5-70.5 -> 71.9-72.0 FPS, запись Vulkan не дорожает. Сцены с газом сравнивать нельзя.

### Прочее

- 00c1746: запасной путь VkRenderPass для Quest 2 (Vulkan 1.1 без dynamic rendering). На Quest 2 не запускался.
- Не помогло: blur 0.5 без повтора замера (см. 8), shared instances без multiview (см. 3), одна отложенная очистка.
- AppSW (36 + spacewarp) отклонён пользователем: в кокпите края стоек и руля дрожат.

## Как мерить

Скрипты в `tools/quest-perf/` (копировать в NFSU2 как есть):

- `race.sh <run|prof|trace|cap> <tag> ['FLAG=0\nFLAG2=1']`: старт без человека в шлеме, Quick Race, газ в пол,
  40 с кокпит, затем следующая камера (White). `PKG=org.nfsu2.quest`, меню NFSU2 своё: файл с функциями `pad`/`w`
  в `MENU=...`. `SETTINGS=` восстанавливает `vr-settings.ini` (выбор камеры там сохраняется).
- `sum.py` медианы окон по 120 кадров (fps, GPU, основной проход, draw, проходы, возобновления).
- `passes.py` таблица GPU по проходам из `gpu-passes.csv` (`race.sh cap`).
- `live.py` статистика лога живой игры (человек играл, потом `run-as ... cat files/nfsu2.log`).

Правила, на которые ушло время:

- Шлем на столе может повернуться между прогонами, сцена в кадре меняет GPU на 2-3 мс. Каждое A/B сверять по
  скриншотам `<tag>-chase.png`, прогоны подряд, лучше A, B, A.
- Нагрев даёт ±2-3 FPS. Один прогон ничего не доказывает.
- QGO ставит `debug.oculus.cpuLevel=8`, `gpuLevel=7` глобально, проверять `getprop | grep oculus` перед замером.
- Мерить и кокпит, и внешнюю камеру: зеркало и салон меняют картину.
- `ovrgpuprofiler -e <pkg>` только до запуска игры, иначе «Failed to start render stage tracing».
- CSV проходов ловить не раньше 40 с после старта гонки, иначе попадает заставка.
- `simpleperf` только `--app <pkg>` от shell (`run-as` не работает), символы: `--symfs` с unstripped `.so`.
- Удалённые глобы в adb кавычить одной строкой (zsh ломает команду целиком).
- Сборка поверх установленной: тот же ключ (`--keystore ~/.android/wheelvr-debug.keystore`), иначе
  `INSTALL_FAILED_UPDATE_INCOMPATIBLE`.
- Без человека в шлеме: `am broadcast -a com.oculus.vrpowermanager.prox_close` и
  `setprop debug.oculus.guardian_pause 1`.

## Что дальше (в NFSU1 ещё не сделано)

- Поток игры: `tlsdesc_resolver_dynamic` 11.6 % (динамический TLS из .so).
- MSAA 4x в проходе мира с resolve на store, после того как проходы перестали рваться.
- Серии кадров в половину частоты (xrBeginFrame ждёт 20-40 мс) в тяжёлых местах, несколько раз за гонку.
