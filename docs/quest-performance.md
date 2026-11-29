# Производительность на Quest 3: разбор GPU и CPU

Цель: 60 FPS в гонке, лучше 72. Файл-накопитель для этой работы: замеры, выводы, план.

## Итог замера 2026-11-29

Сборка с рулём (v0.6.0 + наш libSDL2), профиль производительности из `quest/performance.env`, 1680x1760 на глаз,
Golf GTI, Quick Race Circuit, вид из кокпита вперёд, газ в пол.

| Что | Значение |
|---|---|
| FPS в гонке | 34-39 (кадр p50 25-29 мс) |
| GPU на кадр | 24-26 мс, загрузка GPU 84-90 %, частота 640-690 МГц |
| CPU, поток рендера (Thread-3) | 97 %, ожидание фенса GPU 0 мс |
| CPU, поток игры (NFSU1 guest) | 60 % |
| Бюджет 60 / 72 Гц | 16.7 / 13.9 мс, из них ~1.7 мс отнимает компоновщик (Preempt) |

**Вывод: упор сразу в два места.** GPU тратит ~24 мс, поток рендера на CPU тоже ~26 мс. Если облегчить только
GPU, упрёмся в CPU: на 1280x1344 GPU 16-17 мс, а кадр 20.6 мс (48 FPS), поток рендера всё так же 97 %.

**Главная находка: копирование кадра в swapchain OpenXR** (`quest_xr_copy`, `quest/runtime/quest_xr.c`).
Swapchain у Quest RGBA8 sRGB, игра рисует BGRA UNORM, поэтому на каждый глаз идёт `vkCmdBlitImage` в
промежуточную картинку и `vkCmdCopyImage` в swapchain. Драйвер Adreno при этом каждый кадр выделяет память в ядре
(`gsl_memory_alloc_pure_64` -> `kgsl_sharedmem_alloc` -> `ioctl`):

- CPU: 30 % потока рендера на 1680x1760 (~8 мс на кадр), 15 % на 1280x1344 (растёт с размером картинки);
- GPU: стадия Blit 4.4 мс на кадр в последнем проходе.

Замена на свою отрисовку полноэкранным треугольником прямо в swapchain должна вернуть ~8 мс CPU и ~3.5 мс GPU.

## GPU по проходам (1680x1760, гонка)

Трасса `ovrgpuprofiler -t` (4 кадра подряд, 26 проходов на кадр, сумма 24.1-24.3 мс) и таймстемпы игры
(`NFSU2_VR_GPU_PROFILE=2`, 60 кадров, медианы):

| Проход | Размер | Проходов | Draw | GPU, мс | Чем занят |
|---|---|---|---|---|---|
| Мир в глаза (multiview) | 1680x1760 x2 | 2 | 1185 | 7.3 (трасса 7.6 + 2.2) | Render 3.7, Binning 1.8, Preempt 1.1, разрыв прохода: второй проход грузит и сохраняет цвет и глубину заново |
| Последний проход VR (кокпит, копирование в XR) | 1680x1760 | 1 | - | 6.2 | **Blit 4.2**, Render 0.75, Preempt 0.6 |
| Blur/Bloom (буферы 320x240 игры) | 840x880 x2 | 9 | 233 | 2.2 | 1 проход мира (0.9, из них Binning 0.43) + 8 полноэкранных квадов |
| Полноэкранные композиты и очистки | 1680x1760 x2 | 4 | 28 | 1.4 | наложение blur/bloom на глаза |
| Отражения (env map, 6 граней + ещё 2) | 128x128 | 8 | 628 | 1.9 | почти всё Binning: упор в число draw, не в пиксели |
| Заднее зеркало | 512x128 | 1-2 | 746 | 1.8-2.3 | Binning 1.3 мс на 746 draw |
| HUD | 1280x960 | 1 | 124 | 0.4 | |

Сумма стадий за кадр: Render 9.6, **Binning 5.8**, **Blit 4.4**, Preempt 1.7, Load/Store 1.7 мс.

- Binning 5.8 мс зависит от числа draw и вершин, а не от разрешения. Мелкие проходы (зеркало 512x128 и грани 128x128)
  стоят 3.7 мс почти целиком из-за ~1400 draw.
- Фрагментов 3.0-3.4 млрд/с при 37 FPS: ~85 млн на кадр, это ~14 полноэкранных перерисовок глаза. «Time Shading
  Fragments» 94 %, «Shaders Busy» 41 %, «Bus Busy» 27-30 %. В пропускную способность памяти не упираемся.
- Фовеация сейчас через VRS (`VK_KHR_fragment_shading_rate`, центр 65 % 1x1, края 2x2): экономит шейдинг, но не
  тайлы и не load/store.
- Разрыв основного прохода: `tex_upload` (`nv2a_vk_vr.c`) делает `end_rendering()` + `barrier_all()`. Текстура,
  загруженная посреди мира (каждый кадр меняется минимум одна SZ_I8), режет проход: второй проход 2.2 мс, из них
  полезная отрисовка 0.85. Это гипотеза по коду, проверить после сборки.
- Между всеми проходами `barrier_all()`: ALL_COMMANDS -> ALL_COMMANDS. Сумма проходов в трассе ≈ GPU elapsed,
  так что простоев немного.

## CPU, поток рендера (simpleperf, 1680x1760)

| Что | Доля потока |
|---|---|
| `quest_xr_copy` -> выделение памяти в драйвере (ioctl) | 30.6 % |
| `vkCmdDrawIndexed` и вокруг | 7.7 % |
| `memcpy` | 4.9 % |
| `nv2a_pb_exec_data` / `_run` / `_method` / `nv2a_pb_scan` (свои) | ~13 % |
| `vkCmdBindDescriptorSets`, `vkCmdSetVertexInputEXT`, `vkCmdBeginRendering` | ~5 % |
| Прочее внутри отрисовки (статические функции без символов в релизной .so) | остальное |

