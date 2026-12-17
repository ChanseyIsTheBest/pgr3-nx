# PGR3 and the ultimate base

**At base commit `21f24c88d` (ports up to 791), since 2026-12-15** (the pushed form; the base's own history calls the same files `72d1b64e4`). The base is `D:\renut-ultimate\base`
(github.com/ChanseyIsTheBest/renut-ultimate). PGR3 began at `7455b9c93` (port 460); its renderer and shader tools came
later from `ea6c25736` (port 525). Every commit between `7455b9c93` and `72d1b64e4` is in, 124 of them, none skipped.

How it was done up to `dce791124` (2026-12-14): a three-way merge of the whole tree (ancestor: the base at `7455b9c93`, with the renderer's files at
`ea6c25736`), the base's form wherever both had changed the same thing. Then every file was compared with the base's
(line endings aside): 23,975 are identical, 61 differ and 6 are absent, all listed here. The next sync starts from this
commit: `git diff 21f24c88d <new>` in the base, applied to this tree.

**Ports 774 to 787 (2026-12-15):** the same three-way merge, file by file, from `dce791124`: 39 files copied, 22 new, 16 merged by hand. Ports
780 to 785 are PGR3's own render-thread work, taken by the base with fixes: the base's form of it is the one here now. What PGR3 needed on top:

- **A crash in the first frames** (port 778, the guest registers in x27): `rex::ppc::GuestToHostFunction` called a game function's pointer
  directly; PGR3's InsertCallback goes that way. `sdk/include/rex/ppc/function.h`, sent to the base, its port 788 now.
- **The car fell through the track** (port 778, `tools/stack_vectors.py`): 77 of 3,154 float reads were taken from a vector that had nothing to do
  with them. Found here and sent to the base; the form here is the base's own now (port 789). It shows in Switch builds only: a Switch build with
  `RENUT_LATE_FORMS_CHECK=ON` in the emulator names such reads.
- `REX_IMPORT`s of functions that are hooked as well stand at file scope in `gpu/d3d/hooks/resource.cpp`: a game function's name is an object on the Switch now.
- `tools/fixed_ctx_check.py` reports 21 functions, all of them Geometry Wars' (`generated_gw`): harmless, that code takes its registers by argument.
- **Ports 788 to 790 (the same day):** the two fixes above in the base's form, and the trail with a cheaper helper. The base's check form
  (`RENUT_LATE_FORMS_CHECK=ON`, a Switch build in the emulator, 290 s with a race): 67.9 million addresses and 7.3 million values compared, 0 differences.
- **Port 791** (the trail's smaller tables; a `via` rule out of Katamari's list): `trail.h` and `trail.cpp` as the base's, the docs. Not
  `prefetch_ahead.txt`: PGR3's is its own (the merge tool wrote conflict markers into it although it counted none: look at that file after a sync).
- **The trail is not used:** a list of 339 loads from the recorder's census made PGR3 slower on the console (the main thread +0.5 ms a frame on,
  +0.3 ms with the loads in the code and the helper off). They are out of `prefetch_ahead.txt` (kept in
  `out/con_base770/rules_trail790.txt` of pgr3-nx); with no trail load in the code no helper thread runs. [pgr3-notes.md](pgr3-notes.md), "The memory
  predictor".

## Left out on purpose

- **Katamari's own data:** its PGO profiles (`pgo/`, `pgo-inplace/`), `dist/switch/katamari-nx`, its icon,
  `app/katamari_switch*.toml` and `tools/make_katamari_tomls.py` (PGR3 has `app/pgr3_switch*.toml`,
  `dist/switch/pgr3-nx` and `tools/make_pgr3_tomls.py`).
- **The files of PGR3's per-draw batch of 2026-12-02** (eca49a4f, 55179f7b, a5ad5ee1, 9abfff74, a2f9dc10, 4ff14024, c2d14c2f:
  `gpu/pgr3_draw_batch.cpp/.h`, `pgr3_draw_census`). The merge first left the whole batch out, believing PGR4's work in the base
  covered it; the console said otherwise (about 16 % more render thread a draw than 1.0.0). What the base does have, under other names, and
  what was put back on top of it: [pgr3-draw-batch.md](pgr3-draw-batch.md), "On the base of 2026-12-14".

## The files that differ, and why

