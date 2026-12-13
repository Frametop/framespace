# Measuring stereo contrast on Steam Frame

[The optical probe](bench_optics.py) is an optional development test. It sends a synthetic card through the app socket of a temporary FrameSpace server, renders one fixed pose per quality setting and measures both eyes in SteamVR's stereo screenshots. Keep normal apps running. Each probe has its own sockets and overlay keys. The chart covers the view briefly.

1. Build the server with `runtime/build.sh`. Use a Frame with the Frametop testbench already installed. Leave the headset off throughout. Keep all captures in the verification run's private directory.
2. In the Frametop checkout, follow the **verify-frametop** procedure. Launch a fresh run and arrange cleanup with its run directory even on error. Guard every step. Set worn on, compositor awake and a standing pose with eye height 1.6 m, pitch and roll zero. Face an empty part of the room. Confirm the simulated wearer and pose in pointer state. Stop if the headset is worn, the sensor is unreadable or the host input check fails.
3. With the guard still passing, run `python3 tests/bench_optics.py --frametop /absolute/path/to/frametop` from FrameSpace. The tool uses the active verification run. It guards each server and card launch, then takes guarded snapshots named `fitted` and `uniform`. It never overrides the wear sensor itself. Always clean up the run, including after a failed measurement. Inspect both images locally for unrelated overlays or clipping.
4. To remeasure without touching SteamVR, use `python3 tests/bench_optics.py --read RUN_DIRECTORY`. A passed grid check requires the requested mode and long side before and after each snapshot. A blank, undersampled or badly occluded chart invalidates the pair.

The chart has 20, 54 and 90 black/white cycles across the inner width. The two outside bands repeat to allow for different image origins. Each score is the median amplitude of the expected frequency in green, normalized to an ideal black and white square wave. Compare the same frequency in the same eye at matched width. Use 20 cycles as the coarse control and 90 as the fine pattern. Captures differ in pixel phase. A single static pair cannot assess shimmer, moving-frame cost, the full native display or human readability. Keep those checks separate from this smoke test.

## Checking for a coloured ring

Use `--tint` with the guarded capture or offline command. Both shots require an active head-directed inset. The same uniform warm colour fills a card at 40 cm and 2 m, scaled to keep its angular size constant. The reader excludes the rim and measures the 1st to 99th percentile range for each RGB channel in each eye. A spread over four byte values fails. This isolates blending from fine texture and changing object size. It cannot test a wearer's convergence or motion.

In guarded SteamVR captures on 2026-12-13, the warm card on 8f3593d varied by 33 red, 27 green and 20 blue levels in each eye at both distances. With straight colour on 7968ff8 the ranges were 1, 0 and 0 respectively. The inner widths were 605–606 pixels. The reader ignores isolated scanlines from the filtered border before testing continuity. Both sets of saved images used this same check.

### Off-centre colour

Use `--tint --turn --order 23` for the launcher and repeat with `--order 4` for the server default. Start at yaw 180° as above. Each new card fills the field with a uniform teal surface. At both 40 cm and 2 m the probe captures yaw 165° with pitch 10° and yaw 195° with pitch −10° while the head is still turned. An individual turn may move the whole sheet. At each depth at least one turn must relocate the inset. Each eye must stay within four levels per channel between the 1st and 99th percentiles. Use `--read RUN_DIRECTORY --tint --turn` to repeat the measurement without moving the headset.

On 2026-12-13 at launcher order 23, equal overlay priorities reproduced the ring on the right turn. At 40 cm the RGB ranges were 118/115/151 in the left eye and 104/105/121 in the right. At 2 m they were 119/116/152 and 104/105/122. Giving the inset order 24 reduced all ranges to zero with detail active. The default pair (4 and 5) also gave zero in both eyes at both distances. The left turn moved the sheet and passed even with equal priorities. A centred test alone cannot exclude this failure.

## First guarded run on Steam Frame

On 2026-12-12 an obstruction covered the lower right of both eyes facing forward. The reader rejected the pair. Facing 180° away from the desktop, both eyes showed the complete chart. The server held 2048 × 1664 and 2560 × 2080 respectively before and after the captures, with 435 and 544 pixels per tangent. The screenshots were cropped 1920 × 1080 stereo pairs.

| Grid and eye | Inner width (px) | 20 cycles | 54 cycles | 90 cycles |
| --- | ---: | ---: | ---: | ---: |
| Fitted left | 608 | 0.8149 | 0.2360 | 0.1208 |
| Fitted right | 614 | 0.8163 | 0.2337 | 0.1272 |
| Uniform left | 605 | 0.9138 | 0.5088 | 0.1609 |
| Uniform right | 609 | 0.9131 | 0.5071 | 0.1629 |