Лог игры: «draw» (запись Vulkan) 11-13 мс на кадр. После починки копирования поток рендера будет ~19 мс на
1680x1760 и ~17.5 мс на 1280x1344: этого мало и для 60 FPS. Нужен профиль со своей сборки (символы статических
функций) и, скорее всего, разнесение разбора pushbuffer и записи Vulkan по двум потокам: у Anton Artemov в
[nfsu1-android 99ead072](https://github.com/cherepavel/nfsu1-android/commit/99ead072ecf9f18f93835191a1c0667ab1552b93)
есть threaded renderer, к нам перенесены только пул картинок и ранние сабмиты. Свободные ядра есть: из 6 занято ~3.

## План

Оценки для 1680x1760, от текущих GPU ~24 мс и CPU ~26 мс.

| # | Что | GPU | CPU рендера | Риск |
|---|---|---|---|---|
| 1 | `quest_xr_copy`: полноэкранный треугольник в swapchain вместо blit + copy (sRGB: декод в шейдере или UNORM-вид через `MUTABLE_FORMAT`) | -3.5 | -8 | низкий |
| 2 | Загрузки текстур до прохода (отдельный командный буфер загрузок в начале кадра), чтобы мир не рвался | -1..-1.5 | -0.5 | средний: версия текстуры на draw |
| 3 | Отражения: обновлять 2 грани за кадр по кругу вместо всех | -1.2 | -1..-2 | низкий, отражения запаздывают на 3 кадра |
| 4 | Зеркало через кадр | -1 | -1 | низкий |
| 5 | Буферы Blur/Bloom (320x240 игры) в масштабе 1.5x вместо 2.6x3.7 глаза | -1 | 0 | низкий |
| 6 | Поток записи Vulkan отдельно от разбора pushbuffer | 0 | крупно, оценить после профиля | высокий |
| 7 | Фовеация через fragment density map (тайлы на краях реже) вместо VRS | -1..-2 | 0 | средний |

После 1-5: GPU ~16 мс, на 60 FPS при 1680x1760 хватает. На 72 FPS нужны ещё 7, или 1440x1512, и обязательно 6:
без него CPU не даст больше ~50-55 FPS.

Для 72 FPS отдельно: игра сейчас идёт в режиме 60 (`NFSU2_VR_60FPS=1`, `vblank 60 Hz` в логе), есть
`NFSU2_VR_72FPS`.

## Блокер

Чтобы что-то из плана проверить, нужна сборка `libnfsu1_quest.so` из исходников (шаг 3 в `FORK.md`).
На шлеме `default.xbe` с sha256 `be08944f…`, а регенерация рассчитана на `f4b3dc57…`.

## Ещё не замерено

- Blur/Bloom Off и Reflections Off (Options -> Camera, файл `nfsu1x_options.txt`) на 1680x1760. Запуск сорвался:
  шлем без человека потерял трекинг. Нужен человек в шлеме или стойка с хорошим светом.
- Фовеация off/on, `NFSU2_VR_DEPTH_LAYOUT=1`, `NFSU2_VR_IMAGE_BARRIERS=1`: что дают на GPU.

## Как воспроизвести замер

Без пересборки, на установленной debuggable-сборке. Шлем занят через `scripts/quest-lock.sh`.

```sh
adb shell input keyevent KEYCODE_WAKEUP
adb shell am broadcast -a com.oculus.vrpowermanager.prox_close    # игра работает без человека в шлеме
adb shell setprop debug.oculus.guardian_pause 1                    # без гардиана (сетки и окна «Finding position»), до перезагрузки
printf 'RECOMP_PAD_CMD=padcmd\nNFSU2_VR_GPU_PROFILE=1\n' > quest-env.txt   # =2: CSV по проходам
adb push quest-env.txt /data/local/tmp/ && adb shell run-as org.nfsu1.quest cp /data/local/tmp/quest-env.txt files/
adb shell ovrgpuprofiler -e org.nfsu1.quest                         # только для трассы -t, до запуска игры
adb shell am start -n org.nfsu1.quest/.QuestActivity
# кнопки геймпада из adb: "<кнопки>:<мс>", кнопки a b x y start back up down left right lt rt
adb shell "run-as org.nfsu1.quest sh -c 'echo start:300 > files/padcmd'"
# к Quick Race: start, start (заставки), a x5 (No, Quick Race, Circuit, машина, Auto), ждать ~35 с, a, a
adb shell "run-as org.nfsu1.quest sh -c 'echo rt:90000 > files/padcmd'"   # газ
adb shell "run-as org.nfsu1.quest sh -c 'echo > files/gpu-passes.start'"  # при =2: 60 кадров в files/gpu-passes.csv
adb shell ovrgpuprofiler -t 0.2                                     # трасса проходов
adb shell ovrgpuprofiler -r"2,3,4,8,17,18,32,33,40"                 # метрики раз в секунду
adb exec-out screencap -p > shot.png                                # что видно в шлеме
simpleperf record --app org.nfsu1.quest -t <tid Thread-3> -e cpu-clock -f 1000 --duration 5 --call-graph fp
```

После: `ovrgpuprofiler -d`, `am broadcast -a com.oculus.vrpowermanager.automation_disable`, удалить
`files/quest-env.txt` и `files/padcmd`, `scripts/quest-off.sh`, `quest-lock.sh release`.
`simpleperf` с `run-as` на этой прошивке не работает, нужен `--app` от shell.

Сырые данные: `docs/perf/2026-11-29/` (трасса ovrgpuprofiler, метрики, CSV проходов).