| Files | Why |
|---|---|
| `README.md`, `.gitignore`, `tools/package_switch.ps1` | PGR3's own page and package |
| `app/CMakeLists.txt` | PGR3's names, version, the second executable (Geometry Wars), its tomls |
| `app/config/renut_*.toml`, `app/overrides.toml`, `app/renut_config.toml` | PGR3's functions, hooks and code generation settings |
| `app/config/hot_functions.txt`, `hot_edges.txt`, `locals_optout.txt`, `app/indirect_promotions.txt`, `app/indirect_no_cache.txt` | addresses in Katamari's code there; PGR3 has none yet |
| `app/src/cpu/hot/localized*.txt`, `hand.txt`, `prefetch_ahead.txt`, `silent_stores.txt` | addresses in PGR3's code |
| `app/src/cpu/banjo_hot_guest.*`, `hot/banjo_hand_natives.h` (and the `pgr3_hand_*.h` files, PGR3's only) | PGR3's natives and their keys |
| `app/src/renut_app.h` | the two executables, PGR3's menu rows, its music volume |
| `app/src/blur_small_alloc.cpp` | the arena's bounds, for the heap quarantine of `src/diag/pgr3_heap_quarantine.cpp` (tests only) |
| `app/src/renut_engine/dlc_install.cpp` | without Katamari's list of unlock-only packs |
| `gpu/d3d/*`, `gpu/d3d/hooks/*` | Direct3D of XDK 2.0.2099: addresses, device layout, the objects older than the base's |
| `gpu/render/draw.cpp` | the half-rate reflection cube (`pgr3_cube_half_rate`), the motion blur levels, and the GPU round ([pgr3-gpu-notes.md](pgr3-gpu-notes.md)): the post passes' hand-over, the view test |
| `gpu/render/pipeline.cpp` | the motion blur level's shader constant (1420); the raw vertex inputs (1430 to 1477) |
| `gpu/render/smaa.cpp`, `gpu/gpu.cmake`, `shaders/host/smaa_edge_quad_rows_ps.hlsl`, `gpu/render/vertex_format.*`, `gpu/banjo_renut_tuning.*` | the GPU round: SMAA's edges from 3 samples, packed vertices, A/B names |
| `app/thirdparty/uam/*` | the GPU round: patches 16 to 18 (PATCHES.md) |
| `app/thirdparty/plume/*` | the raw vertex inputs, and measuring tools (`Deko3DDrawCensus`, the ablations) |
| `tools/stack_vectors.py`, its test, `sdk/include/rex/ppc/function.h` | the two fixes above |
| `gpu/render/graphics_options.cpp` | `pgr3_xbox_size_aux`: the reflections' and shadows' side targets at the Xbox's sizes |
| `gpu/render/surfaces.cpp` | the menu's resolutions are the 3D frame's lines, which PGR3 draws at 600 |
| `gpu/render/textures.cpp`, `sdk/.../xboxkrnl_io.cpp`, `io_hooks.h` | a texture waits for the stream read that is still writing it (the pink buildings of 2026-12-03) |
| `XenosRecomp/shader_common.h` | `RENUT_VERTEX_INPUT_NORMAL2 1`: PGR3's vertex shaders read a second normal |
| `sdk/include/rex/codegen/config.h`, `sdk/src/codegen/config.cpp`, `builders/vector.cpp`, `test_recompiler.cpp` | `vupkd3d_packed64_exact`: one unpack form exact, for type 6 alone |
| `sdk/src/input/input_system.cpp` | `input_live_file` (PC, for tests), from pgr4-nx |
| `tools/deko3d_glsl_opt.py`, `tools/glsl_pass_exclude.txt` | the `mbhalf`, `jumpsel` and `rawvin` passes; the eight shaders `negabs` leaves alone |
| `tools/tiny_calls.py` | **a fix for the base:** a function that calls another inlined one (`REX_INL(`) is not tiny |
| `tools/*.ps1`, `make_emu_toml.py`, `make_test_toml.py`, `pgr3_profile_functions.py` | PGR3's game folder and names |
| `docs/off-by-default.md` | PGR3's keys |

Not a difference, but new in this tree and of use to the base: the hook of `D3DVertexDeclaration_GetDeclaration`
(`sub_823CA6E0`, [pgr3-notes.md](pgr3-notes.md), "The DLC cars' lights and plates").

## Code generation

Port 768 makes every switch's number of cases exact. After a sync that touches `sdk/src/codegen` or `tools/`, generate
again (`tools/codegen.ps1`, `tools/gw_codegen.py`, `tools/post_codegen.py`), and run `post_codegen.py` again whenever a
`BANJO_RENUT_HOOK` is added: `tools/direct_calls.py` has turned the calls of every unhooked function into direct ones.
