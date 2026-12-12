# Measuring stereo contrast on Steam Frame

[The optical probe](bench_optics.py) is an optional development test. It sends a synthetic card through the app socket of a temporary FrameSpace server, renders one fixed pose per quality setting and measures both eyes in SteamVR's stereo screenshots. Keep normal apps running. Each probe has its own sockets and overlay keys. The chart covers the view briefly.

1. Build the server with `runtime/build.sh`. Use a Frame with the Frametop testbench already installed. Leave the headset off throughout. Keep all captures in the verification run's private directory.
2. In the Frametop checkout, follow the **verify-frametop** procedure. Launch a fresh run and arrange cleanup with its run directory even on error. Guard every step. Set worn on, compositor awake and a standing pose with eye height 1.6 m, pitch and roll zero. Face an empty part of the room. Confirm the simulated wearer and pose in pointer state. Stop if the headset is worn, the sensor is unreadable or the host input check fails.
3. With the guard still passing, run `python3 tests/bench_optics.py --frametop /absolute/path/to/frametop` from FrameSpace. The tool uses the active verification run. It guards each server and card launch, then takes guarded snapshots named `fitted` and `uniform`. It never overrides the wear sensor itself. Always clean up the run, including after a failed measurement. Inspect both images locally for unrelated overlays or clipping.
4. To remeasure without touching SteamVR, use `python3 tests/bench_optics.py --read RUN_DIRECTORY`. A passed grid check requires the requested mode and long side before and after each snapshot. A blank, undersampled or badly occluded chart invalidates the pair.

The chart has 20, 54 and 90 black/white cycles across the inner width. The two outside bands repeat to allow for different image origins. Each score is the median amplitude of the expected frequency in green, normalized to an ideal black and white square wave. Compare the same frequency in the same eye at matched width. Use 20 cycles as the coarse control and 90 as the fine pattern. Captures differ in pixel phase. A single static pair cannot assess shimmer, moving-frame cost, the full native display or human readability. Keep those checks separate from this smoke test.

## First guarded run on Steam Frame

On 2026-12-12 an obstruction covered the lower right of both eyes facing forward. The reader rejected the pair. Facing 180° away from the desktop, both eyes showed the complete chart. The server held 2048 × 1664 and 2560 × 2080 respectively before and after the captures, with 435 and 544 pixels per tangent. The screenshots were cropped 1920 × 1080 stereo pairs.

| Grid and eye | Inner width (px) | 20 cycles | 54 cycles | 90 cycles |
| --- | ---: | ---: | ---: | ---: |
| Fitted left | 608 | 0.8149 | 0.2360 | 0.1208 |
| Fitted right | 614 | 0.8163 | 0.2337 | 0.1272 |
| Uniform left | 605 | 0.9138 | 0.5088 | 0.1609 |
| Uniform right | 609 | 0.9131 | 0.5071 | 0.1629 |

The finer grid retained more contrast at all three frequencies in both eyes. A few pixels of uncertainty in locating the rim can affect the exact scores, especially at 90 cycles. Neither run sustained a moving scene. Each server drew one picture, and both pictures missed the initial submission deadline. The test therefore provides no evidence of sustained GPU headroom. It also cannot establish whether finer text stays readable through the lenses during head motion.
