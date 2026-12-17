# PGR3: the GPU round (2026-12-14 to 12-15)

The user, 2026-12-14: "increasing gpu performance with pixel identical changes". Ended by the user on 2026-12-15 ("you've saved enough GPU perf").
Everything here is measured on the Switch at 460.8 MHz GPU, 1,600 MHz memory, handheld settings, 720 lines, SMAA on.

**The scene:** the Tokyo start grid, a race alone, the car never moved: about 3,440 draws a frame, 30 fps in every run, GPU time repeatable to
about 0.05 ms. It is one standing scene. A driven race was not used to measure these steps.

## What was kept

| Change | Key (A/B) | GPU a frame |
| --- | --- | --- |
| before | | 29.77 ms |
| The motion blur reads the scene's own image, no copy before it | `pgr3_post_handover` (433) | 28.57 |
| Vertex elements packed smaller, the same values | `pgr3_packed_vertices` | 28.15 |
| uam patch 16: one address for the words of a vertex, conversions read a half by themselves | `pgr3_deko3d_uam_fetch_folds` | 27.56 |
| SMAA's edges from 3 samples, not 4 | `pgr3_gpu_smaa_quad_rows` | within the noise (27.64, its check on) |
| uam patch 18: instructions ordered by what is waited for | `pgr3_deko3d_uam_schedule` | 26.34 |
| Jump counters as plain conditions; a select by a mask as an AND | `tools/deko3d_glsl_opt.py` jumpsel; with patch 16's key | 26.09 |
| A vertex read as raw 16-byte attributes and unpacked in the shader | `pgr3_gpu_raw_vertex_inputs` (450) | -0.49 in one build |
| all | | about 25.6 ms (-14 %) |

The last is an in-run A/B number (median of the windows; -0.47 in the final build, the control within 0.03 ms).

**Made and left off: draws wholly outside the view left out** (`pgr3_gpu_view_cull`, 451): GPU -0.37 ms, render thread **+1.63 ms** (in-run A/B of the final build). The
render thread is PGR3's limit, so it loses. An earlier run showed +0.27 ms only: the early depth experiment looked the same boxes up in both halves.

## Why each is the same picture

- **uam 16, jumpsel, the mask fold:** `tools/nvir_equiv.py` over the race's shader variants, old against new: none differs. jumpsel also in pictures on
  the console.
- **uam 18 (order only):** `UAM_SCHED_CHECK`: 313 shaders, 36,367 stretches, no dependence broken; 24 shaders' pictures on the console, 0 pixels.
- **SMAA:** the renderer's own comparison, 0 pixels in the emulator and on the console.
- **Raw vertex inputs:** all 21 formats, 262,144 vertices each on the console: no component differs. Without the constants the 83 shaders are as before.
- **View test:** `pgr3_diag_view_cull` draws what would be left out and the GPU counts what is left after clipping: 372,827 draws, 0 with a triangle.

## What this GPU costs (benchmarks on the console)

| | Cost |
| --- | --- |
| One pixel shader instruction over 1280x720 | about 0.0091 ms |
| FFMA, FADD, FMUL, MOV, IADD, LOP, XMAD | 1 clock |
| FMNMX, FSETP, SHL, SHR, ISCADD, BFE, IMNMX | 2, one unit |
| MUFU and every conversion (F2F, F2I, I2F) | 4, one unit |
| IPA, LDC | 4, another unit |
| Operands from one register bank | nothing |
| RGBA16F filtered, against RGBA8 | about 1.4 times |
| RGBA16F target against RGBA8, full screen | 0.284 / 0.143 ms |
| Vertex attributes: 1-2 / 4 / 8 | 1.28 / 2.34 / 4.54 clocks a vertex, whatever their size |
| Another vertex or pixel shader | drains the pipeline: 0.3-0.4 us, 2-5 us behind a long shader |

Pairs of instructions (dual issue) give 0.5 % and wrong pixels in 7 of 24 shaders. A cube map's coordinate has to be normalised.

**Triangles, not draws:** a frame has about 1.9 million triangles. What looked like 2 us a draw was those: an early test ("one triangle a draw") missed the fast
path's draws. `Deko3DDrawCensus` (`pgr3_diag_dump_commands_s`) writes each draw's triangles before and after clipping and its samples.

## What was dropped

- **The bloom's bright pass in two** (one sample a pixel into a small image, the 13 taps read there): 3.67 to 0.69 ms in a benchmark, but not the same
  bits. The filter works in steps of 1/256 texel and each pixel makes its coordinates itself: nearly every pixel has a tap on the other side of a step.
- **Early depth** (the depth of large draws in a list of its own before the scene). The ceiling is real: with the finished frame's depth kept, the
  standing scene takes 19.1 ms, not 25.5. 24 to 400 draws sent first saved nothing (-0.04 to +0.19 ms) and cost the render thread 1.2 to 1.4 ms.
  Why is not known: the census that would say it was not finished. The code is not in the tree; a copy is in
  `pgr3-nx/out/backup/merge_with_early_depth.tgz`.
- Tiled caching was measured slower by another port (docs/off-by-default.md).

## Measuring

- `banjo_renut_ab_targets` with target 1 as the control; compare window medians. The first 30 s of the scene are left out.
- The frame's GPU time is the sum of its lists' spans: a list without timestamps would look free.
- Clocks: one run of 2026-12-15 (07:08) had render thread and GPU at half their time without a change of ours. Not used for anything here.