The finer grid retained more contrast at all three frequencies in both eyes. A few pixels of uncertainty in locating the rim can affect the exact scores, especially at 90 cycles. Neither run sustained a moving scene. Each server drew one picture, and both pictures missed the initial submission deadline. The test therefore provides no evidence of sustained GPU headroom. It also cannot establish whether finer text stays readable through the lenses during head motion.

## Comparing only the label filter

Use `--text` with either capture or offline analysis. It records `plain` and `text` in fitted mode, changing only the material hint on the card. The client checks the server's FT_CAP_TEXT bit first. On 2026-12-12, facing 180° away from the desktop, both images were unobstructed. Both held 2048 × 1664 and 435 pixels per tangent. The isolated test server left hand occlusion to the running game server.

| Filter and eye | Inner width (px) | 20 cycles | 54 cycles | 90 cycles |
| --- | ---: | ---: | ---: | ---: |
| Plain left | 606 | 0.9197 | 0.5385 | 0.2037 |
| Plain right | 608 | 0.9245 | 0.5484 | 0.2136 |
| Text left | 606 | 0.9348 | 0.6034 | 0.2811 |
| Text right | 607 | 0.9387 | 0.6171 | 0.2991 |

Compare within a run. A different session at the same cap can have a different sampling phase. Neither the absolute scores nor the relative gains are a measurement of a person's reading ability.

## Head-forward focus

Add `--focus` to the capture or offline command to compare fitted and focus. The tool checks the active grid and the effective mode before and after each capture. It also requires a nonzero stereo detail count and `last detail` for the focus image. A direct draw, a handoff or a fallback invalidates the comparison.

On 2026-12-12 the first guarded focus comparison at yaw 180° showed the full card in both eyes. Fitted held 2048 × 1664 at 435 pixels per tangent. Focus held 2560 × 2080 at 544 pixels per tangent in the center. These values describe the output grid. The outer region in focus mode has lower density.

| Mode and eye | Inner width (px) | 20 cycles | 54 cycles | 90 cycles |
| --- | ---: | ---: | ---: | ---: |
| Fitted left | 605 | 0.9413 | 0.6297 | 0.3116 |
| Fitted right | 607 | 0.9368 | 0.6091 | 0.2911 |
| Focus left | 605 | 0.9596 | 0.7351 | 0.4565 |
| Focus right | 605 | 0.9617 | 0.7353 | 0.4561 |

The central pattern survived composition. Check the transition to the periphery separately by looking toward the roll button, turning toward the table and then back. Compare head turns with moving just the eyes. Watch for flicker near the edge of the sharp region and confirm the status still shows `focus/focus` during the test.

After the composition optimizations in 1b6dc39, the wear guard interrupted the paired run after the fitted capture. A separate guarded run at the same test pose captured focus. All four chart widths measured 606 pixels. Both status checks on the focus image confirmed the active detail pass. The 90-cycle scores were 0.3053 and 0.3170 for fitted and 0.4456 and 0.4483 for focus. Treat this as a separate check because the two modes ran in different sessions. Each server reported one late publication out of two.

## Independent stereo detail

Use `--inset` with the guarded procedure above at yaw 180°. Both modes keep the same fitted 2048 ceiling. The second server runs `inset-head` without reading eyes. Add `--turn` to move the simulated head to yaw 160°, 200° and back to 180° before the second capture. The probe checks active detail after each pose and requires at least two relocations. Use the same flags with `--read` for offline measurement.

On 2026-12-13, the fitted and inset base grids held 2048 × 1664 at 435 pixels per tangent. The inset reported 1203 local pixels per radian. Both eyes showed the whole chart. The return capture followed three relocations.

| Capture | Inner width L/R | 20 cycles L/R | 54 cycles L/R | 90 cycles L/R |
| --- | --- | --- | --- | --- |
| Fitted | 606 / 606 | 0.9420 / 0.9419 | 0.6331 / 0.6337 | 0.3185 / 0.3231 |
| Inset | 605 / 605 | 0.9891 / 0.9881 | 0.9259 / 0.9162 | 0.8049 / 0.7993 |
| Fitted before turns | 607 / 606 | 0.9365 / 0.9420 | 0.6061 / 0.6348 | 0.2845 / 0.3256 |
| Inset after return | 606 / 605 | 0.9870 / 0.9893 | 0.9087 / 0.9223 | 0.7769 / 0.8037 |

These samples measure compositor contrast at settled poses. They cannot establish transient alignment during motion, tracking latency, or perceived sharpness through the lenses.
