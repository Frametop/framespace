# Steam Frame shading-rate experiment

Run from the repository root on an idle Frame with release bundles of Blocks and Dicer. The lab uses the SteamOS shader compiler, pinned Vulkan headers and the SDK container. The regular server links no Vulkan code. The test creates its own headless app sockets and uses no SteamVR eye data.

```sh
FT_BUILD_JOBS=2 runtime/vrs/build.sh
python3 -B runtime/vrs/run.py
```

The [runner](run.py) starts both apps through the [existing benchmark](../../tests/bench_quality.py). It times scissored and full clears in an ABBA sequence on the same GLES scene for fitted, uniform and focus. Each gets 150 measured pictures per clear strategy. The normal server keeps its scissored clear.

The Vulkan [replay](replay.cpp) keeps the mesh positions, normals, UVs, indices, transforms, stereo projections, draw order and base colors from that snapshot. It draws both eyes into one 2x MSAA target with depth, resolves into an exportable linear RGBA image and checks DMA-BUF export. It uses simplified procedural shading and opacity. App textures, scene clipping, the full material model and SteamVR import are outside this test. Use the numbers to compare the two Vulkan modes within each run. They cannot predict the cost of a complete replacement renderer.

The [rate map](map.h) has one byte per 8x8 pixels. Both synthetic 512-pixel cores and projected text bounds use 1x1 shading, with 2x2 elsewhere. Single-pixel calibration bars test both moving cores, peripheral coarsening and reuse across a left/right reversal. Other checks exercise the stereo seam, depth rejection and transparent blending. The test compares protected visible pixels against uniform output before timing. It interleaves 100 measured frames of each mode after 40 warmup frames. GPU timestamps include rate map transfer and resolve. They exclude readback, initialization and CPU work.

## Frame measurements, 12 December 2026

Three runs on Turnip Adreno 750 with 102,296 scene triangles, 2560x2080 pixels per eye and eight stereo text parts. Each run matched all 502,566 protected visible pixels within two levels per channel. About 1.51 million of the 10.65 million output pixels had nonzero alpha. Large parts of the picture are clear. Reducing fragment shading leaves geometry, depth, antialiasing and resolve work.

| GPU p95 in ms | Run 1 | Run 2 | Run 3 |
| --- | ---: | ---: | ---: |
| Vulkan uniform | 4.698 | 4.833 | 4.984 |
| Vulkan variable rate | 4.714 | 4.627 | 4.933 |
| GLES focus, scissored clear | 2.694 | 2.954 | 2.730 |
| GLES focus, full clear | 2.741 | 2.838 | 2.767 |

Neither experiment consistently improved p95 on the focus workload. Keep Vulkan off the live path. Revisit it with a heavier fragment workload, the compositor's supported buffer modifiers and complete material parity before considering a switch.
