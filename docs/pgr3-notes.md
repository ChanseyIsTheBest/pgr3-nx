# Project Gotham Racing 3 port: notes

This file records the port: what each step found, with its evidence. The project starts from a copy of the ultimate
base (`D:\renut-ultimate\base`, renut_nx_ultimate_base at 7455b9c9, ports 1-460: its files, not its history),
read-only. The method docs are renut-nx's (`D:\Banjo kazooie port\banjo-nx\docs`). The nearest ports:

- **Ridge Racer 6** (rr6-nx, `D:\ridge racer 6\rr6-nx`, read-only): XDK 2.0.2135, a non-LTCG launch title on Renut
  with its own XDK 2135 layer (device head, state tables, adapters for that XDK's texture and surface objects). Its
  layer is the model of this port's Renut (below).
- **Kameo** (kameo-nx, `D:\kameo\kameo-nx`): the same base XDK 2.0.2099, but linked with D3D9**LTCG** and ported at
  its title update's 2.0.2135; it runs the game's own device. Not the model here: PGR3 links D3D9 as a library.
- **Blur** (blur-nx, `D:\blur\blur-nx`, read-only): the same developer (Bizarre Creations), five years newer: its
  title update method, its Bink movies to H.265.
- ssasr-nx, pokersmash-nx: the strip of Katamari's game layer from the base.

The request (2026-11-30, 22:30 AEST): port Project Gotham Racing 3 to the PC and the Switch from the ultimate base, the
Switch the main goal; work uninterrupted until 10:37 pm AEST on 2026-12-01; the PC and Ryujinx only (no console,
nothing on its SD card, until the user says so); both executables (default.xex and gw.xex, Geometry Wars: Retro
Evolved); the title update ported; a package for the console by then. The progress log is
[pgr3-progress.md](pgr3-progress.md).

## Decisions (made without asking, as the request said)

| What | Decision | Why |
|---|---|---|
| Game files | `D:\projectgothamracing3\game` (`tools/extract_iso.py` of the PAL disc: 848 files, 6.0 GB), outside the repo | the request |
| Title update | `D:\projectgothamracing3\update` (`tools/stfs_extract.py`): `default.xexp` and `gw.xexp`, each copied beside its executable in the game folder; the generator applies `default.xexp` (and the runtime does too: `sdk/src/system/user_module.cpp`, a sibling `<xex>p`) | the request: generate from the patched images |
| `app/assets` | a junction to `D:\projectgothamracing3\game` | no second 6 GB copy on a disk with 18 GB free |
| Internal project name | `renut` (as the base) | its CMake, post-codegen passes and renderer glue name `renut_*`; the NRO, its title and the SD folder are pgr3-nx |
| Untracked build inputs | copied from the base's working tree: DXC (`app/thirdparty/reblue-XenosRecomp/thirdparty/dxc-bin`), SDL3's GPU shaders (`.hlsl`) and the other git-ignored third-party files, the host shader tools (`out/glslang`, `out/deko3d_tools`), the base's built generator (`sdk/out/win-amd64`) | git-ignored in the base (culdcept-nx's / pokersmash-nx's list) |
| Katamari's layer | taken out as ssasr-nx's strip did (the lists, PGO profiles, stage diagnostic, WMV movie hook, DLC unlock-pack list, its tomls, configs and icon); the macro names (`KATAMARI_BUILTIN_CONFIG`, `KATAMARI_RENUT_HOOKS`) stay the base's | the request |
| Player toml | `pgr3.toml` beside the NRO (`app/pgr3_switch.toml`), the built-in settings `app/pgr3_switch_defaults.toml`; `REX_SWITCH_TOML_NAME` set for the code-blocks swap | the base's design |
| MSAA | off (`msaa_level = 1`, the base's default) | the game's own count is the user's decision |
| Forwarder | none (three cores): `banjo_forwarder_program_id = ""` | Katamari's id is the user's Katamari forwarder |
| Icon | a plain placeholder (`tools/switch/icon/pgr3_icon.jpg`: the name on a gradient, no game art) | the user can replace it |
| NRO | "Project Gotham Racing 3", ChanseyIsTheBest, 0.1.0 | the base's author; below 1.0 until the user's console test |
| Hand-written natives | none | the request: only from a console profile |

## The game (2026-11-30)

- Disc: XGD2, the PAL edition, 7.8 GB image, 848 files, 6.0 GB extracted.
- `default.xex` (6,008,832 bytes): title **4D5307D1**, version 0.0.0.4; base `0x82000000`, entry `0x8236EE60`, image
  `0x980000` (9.5 MB); AES + basic compression.
- XDK: every static library **2.0.2099** (XRTLLIB and XAPILIB QFE 11, D3D9 QFE 6, D3DX9 3, XBOXKRNL 3, XAUD 9,
  LIBCMT 3, XGRAPHC 3, XONLINE 9, XHV 12, XMP 7). **D3D9, not D3D9LTCG**: the game calls Direct3D's functions (Kameo,
  the same XDK, inlined them). D3D's build qword at `0x82527778` reads `0x0002000008334006`, 2.0.2099 QFE 6, in the
  patched image too.
- The PE header inside the image says ImageBase `0x00400000` (the XEX loads it at `0x82000000`): three post-codegen
  tools read the base from there (below).
- Sections (from the patched image's PE header, at `0x82000000`): `.rdata` `82000400-82127F78`, `.pdata`
  `82128000-8213DC88`, `BINKBSS`, `.text` `82150000-824F0C78`, `BINK` `824F0E00-8250122C` (code: the Bink library),
  `.data` `82510000-8294BBD8`, `BINKDATA`, `.tls`, `.XEXID`, `.idata`, `.XBLD`, `.reloc`.
- `gw.xex` (438,272 bytes): Geometry Wars: Retro Evolved, title 4D5307D1, entry `0x82029DA8`, XDK 2.0.2099 (D3D9,
  XGRAPHC, XNET, XAUD, XMP; no XHV); its data in `GeometryWars\`.

### The title update (2026-11-30)

- Package `TU_16L61UH_0000000000000.0000000000184`: "Project Gotham Racing 3 Title Update #5" (LIVE, title 4D5307D1,
  content type 000B0000, 243 blocks; its folder is named after the media id 75528D49), two files: `default.xexp`
  (987,136 bytes) and `gw.xexp` (4,096 bytes).
- The generator: "XEX patch applied successfully: base version: 0.0.0.0, new version: 0.0.5.4", "0 function table
  entries written again (the base image covered them)". The patched executable: version **0.0.5.4**, file time
  2006-10-05 15:57:43 UTC, media id 75528D49, image `0xA40000` (10.25 MB, 768 KB larger than the disc's).

## Code generation (2026-11-30)

- Config: `app/renut_config.toml`, the base's codegen keys that need no per-game audit.
- First run: one "target not in any function", `0x824131F0`, a function reached only by a this-adjusting thunk's tail
  jump (`0x8241A548`: `addi r3,r3,4; b 0x824131F0`), right after its neighbour's tail branch: declared
  (`app/config/renut_funcs.toml`).
- Second run: "Unresolved b target 0x824658E4 from 0x82465810": sub_82465300 keeps a frame pointer
  (`addi r31,r1,-2528`); its two catch funclets (`0x8246581C`, `0x82465884`) sit inline between its body and its
  epilogue, and the body ends with `b 0x824658E4` over them. The epilogue is declared as its own function
  (`share_registers`: it reads the parent's r31). Then 133 files, 9 s.
- **Pointer sweep** (`tools/pointer_fixpoint.py --image out/renut_image.bin`): 7,145 gaps, 56 candidates, 53 accepted
  (3 without code), fixpoint in pass 2; one "built at" (`0x823FC3D8`, built 0x38 after itself: not katamari-nx's
  jump-table shape). **Gap sweep** (`tools/gap_sweep.py`): 555 candidates, 31 accepted, fixpoint.
  `tools/override_labels_check.py`: 0 suspicious of 84.
- **Built pointers** (`tools/built_ptr_scan.py`, port 191): 0 candidates (16,617 functions registered, 11,153
  `.pdata` functions).
- **Jump tables** (`tools/switch_check.py --code 82150000:8250122C`): 555 `bctr` (234 absolute, 303 indirect, 4 byte, 14
  half); 252 switches and 50 indirect calls generated; truncated 0, wrong targets 0, missed 0. Two with no bound the
  checker reads (`sub_824837F8`, `sub_82487B98`, half tables): both bounded by `cmplwi r11,7; bgt` (8 cases, 8
  generated). Two odd shapes (`0x82474E48`, `0x82476390`) generated as indirect calls.
- **setjmp / longjmp** by shape: setjmp `0x8247F3D0` (a hook word check `lis r4,0x8295; lwz r0,-17464(r4); bnectr`,
  then `stfd f14,0(r3)` ..., the image's only one), 7 callers; longjmp `0x8247F2B0` (`lfd f14,0(r7)` at +0x3C, the
  only one), 11 callers.
- **Register diet** (all on, `non_volatile_as_local_keep = ["v64-v127"]` from the start, katamari-nx's rc3 finding).
  `tools/non_argument_audit.py --noreturn=8247F2B0` on code generated WITHOUT the options: ENTRY 608 (the save /
  restore helpers, kept by name; MSVC unwind funclets `addi r31,r12,-N`; the stack probe `sub_8247F284`,
  `neg r11,r12`), RET 4, HANDOVER 0: 397 functions kept (`tools/diet_keep_list.py`). `tools/read_before_write.py` on
  code generated WITH the options: setjmp itself and its callers' `env.*` copies (handled by the generator), nothing
  else: **no other `share_registers` needed**. `--with-option`: one HANDOVER, `sub_823E9550` -> `sub_823FC698` r11,
  both setjmp callers: the callee's only read of r11 is the generator's `env.r11 = r11` save (a volatile register,
  dead after a longjmp back).

### Post-codegen: the image base (2026-11-30)

`tools/ro_constants.py` stopped ("not the image this code was generated from"): it, `tools/flush_mode_flow.py` (the
entry point among the addresses in the image) and `tools/crt_signatures.py` read the image base from the PE header,
which says `0x00400000` in this XDK's executables. Each now takes `0x82000000` when the header's base is not a 360
address (a handoff for the base: `out/` in the port folder).

## Renut at XDK 2.0.2099 (2026-11-30)

The base's Renut stands at Katamari's XDK 2.0.5632. PGR3's Direct3D is far older; Ridge Racer 6's port (XDK 2.0.2135)
already runs Renut on an XDK this old, with Renut's own device in Katamari's layout except its head, which sits where
that XDK's inline code writes (ring +0, count +12, dirty masks +16, state tables +0x60 / +0x1E4 / +0x234), and
adapters for the XDK's own texture and surface objects (the game's loaders and D3DX read them).

**Measured:**

- `tools/xdk_sigmatch.py hooks` on rr6-nx's tree (base-sync: its bound hooks at RR6's addresses) wrote a `struct`
  table of 260 signatures (`out/xdk_2.0.2135_rr6_sigs.json`); `find` in PGR3: **234 single hits**, 26 not found. The
  `struct` mask keeps field offsets, so those 234 functions read the same device fields in both XDKs: the device head
  and state tables are 2135's.
- The 26 with the `address` mask: 10 single hits (their field offsets differ: DrawVertices, DrawIndexedVertices,
  DrawVerticesUP, BeginVertices, EndVertices, SetVertexShader, the viewport-enable state, KickOff, BlockOnFence,
  CreateDevice), 2 ambiguous.
- The state tables, found by RR6's 97 render and 20 sampler defaults: **`0x825271F0`** and **`0x82527680`** (RR6
  `0x823763E0` / `0x82376870`), the same defaults row for row. Their getters and setters agree with the signature hits
  for all 202 state hooks both have, none disagrees; 6 more by their rows (PresentInterval, the four
  HighPrecisionBlendEnable setters).
- By token alignment between paired neighbours (`out/neigh_match.py`): Resolve `sub_823CEF68` (0.963),
  SetRenderTarget `sub_823CE288` (0.862), SetDepthStencilSurface `sub_823CE620` (0.867), SetViewport `sub_823CDBA0`
  (0.874).
- **No D3DDevice_Present**: the game's frame end `sub_821507A0` calls Resolve (flags 0x300 into the front buffer) and
  Swap itself. Swap is `sub_823CADB8`, the image's only VdSwap caller, (device, front buffer, 0): bound to the base's
  Swap hook (Blur's case).
- Not linked in this game: CreateVertexBuffer, CreateIndexBuffer (no `lis rX,0x0101` anywhere: the game makes its own
  vertex buffer headers), GetRenderTarget, GetDepthStencilSurface, GetViewport.
- Data: the caps table `0x820E83E0` (GetDeviceCaps' 304 bytes, the same as RR6's), the format table `0x820E81C8` (the
  same 128 bytes), the VdGlobalDevice import slot `0x820005A0`, the build qword `0x82527778`.
- RR6's imports of XDK functions, each a single `struct` hit: GetCurrentThreadId `sub_823C1FD0`, XMemFree
  `sub_823C5350`, D3DResource AddRef / Release / GetType / destroy `sub_823D4220` / `47A0` / `4288` / `4338`,
  CreateSurface `sub_823D34A0`, the surface's GetDesc `sub_823D37A8`.

**What was taken from rr6-nx:** its d3d layer only (`d3d.h`, `d3d_native.h`, `d3d_native_state.cpp`,
`hooks/*.cpp`), three-way merged from the base at port 264 (rr6-nx base-sync's last base port) into this tree (port
460): five conflicts, each resolved with the base's newer form and RR6's XDK change (the dirty masks at +16 in the
base's new TouchTags and Pending, the Flags gamma hooks, the BeginIndexedVertices block). Its renderer files outside
d3d/ are either in the base already (ports 43-47) or RR6's own diagnostics. Then `tools/renut_hook_remap_pgr3.py`:
254 hooks moved, 6 unbound, 8 imports moved.

## Geometry Wars: the launch (2026-11-30, read from the code)

- The string `GAME:\gw.xex` is at `0x820DBC50`. `sub_823750B8` (the arcade cabinet's start) writes a flag into the
  profile (`sub_822C8C18`), sets one byte of launch data (`XamLoaderSetLaunchData`, from `0x82004700` or
  `0x820DBC4C`), and calls `sub_823C78F8("GAME:\gw.xex", 0)`, which calls `XamLoaderLaunchTitle`.
- The SDK's `XamLoaderLaunchTitle` (`sdk/src/kernel/xam/xam_info.cpp`) relaunches only the title's own executable
  (port 205, sims3-nx's, on the Switch); any other path ends the title. The generator supports `[[modules]]` (XEX DLLs)
  in a manifest; a second title is something else (to do).

## What the PC runs needed (2026-12-01)

| Symptom | Cause | Fix |
|---|---|---|
| Exit C000008F (an inexact result) on the audio worker, in the game's XAudio mixer (sub_8241B728 ...) 7 s in | `XHostThread::Execute` never seeded its context's FPSCR from the host (`InitHost`, which XThread::Execute does): the guest's first flush-mode switch wrote `csr \| FlushMask` over 0, an MXCSR with FTZ / DAZ and every exception unmasked | `sdk/src/system/xthread.cpp`: the host thread's context starts from the host's word (handoff for the base: rr6-nx and kameo-nx masked the exception per game) |
| The shader dump found 0 of the executable's 332 containers | `tools/renut_shader_dump.py` checked 0x11 headers only (port 410 had added the 0x0E magic, not its layout) | rr6-nx's 0x0E check (`IsContainer0E`): 105 vertex, 227 pixel, 305 distinct (handoff) |
| `[FATAL] Call to invalid or unregistered function at guest address 0x00400000` from `sub_823D04E8` while the front end loaded a car | XDK 2.0.2099's ring-segment allocator calls the allocator D3D keeps in the device (+0x3524, context +0x3528); Renut's device holds Katamari's fields there | hooked (`Pgr3RingSegment_hook`, hooks/device.cpp): space made as BeginRingBig makes it, success returned. Katamari's counterpart (sub_824DF5F8) and RR6's (sub_8225A9D8) are unhooked there |
| The front end stopped after its first frames (the game thread spinning in KfAcquireSpinLock; audio went on) | **predicated tiling**, which Ridge Racer 6 never used: EndTiling `sub_823D88D0` (unhooked) ran D3D's own tile replay (`sub_823DFEE0`) on Renut's device and took a spin lock at device +0x2900 that Renut's device never frees (`sub_823D0A00`; found with `tools/hang_dump.ps1`, the PDB and llvm-symbolizer) | BeginTiling `sub_823D85A8` / EndTiling `sub_823D88D0` bound to the base's raw Katamari forms (the game's calls pass Katamari's full public arguments), SetPredication `sub_823D84D8` to its hook |
| No frame presented or captured ("no hay imagen del juego") | the game swaps its own front buffer, an XDK 2099 texture; Renut keeps those under rr6-nx's shadow | the Swap hook maps it as the Resolve hook does (`native::Rr6TextureShadow`) |
| 18 run-time vertex shaders missing ("not in the shader cache"), 30,588 draws skipped in 10 s | they read NORMAL2, which the vertex input table had no location for; DXC refused the mixed explicit / implicit locations | `RENUT_VERTEX_INPUT_NORMAL2` (shader_common.h): NORMAL2 at location 29, free while POSITION5-7 are off (on here; a base handoff, off there) |
| The 3D front end (1024x600, a 7e3 HDR target, about 3,300 draws a frame) presented black; its draws had the host viewport "-16384 96 1024 600" and the scissor "0 96 0 600" (zero width) | nine XDK 2099 functions the game calls were unhooked and wrote the 2099 device layout over Renut's (Katamari's): SetScissorRect `sub_823CDAD8` (it wrote +0x3220 and +0x2D04 / +0x2D08: in Renut's layout the window offset), the boolean-constant setter `sub_823CA040` (it writes from +0x2790: SetPixelShaderConstantB, Renut's layout too; first taken for one 256-bit array with the vertex shader's half first, which left the pixel shader's bools unset: the material shader's `g_textureSet_N` branches went wrong, the trees' leaves drew as grey or wrongly textured squares and the trackside signs blurred, until it was bound to Renut's SetPixelShaderConstantB), float constants written into the ring `sub_823D8E08` (a SET_CONSTANT packet the game fills: the vertex shader's matrices at c0 / c64; nothing reads the ring here), InsertFence `sub_823D1280`, IsFencePending `sub_823D12B8`, InsertCallback `sub_823D1498`, SynchronizeToPresentationInterval `sub_823CAC48`, Acquire / ReleaseThreadOwnership `sub_823D59A8` / `sub_823D59E8` (found by `tools/pgr3/d3d_entries.py`: unhooked functions of the D3D range the game calls, and `tools/pgr3/offset_users.py`: 2099 offsets) | bound: Renut's handlers, `Pgr3BeginShaderConstantF4_hook` (returns the device's own constants, `m_Constants` +0x780 / +0x1780, marked pending, for the caller to fill), `Pgr3InsertFence_hook`; gw.xex's twins where it links them (3). That was not all: the window offset was still -16384 |
| ... the same, with the nine bound | XDK 2099 keeps flag bytes at device +0x28C0-0x28C2, where Renut (Katamari's layout) keeps PA_SC_WINDOW_OFFSET, and a word at +0x28C8 (Renut's window scissor). D3DDevice_Reset `sub_823D5938` (the game calls it once, `sub_821B51F0`) remakes D3D's frame buffers (`sub_823DC520`), which sets +0x28C2 bit 0x40: window offset x bit 14 (-16384) for the rest of the run, the scissor cut to nothing. Others the game calls set the same bytes: ClearF `sub_823D5158` (4 sites; Clear calls it too), BeginZPass / EndZPass `sub_823D8BE0` / `sub_823D8D70` (the scene renderer `sub_8229EFC0`; EndZPass ran D3D's tile replay), the occlusion query's Issue `sub_823D6100` (+512 inside each query) and GetData `sub_823D6288` (found with `tools/pgr3/offset_users.py` for +0x28C0-0x28C8 and `tools/pgr3/reach.py`: which of their writers the game reaches through unhooked functions) | bound: ClearF to Renut's handler (the same registers), `Pgr3Reset_hook` (S_OK: Renut presents the game's own front buffer), BeginZPass / EndZPass no-ops (each draw drawn once, whole), the query: Issue a no-op, GetData answered as D3D answers with no reports (1 sample, S_OK; **a known difference**: the sun glare's occlusion is not measured). 2026-12-01 (the user: "please fix the sun glare"): with `renut_occlusion_real` (on in the Switch's built-in settings; deko3d only) the glare's queries are counted on the GPU: Issue hands the base's port-395 machinery each BEGIN / END (samples-passed reports in the render thread's stream), GetData answers the newest of the query's last pairs the GPU has written, in the console's samples (render scale² and msaa_level against the game's MSAA divided out), S_FALSE with {1, 0, 0, 1} until one is in (the game then keeps the source's last visibility, as on the console). The PC (Vulkan) keeps the old answer |

**The calling convention (2026-12-01, the tree with every hook):** `tools/cc_entry_census.py`: "pointer-reached functions
reading v0 or v32-v63 on entry (must be none): none". `tools/cc_exit_census.py`: 3,112 indirect call sites, 4 with an
EXIT_DEAD register read after the call, all value-independent: `sub_823D9DE8`'s three (r0) are the operand of the
unconditional trap `twi 31,r0,22` at its end; `sub_8233DFC8`'s r11 follows a call to `sub_8247C080` (the CRT's exit:
`sub_8247BF10`, atexit handlers then `sub_824F0C18`), which never returns. The liveness ABI options stay as the base has
them.

The boot: the Bizarre Creations, Microsoft Game Studios and Dolby logos and the intro (Bink, the game's own decoder:
the executable has `BINK` / `BINKDATA` sections), then the front end: `UI\Movies\in_world.bik`, the cube maps, the cars.
The music: `XMPPlayTitlePlaylist` (the radio, WMA through the XMP library's XMsg calls).

## Geometry Wars: Retro Evolved (gw.xex) (2026-12-01)

**How the game starts it and how it returns (read from both executables' code):**

- PGR3: the garage's arcade cabinet offers "PLAY GEOMETRY WARS 1" and "2" (`IDS_GARAGE_PLAY_ARCADE1/2`; the dialogs
  `IDS_GEOMETRY_WARS1/2`: "Your progress will now be saved"). `sub_823750B8` saves (`sub_822C8C18`), sets one byte of
  launch data (`XamLoaderSetLaunchData`, from `0x82004700` for one, `0x820DBC4C` for the other) and calls
  `sub_823C78F8("GAME:\gw.xex", 0)` -> `XamLoaderLaunchTitle`.
- gw.xex reads the launch data at its start (`sub_820C9520`: `XamLoaderGetLaunchData`); to quit it sets two bytes of
  launch data, "GW" (`0x82014884`, `sub_820BE5B8` / `sub_820BE6E8`), and launches `GAME:\default.xex` (`sub_820295C0`;
  the string at `0x82014890`). Its `xstart` ends in `XamLoaderTerminateTitle`.
- default.xex imports no `XamLoaderGetLaunchData`: after Geometry Wars it starts afresh (logos, intro, title); the
  cabinet saved its progress before the launch. (An earlier note here said it reads the launch data back: wrong.)

**How the port runs both (one program):**

- Code generation: `app/gw/gw_manifest.toml` / `gw_config.toml` (project "gw", the base's no-audit keys, no register
  diet), `tools/gw_codegen.py` (the generator into `app/generated_gw`, then the names both trees define given a `gw_`
  prefix: the 236 save / restore helpers and `xstart`; `PPCImageConfig` / `PPCFuncMappings` as `Gw*`). gw's code range
  `0x82020000-0x820DE30C` does not meet default.xex's (`0x82150000-`), so the `sub_` names never collide (the tool
  checks). The title update's `gw.xexp` (4 KB) applies: version 0.0.5.4. No post-codegen pass on gw's tree (they are
  optimisations, written for the main tree).
- Sweeps (`tools/gw_sweeps.py`, the base's two sweep tools pointed at gw's tree): pointer sweep 18, gap sweep 9
  (`app/gw/gw_overrides.toml`); `built_ptr_scan` 0. A this-adjusting thunk's tail target (`0x82075140`, the same XDK
  code as default.xex's `0x824131F0`) declared by hand. The first run stopped on `0x8205C550` before the sweeps; the
  sweep found it.
- Build: `gw_recomp` (an OBJECT library of `app/generated_gw` with its own PCH), linked into the program
  (`PGR3_GEOMETRY_WARS`, ON), with the game modules' generated-code flags.
- At start `src/pgr3_title.cpp` chooses the executable: `relaunch_title.txt` beside the program (written by the
  loader, read once and removed), else `--pgr3_title=gw` on the command line (tests), else the game. The app gives the
  runtime that executable's image (`GwPPCImageConfig`) and XEX path (`OnLoadXexImage`).
- The switch (`sdk/src/kernel/xam/xam_info.cpp`, `xam_relaunch_titles`, "gw.xex" here): a XamLoaderLaunchTitle of a
  carried executable, or of default.xex from it, leaves the launch data in `relaunch.bin` and the name in
  `relaunch_title.txt` beside the program and starts the program again: on the Switch through the homebrew loader's
  next load (port 205's path, sims3-nx's), on the PC as a new process with the same command line. Ryujinx starts an
  NRO without the homebrew loader, so the switch itself is a console test.
- Renut: gw.xex links the same Direct3D (D3D9 2.0.2099.6). `tools/xdk_sigmatch.py`'s struct table of this port's bound
  hooks finds 247 of 255 in gw.xex once each (not linked there: DrawIndexedVertices, DrawVerticesUP, Begin/EndVertices,
  SetIndices, the index buffer's Lock / Unlock, ArrayTexture UnlockRect); its ring-segment allocator is `sub_820379F8`.
  `tools/gw_renut_hooks.py` gives each hook line a twin at gw's address (248), and makes the data the hooks read from
  the image a choice on the running executable: the state tables (`0x820E02A8` / `0x820E0738`), the caps table
  (`0x820016D8`) and format table (`0x82001460`, the same bytes), the VdGlobalDevice import slot (`0x82000514`), the
  build qword (`0x820E0880`), and the 8 XDK functions the hooks call (`sub_82094AB0` GetCurrentThreadId, ...).
- gw.xex's image holds 4 shader containers (1 vertex, 3 pixel), added to the dump.

**Where Geometry Wars stands (2026-12-01 06:15): it runs and draws on the PC (the grid, the ships, the glow, the HUD, the
menus), and the cabinet's round trip works there.** (At 03:35 its main pass still went to the wrong surface and the
cabinet failed safely.) The PC runs (`--pgr3_title=gw`), each fix with the run that showed it:

| Symptom | Cause | Fix |
|---|---|---|
| `[FATAL] Call to ... 0x00000000` at start (lr `0x8205BF94`) | D3DX's image loader (`sub_82048C10`) tries each decoder in turn; libjpeg's (`sub_820470D8`, its setjmp at `0x82047128`) met no JPEG and longjmped, which cannot return to its setjmp unless the generator knows them: the marker reader went on with the buffer's r31 (0) and called a null error handler (host backtrace: `tools/lldb_trap.ps1` + llvm-symbolizer) | `gw_config.toml`: `setjmp_address = 0x82099520`, `longjmp_address = 0x820992F0` (default.xex's shapes) |
| No frame presented | gw.xex links `D3DDevice_Present` (`sub_82032CF8`), unhooked: it read the 2099 device's automatic buffers (+0x3678 / +0x367C) | bound to Renut's Present; `D3DDevice_GetTexture` (`sub_82030368`) to the game's own objects (`Rr6GetTexture`) |
| Black frames, no blending ("blend 00010001" on every draw) | `D3DDevice_SetBlendState` (`sub_820305A0`, the 2099 layout's +0x2D78) | `native::SetBlendState` (a D3DBLENDSTATE is RB_BLENDCONTROL's word) |
| The primary ring written from game code | `sub_82037480` (raw packets) and `sub_82037AC0` (INDIRECT_BUFFER + CP_RB_WPTR), indexed by +0x28CC (Renut's viewport X scale) | no-ops; gw's display reset `sub_82040BB0` (the 2099 frame-buffer remake, the +0x28C2 bit 0x40 again) a no-op too (not reached in these runs) |
| The game's draws (92,048 vertices a frame) went to a 16x64 target, black on screen | `sub_82030368` is D3DDevice_GetRenderTarget, not GetTexture: it reads +0x30F8, the 2099 device's render targets (2099's SetRenderTarget stores there; Renut keeps its texture slots there). Bound first to a GetTexture handler, so the game's save-and-restore of render target 0 around its glow passes put a 16x64 texture back as the target (found with a raw SetRenderTarget hook logging the caller and the header's words: `010B0002 ...`, a texture) | bound to `Rr6GetRenderTarget` |


**The cabinet now:** a relaunch into gw.xex runs it (`--pgr3_geometry_wars=false` brings the fail-safe back). Checked on
the PC (out/pc_runs/gwtrip5): `relaunch_title.txt` naming gw.xex and PGR3's launch byte ('1': Retro Evolved) beside the
program, gw.xex started into its game; START, the left stick (its menus do not take the D-pad) to "Return to main menu",
Yes, "Return to PGR3", Yes: `XamLoaderLaunchTitle 'GAME:\default.xex', 2 bytes of launch data` ("GW"), the program
started again as a new process, which loaded default.xex and its update. The Switch's relaunch is the homebrew
loader's next load (port 205's): Ryujinx starts NROs without it, so the console tests it.

**The cabinet until 06:10 (the fail-safe, still there):** a relaunch into gw.xex starts the game again instead (the log's
"[pgr3] starting Project Gotham Racing 3 (default.xex) (relaunch_title.txt: 'gw.xex'; Geometry Wars is not ready in
this build ...)"), as the console does after a game of Geometry Wars, and removes the launch data left for gw.xex.
`--pgr3_geometry_wars=true` on the command line runs it (a test switch; the choice is made before the tomls are read).
Checked on the PC with a `relaunch_title.txt` naming gw.xex: PGR3 started, its logos and front end as usual.

**The single-executable assumptions this met in the base:** one `PPCImageConfig` / `PPCFuncMappings` and one `xstart`
per program (the generator's names: gw's tree renamed); one image address range (the two do not overlap, so both
trees' functions register in one table: the running one's only); the XEX path given at start (`OnLoadXexImage`);
port 205's relaunch only for the executable's own name (`xam_relaunch_titles`); every Renut hook bound to one
address (each gets a twin); the data hooks read from the image (state tables, caps, imports) as constants (a choice on
the running executable).

## The Switch build and Ryujinx (2026-12-01)

- The shader package (`tools/switch_shaders.ps1`, on `out/renut_shader_dump`: the image's 305 containers, gw.xex's 4 and
  the PC runs' captures): 312 of 313 compile (106 vertex, 206 pixel). The one left out, `ps_807A8326331013D0` (a 3 KB
  container, never seen in a draw log of these runs), translates to 51,031 lines (2.4 MB) of GLSL, a loop unrolled
  whole; uam had worked 29 minutes and grown to 2.6 GB on it when it was stopped (the package counts it as failed: its
  draws, if any, are skipped). A handoff for the base: a size limit or a loop-unroll cap before uam.
- The NRO: `tools/build_switch.bat` (`app/out/switch`, every shader built in): 45.5 MB, Geometry Wars' tree in it.
- Ryujinx, the first run (`out/emu_runs/ryu1`, 240 s, `out/ryu_test.toml`: captures every 15 s, the verify keys): the
  logos, the intro and the 2D front end (the career menu, the championship select with its Bink video wall) at 59-60
  fps. In the 3D garage the renderer waited on run-time uam compiles of specialised variants of a 508 KB pixel shader
  (stage 4, base hash `96bbed7a57e3fd7e`): 47 s each in the emulator ("uam: BLOCKING (a draw waits) run-time variant");
  the captures say "no hay imagen del juego" meanwhile. The DKSH variant cache (`tools/deko3d_variant_cache.py
  --generic --list <the SD's pipeline_list.bin> --runtime-log <the run's log> --merge <the SD's deko3d_shaders.bin>`,
  katamari-nx's recipe) is the answer: 149 pipelines, 412 stage variants.

## The hooks' argument registers against Katamari's (2026-12-01)

`tools/arg_regs_compare.py` (ilomilo-nx's) on the 248 bindings whose comment names Katamari's address
(`out/renut_map/kat_game_pairs.txt`, made from those comments): 239 read the same registers on entry, 9 differ:

| Hook | Katamari reads | PGR3 reads | Verdict |
|---|---|---|---|
| Direct3D_CreateDevice | r4 r6 r7 r8 | r6 r7 r8 | the device type (r4) is not read by 2099; the game's call passes 1 (the log's "device (type 1)"): fine |
| SynchronizeToPresentationInterval | r3 r4 | r3 | the hook ignores r4: fine |
| DrawVerticesUP | r3 r5 r6 r7 | r3 r4 r5 r6 r7 | the hook takes the primitive type from r4: fine |
| VertexBuffer_Lock / IndexBuffer_Lock | r3 r5 r6 | r3 r4 r5 r6 | 2099 reads the offset; the adapter returns base + offset: fine |
| SetTexture | r3 r4 r5 r6 | r3 r4 r5 | the hook takes three: fine |
| SetStreamSource | r3 - r8 | r3 - r7 | the hook takes five: fine |
| SetViewport | r4 | r3 r4 | the hook takes the device from r3, which the game passes: fine |
| SetShaderGPRAllocation | r3 r4 r5 r6 | r3 r5 r6 | **2099 always allocates (the flags-0 form); one of the five call sites leaves r4 as it was, and Renut's handler branches on r4's bit 0: bound to `Pgr3SetShaderGPRAllocation_hook` (flags 0)** |

## Renderer settings decided from the game (2026-12-01)

- **banjo_late_input** stays on: PGR3 reads its controller where Swap's thread delays it ("late input: the first
  controller read of a frame delayed 1.2-1.8 ms on average", 590-600 frames a 10 s window, the frame rate held).
- **SMAA** runs after the game's final composite: `banjo_renut_smaa_after_ps = "1A2FBF8FB0530BB6"` (the last full-screen
  draw before the HUD, once a frame at 1024x600 in the race and the 3D front end; the frame before: the scene, a 64x64
  luminance chain, a 341x200 bloom, the composite `1644DE06BC00BA2C` then `1A2FBF8FB0530BB6`, then the HUD).
- **The render resolution**: PGR3 draws its 3D frames at 1024x600 and its 2D front end at 1280x720 (the console's own
  resolutions), presented through its own front buffer.
- **MSAA**: the base's 1 sample (the game asks for none of its own in the scenes logged: its targets are single-sample).
- **The device layout guard**: clean in every run (the float constants where d3d.h has them: SetVertexShaderConstantF
  `sub_823C9DB0` writes +0x780, SetPixelShaderConstantB +0x2790).
- **The shader census**: the image's 305 containers plus gw.xex's 4; the data files (`.pak`, `.pak_hrd`, `.stream2`,
  `.xpr`, `.pk2`, `.gm3`) hold none (out/shader_scan.py, 2026-12-01); the game also assembles shaders at run time (18 vertex
  shaders, `sub_821DA180` builds containers), which the PC runs capture into the dump (313 now): areas not played may
  still lack some on the Switch until a PC run has seen them.

## Machine copies (2026-12-01, the porting prompt's step 6)

- The profile: the PC build's sampler (`banjo_pc_profile_s = 10`, `banjo_pc_profile_top = 300`, out/pc_runs/prof1: 160 s,
  the front end to a London race): 1,160 guest functions sampled. The hottest a second of the whole run: `sub_82412BF8`
  2.2 %, `sub_82410420` 1.9 %, `sub_821B0AA8` 1.6 %, `sub_82478FF0` 1.3 %, `sub_822291F0` 1.1 % (4.7 % of the main
  thread's samples); a flat profile.
- `tools/pc_hot_bulk.py --min-samples 1 --write app/src/cpu/hot/localized_bulk.txt`: 860 taken (left out: 27 hooked,
  261 small, 9 tiny leaves, 2 with raw guest access, 1 calling longjmp). No hand-written native (none without a console
  profile).
- The PC verify (`tools/run_pc_verify.ps1`, out/pc_runs/verify1, 360 s to the race): 858 of 860 reached, 270.5 M calls
  compared, two copies differed and are marked `off` in the list: `sub_82287B20` and `sub_823E2C50`, each one byte
  written 0x7F where the generated original writes 0xFF (a NaN's sign: x86's default NaN is negative, the Xenon's and
  the A57's positive), 3 passes in a row each. The other self-checks: 0 differences (the r1 mirror after 981 M calls,
  1.15 G loads folded, 27.5 M stack forwards, the flush-mode flow).
- Not yet: a Ryujinx (ARM) profile for a second batch, and the eligible-functions batches with no profile.

## Five cities against the emulated GPU (2026-12-01, the user: "check some other tracks ingame for visual issues as well vs emulated renderer")

`tools/pgr3_city_compare.sh`: a Playtime street race in each city (Tokyo, Las Vegas, New York, London, the Nurburgring;
1 lap, no opponents, the default route and car, the accelerator held), drawn by Renut and by the SDK's emulated GPU
(`--banjo_renderer=emulated --gpu_plugin=xenos`: Renut off, its hooks run the game's own Direct3D, the reference), PNG
captures every 3 s (out/pc_runs/cmp_<city>_<renut|emu>, game imagery: not committed). The route first backs out to the
title screen with B (the two renderers reach it tens of seconds apart), and every press is held for 4 controller reads
(the new `input_script` form `A@4r`: PGR3 reads user 0 about 4 times a game frame on both renderers, measured 60 reads
in 248 ms with Renut, 483 ms with the emulated GPU), so the same presses take both to the same race.

Found: the picture matches in every city (geometry, textures, lighting and shadows, sky, the HUD, the start's faded
car, which the emulated GPU draws too), except the **speed motion blur**, weaker or absent with Renut (Tokyo at 101 mph:
the reference smears the trees and walls, Renut's frame is sharp). Cause: PGR3 asks for D3DPRESENT_INTERVAL_TWO
(`sub_821B53A8` stores 2 at the present parameters' +52), 30 fps on the 360, and Renut ignored the interval: the game
ran at the display's pace or faster (72-98 game frames a second in a PC race), and the blur follows the camera's
movement in one frame. With `--frame_cap=30` the blur comes back as the reference's (Tokyo 142-148 s). Fixed:
`frame_cap = "Game"`, the new default (katamari_keys.cpp, the menu's first choice): the game's own interval, read at
CreateDevice (`renutSetPresentationInterval`): 2 -> 30, 4 -> 20, 8 -> 15 frames a second, otherwise as "Off" (Geometry
Wars and other games that ask for every refresh). "Off" stays for players who want 60 (smoother, the blur weaker). The user, asked whether to keep the console's 30 by default: "Keep 30 fps". On
the PC's vsynced window the 30 cap measured 24-29 game frames a second (its release aligns to the display's refresh).

## The sun glare in Ryujinx, and uam on the blown-up shaders (2026-12-01)

Three long Ryujinx runs aimed at a Tokyo race to see the glare's queries counted (out/ryu_glare.toml: the city route,
every press '@4r'). ryuglare1 reached the race's countdown at 529 s and then ran at about 1.5 game frames a second: the
run ended before the glare drew (on the PC its first query comes about 4 s of game time after the race starts).
ryuglare2 stopped at the options screen (one press used up while a screen loaded); START also accepts that screen, so
the route now ends with three STARTs. ryuglare3 started the race's load and **crashed in uam** (Ryujinx: an invalid
access at address 0 in nv50_ir's `BanjoLiveness::build`), compiling a run-time variant of `ps_96ACDB44E6073A72`: 647 KB
of GLSL, from a 105 KB shader whose dispatcher has 64 cases. The PC's uam fails on the same variant (the DKSH cache
build: "uam failed for 2861C6F38491592A", no message), so it is the shader, not the emulator; a console would meet it
at that race's load as well.

It is the stalled shader's blow-up again (SPIRV-Cross duplicating fall-through tails): 33 pixel shaders' GLSL passes
300 KB (23 of them 1.2-1.7 MB; 58-78 cases each). `tools/pgr3_no_fallthrough.py --hash-file
tools/pgr3_no_fallthrough_hashes.txt` now rewrites those 33 and `807A8326331013D0` before translation (the same
execution: each case ends with the jump its fall-through stood for). A dispatcher's case count alone does not pick them
(shaders of 56-84 cases stay under 300 KB), hence the list.

**The glare's queries in Ryujinx (run ryuglare5, a Tokyo daytime race at about 9 game frames a second, docked 1080):**
with the never-issued answer fixed (S_OK, no counts, as the console's GetData; S_FALSE there had stopped every glare
query, run ryuglare4), the game issued its query (40C604A0) every frame it could: the report ring made, then counts from
the GPU (462,208, 187,200, 194,208 samples in the console's units), 4,180 answers with a count and 1,818 "not in yet"
(S_FALSE: the game keeps the source's last value that frame), 2 never issued or stale (the first, and one that waited
over a second while the emulator compiled), 0 with 0 samples (the sun was not hidden in that stretch). No uam compile in
the race (the DKSH cache v4), no crash. The units (render scale 1080 / 600 squared and one host sample against the
game's MSAA divided out) are derived, not measured against a console.

## uam's crash fixed in the compiler (2026-12-01, the user: "could you fix this uam issue?")

The rewrite above keeps the shaders small; the compiler itself still crashed on the blown-up variant, and any other
shader that spills the same way would meet it. Reproduced on the PC: `tools/switch_shaders.ps1 -Original` translates
the shaders without the rewrite into out/deko3d_shaders_original (GLSL only, nothing packaged); the crashing variant's
text rebuilt from the Ryujinx log (the shader's GLSL with its ten `#define SPIRV_CROSS_CONSTANT_ID_` lines: 647,361
bytes, the size the log gives). The PC's uam: a segmentation fault after 5 s; Windows' crash record: an access
violation in `nv50_ir::Interval::overlaps`; uam built with AddressSanitizer (devkitPro's MSYS2 clang, as
tools/deko3d_build_tools.sh, `-fsanitize=address`): **a heap use-after-free in the register allocator**,
`GCRA::checkInterference` reading a `ValueDef` freed by `SpillCodeInserter::run`'s `delete_Instruction`.

Cause (Mesa's nv50_ir, not the base's passes): coalescing copies a joined value's definitions into its representative
(`rep->defs.insert(...)`, and into an intermediate representative when joins chain); after a failed round,
`GCRA::cleanup(false)` removed only what each joined value still listed itself. The spill code runs before it and
deletes pseudo instructions (OP_SPLIT defines several values); a deleted instruction unlinks each definition from its
own value's list only, so the copies in the representatives pointed at freed memory and the next round read them.
Fixed (app/thirdparty/uam/mesa-imported/codegen/nv50_ir_ra.cpp): after a failed round every value's definitions are
rebuilt from the instructions that are left (no old entry is read); a round that succeeds is unchanged. The sanitized
build then compiles the variant cleanly (a 100 KB DKSH).

Also (nv50_ir_peephole.cpp, the base's BanjoLiveness for GlobalSink and Remat, flags 65536 and 262144): its tables are
two of blocks x values bytes and every pass of its fixed point made and dropped two rows a block; now at most 16 Mi
cells a table (32 MB for the two; over that the two passes leave the function as it is: they only move or copy
instructions) and the two scratch rows made once. `UAM_LIVENESS_STATS` (the PC tool) prints each function's size.

Checked (`tools/uam_ab_compare.py`: the old and the fixed uam on every shipping shader, DKSH byte for byte): 307 of 313
the same; the crashing variant fails with the old (0xC0000005) and compiles with the new; 6 differ (ps_529F1AF6DF7EF7AE
and five vertex shaders). The old uam built with AddressSanitizer reads no freed memory on those 6, so their difference
is the stale but live entries the old cleanup left in the lists (definitions an intermediate representative kept, or
ones the spill code moved to a spill slot): the next round worked from them, and a joined value whose list still held
another value's definitions joined that value too (`coalesceValues` sets `join` for every value in the list) without
an interference check, which can put two live values in one register. The fixed compiler starts every round from the
instructions, so those 6 shaders' new code is the one to trust; the DKSH cache is rebuilt from nothing with it (no
merge: a merge would keep the old builds of those shaders). The cache's compiler tag is unchanged (every other shader
compiles as before). The PC tool's uam is the fixed build (out/deko3d_tools/uam-build/uam.exe; the old one kept in
out/deko3d_tools/uam-old); the Switch NRO compiles the same source for its run-time compiles.

Ryujinx with the fixed uam (run ryuglare6, the Tokyo race, 25 min): no crash; 109 run-time compiles, 0 failed (the
Switch build's uam is the fixed source); the glare's queries: 1,600 answers with the GPU's count, 374 of them 0
samples (the sun hidden), 395 not in yet. The DKSH cache rebuilt from nothing with the fixed uam (v5, 1,236 variants),
then the race's run-time variants added (v6: 1,713 variants, 22.6 MB, 0 failed); package
builds/2026-12-01_1638_pgr3_switch_0.2.1 (the NRO, the cache, frame_cap "Game").

## The first console run (2026-12-01, the user's; logs fetched over sys-ftpd: out/console_runs/con1)

The user ran package 0.2.1 from the SD card (copied and hash-checked at the user's word, 21:16-21:25) and reported
1 fps in the garage; the logs came over the console's FTP (`tools/switch_remote.py`, anonymous, this port's folder
only). The console ran at CPU 2397 MHz, GPU 1228.8 MHz.

- The logos, the intro and the 2D front end: 30 fps held (the game's own interval), GPU 0.8-2.2 ms a frame, the 1 %
  low 29.3 fps. Shader compiles: 4 run-time variants, all while pipelines were prebuilt (no draw waited).
- The 3D garage (from 21:59:41): **0.33-0.40 fps, the GPU 1.8-3.0 s a frame** for 400-500 draws, the render thread
  7-15 ms. `renut_gpu_profile` (10 s, by pixel shader), one 2,565 ms frame: `PS 529F1AF6DF7EF7AE` 1,435.5 ms
  (88 draws, 16 ms each), `PS 484F06FA13023A8A` 794.1 ms blended (52 draws) + 269.2 ms (65), everything else 66 ms.
- Both are XenosRecomp state machines (`while (true) switch (pc)`), which keeps every Xenos register live through the
  loop. Their DKSH (the PC tool's build): `529F1AF6` 145 KB of code, **255 registers and 25,088 bytes of spill
  (scratch) a warp**; `484F06FA` (one of the 34 rewritten without fall-through) 63 registers and 8,192 bytes of spill.
  Of the 313 shaders 62 spill and 29 sit at 255 registers (a vertex shader 119 KB a warp). No indexed register array
  in either: the scratch is spilling. On the PC and in Ryujinx the host GPU absorbed it.
- `529F1AF6` has no jumps back (acyclic): the base's port 475 (e471b444, XenosRecomp: acyclic shaders as straight-line
  code instead of the state machine; its note counts 83 such PGR3 shaders, code 0.13x) is the fix for it and its kind,
  and its XenosRecomp hunk applies to this port as it is. `484F06FA` has real loops (jumps back 30->17, 32->17, 34->13,
  38->8, 40->4), which port 475 leaves as a state machine: those need structured loops or less pressure (to look at).

## The garage fixed, the race measured (2026-12-01/02, the user: 14 hours on the console, CPU 1020 / GPU 460 / memory 1600)

**The garage's 0.4 fps: fixed.** The base's port 475 (e471b444's XenosRecomp change: an acyclic shader as straight-line
code under `if (skipTo <= position)` instead of the `while (true) switch (pc)` state machine) applies to this port's
translator as it is; all 83 of PGR3's state-machine shaders are acyclic (166 census lines, two passes). Then the 31
pixel shaders that still spilled exactly 8,192 bytes a warp: XenosRecomp's `cubeMapDirections[16]` (the cube op's
direction, read back by the cube fetch at an index in texCoord.z) was a local array read at a computed index, so all of
it sat in local memory. New: `RENUT_CUBE_SLOTS` (the translator defines it for a shader with a cube fetch whose CF
instructions each run at most once, the number of cube ops in its text, 1-16; `RENUT_CUBE_REGISTERS=0` turns it off):
the directions in registers, written and read by selects, the same values for every index the array defines (an index
no op wrote reads the struct's zero). The DKSH (tools/dksh_compare.py, the PC tool's uam):

| | before | port 475 | + cube registers |
|---|---|---|---|
| shaders spilling | 62 | 31 | 0 |
| at 255 registers | 29 | 0 | 0 |
| spill a warp, all shaders | 1,014,784 B | 253,952 B | 0 |
| code, all shaders | 6.28 MB | 3.70 MB | 3.66 MB |
| registers on average | 57.2 | 31.0 | 31.0 |

`ps_529F1AF6DF7EF7AE` 255 -> 47 registers, 25 KB -> 0; `ps_484F06FA13023A8A` 63 -> 46, 8 KB -> 0. On the console the
garage and the car select hold 29-30 fps (GPU 4-16 ms a frame). The old shaders also faulted the GPU at a race's load
(deko3d's queue flush raised an error: con3_v0old), the watchdog port 475's note describes. Cache v7/v8: 1,822 / 2,185
variants (12.8 / 14.2 MB, against v6's 22.6 MB).

**The race (Playtime, Tokyo, the accelerator held; console runs con4-con6).** 15-20 fps. The render thread 37-49 ms a
frame (diagnostics on or off alike), the GPU 25-30 ms, 2,500-3,400 draws a frame. The render thread waits 5-6 ms a
frame for the deko3d command stage on core 3 (23 ms in the London race), where the game's Audio Worker (XAudio's render
callback, 39-62 % of a core, priority 0x2B) outranks the stage (0x2E). The render thread's own cost is flat:
FastDrawLocked 10.5 %, memmove 6.3 %, WholeGeometryTry 5.9 %, PmullHash 5.0 % (about 85 cached streams a frame hashed
whole, ~214 KB each, for a page their cards say was written), FillTextures 5.0 %, PushFloatConstants 5.0 %.
`tools/pgr3_profile_functions.py` (per thread and function, and the CPU by kind) and `tools/pgr3_gpu_profile_sum.py`
(the GPU profile over a time range) read the logs; `tools/pgr3_console_run.py` runs the console unattended (the race
route in the toml's input_script: out/con_race*.toml).

- `audio_speaker_config = 1` (analog stereo): PGR3 still fills all six channels (`[audio] channels` 1876 of 1876 frames
  each): it mixes 5.1 whatever XAudioGetSpeakerConfig says.
- The London race (the user's, con2): the stream cache full (115 of 128 MB, 212 copies refused in a 10 s window, each
  converted and uploaded again every frame): `banjo_renut_stream_cache_mb = 384` (the heap had 1.4 GB unused).
- The user's London race also showed vertex explosions; it ran 70 run-time uam compiles (the generic variants drawn
  meanwhile) and its GPU region was at 800 MB. The Tokyo runs with cache v8 (no compiles in the race) showed none in
  their screenshots: not yet explained.

### The start grid, the page hashes and the hand-written natives (2026-12-02)

**A repeatable measurement: the race's start grid.** The Playtime route without the accelerator (out/con_start_*.toml)
leaves the car on the grid with the same view in every run: 20.5 fps, the render thread 48.2 ms a frame, the GPU 29.1 ms,
about 3,400 draws a frame, the same to a tenth in every 10 s window (con7). The render thread is the frame's limit there.
Its profile (2,861 samples, `tools/pgr3_profile_functions.py --below-fps 25`): FastDrawLocked 19.7 % of a core,
PmullHash 9.0, WholeGeometryTry 7.3, PushFloatConstants 7.1, FillTextures 6.1, memmove 3.6, ConvertVertices 3.2,
PagesClean 3.2, CapturePool::Give 3.2.

**`pgr3_renut_page_hashes` (render/draw.cpp, on; exact).** On the grid about 66 cached vertex copies a frame (~213 KB
each) were hashed whole because their store cards showed a written page, and none had changed (0 stale caught). A
copy's range now also keeps a hash per 4 KB page (taken the first time a whole hash finds it unchanged); a later check
rehashes only the pages written since the copy was last proven (`g_page_serial`, which PagesClean updates; the page
before the range counts as its first, PagesClean's own rule), each compared with its kept hash. All six places that
hashed a copy whole (vertex ranges, whole buffers, index ranges, fetch copies) go through `SameAsProven`. The grid (con9b
against con7, the same settings): 10,100 MB of rehashing every 600 frames became 47 MB; the render thread 48.2 -> 46.5 ms,
20.5 -> 21.3 fps. (con9, the first try, stopped at start: banjo_hot_guest.cpp's enhancement rows read a null name for
the new native ids; fixed.)

**`banjo_deko3d_command_stage_float`** (the deko3d command stage may run on cores 1-2 while core 3 is busy): on the grid
the stage's play time 2.1-2.7 s every 10 s became 0.6-0.7 s and the render thread's waits for it 0.4-1.0 s became 0.1 s,
with the frame rate within the driving runs' noise: kept on in the test tomls, not yet in the defaults.

**The hand-written natives (the user: "10 hand written native audio functions ... some on the main xthread as well and
the game worker", "doing non-exact audio changes is permitted").** Written by three helpers from the console's race
profiles, each from the function's machine copy: docs/pgr3-natives-audio-mix.md, docs/pgr3-natives-audio-fx.md,
docs/pgr3-natives-worker-main.md (what each function is, its hot instructions, the native, its declines). Ten audio
(inexact: they decline while the guard runs), three exact (the guard compares them):

| Function | Thread | What it is | Hot share (race) |
|---|---|---|---|
| 82410420 | Audio Worker | XAudio's stereo-to-5.0 reverb | 10.9 % of a core |
| 82412BF8 | Audio Worker | XAudio's router (the ramped channel mixes) | 9.3-14.5 % |
| 82414798 | Audio Worker | a frame buffer's format change (a memset) | 1.0 % |
| 8239D0E0 | Audio Worker | a biquad low-pass | 7.6 % |
| 823974B0 | Audio Worker | a four-band crossover compressor | 4.0 % |
| 8242A3A8 / 8242A488 | Audio Worker | mono / stereo 16-bit PCM sources | 4.3 / 2.2 % |
| 8239A5D0 | Audio Worker | a first-order filter | 3.6 % |
| 8239AA98 | Audio Worker | a level meter (bit-exact) | 1.4 % |
| 8239BCF8 | Audio Worker | the rear-channel matrix and level follower (bit-exact) | 1.1 % |
| 82233B40 | Main XThread | the frustum cull | 1.7 % |
| 8227BE80 | XT@822819E8 | a skeleton's hierarchy pass | 1.7 % |
| 8227D688 | XT@822819E8 | a pose set's per-record copy | 1.3 % |

Infrastructure: app/src/cpu/hot/pgr3_hand_ids.h (ids after the base's 24), pgr3_hand_common.h (blur-nx's helpers:
big-endian loads and carded stores, `pgr3::Runs<S>()`, PGR3_CALL_VIRTUAL), `banjo::hot::GuardBusy` (banjo_hot_guest),
the keys `pgr3_hand_natives` (all) and `pgr3_hand_off` (addresses turned off one by one). Each function has a
localized.txt line (its own copy: reached through virtual calls, the bulk list gives a hand.txt function none).
Declined by the helpers, with reasons in their notes: 82412378, 82414610, 8242DF98, 82419730, 821B12D0 (the LZX
decoder, not a wait loop), 8226E568, 8227D090 (the next candidate), 82282810, 823BBE18, 823BB6E0, 82246730, 82248128,
82349870, 821CD0B0.

### PGO + LTO: the start grid at 30 (2026-12-02)

The released form (docs/building.md, "The released NRO"): an instrumented NRO (`-DBANJO_PGO=generate
-DBANJO_SWITCH_LTO=ON`, in place, app/out/switch-pgo-gen) trained on the console (con10_pgotrain: the menus, the
Playtime route to Tokyo, the start and the car against the first wall), `tools/pgo_merge.py` into `pgo-inplace/`, then
`tools/build_switch_release.bat` (app/out/switch-pgo-use; no game shader inside, it reads deko3d_glsl.bin beside it).
The ELFs of the measured builds are kept in out/elf/ (a profile symbolised with another build's ELF names the wrong
functions). The start grid, every 10 s window of a run alike (CPU 1020, GPU 460, memory 1600):

| Run | Build | Track, picture | fps | render thread | GPU |
|---|---|---|---|---|---|
| con11 | natives, no PGO | Tokyo, 720 + SMAA | 21.4 | 46.3 ms | 29.2 ms |
| con14 | PGO + LTO | Tokyo, 720 + SMAA | **30.00** | 28.0 ms | 29.2 ms |
| con15b | PGO + LTO | Tokyo, native 600, no SMAA | 30.00 | 27.7 ms | 23.9 ms |
| con16b | PGO + LTO | London, 720 + SMAA | **30.00** | 20.8 ms | 28.9 ms |
| con17 | PGO + LTO | London, native 600, no SMAA | 30.00 | 21.1 ms | 24.5 ms |

The render thread's time fell by 40 % (46.3 -> 28.0 ms at the same view): the renderer's paths and the machine copies
are the profile's biggest winners. Native 600 without SMAA is a picture change (the user's decision); 720 + SMAA holds 30
on both grids, with 4.2 (Tokyo) and 4.4 ms (London) of GPU room.

**Driving (con18 Tokyo, con19 London; the accelerator held, no steering: the car meets the first wall).** Tokyo's
first 20 s of driving: 20.9 and 22.4 fps with the render thread at 24-28 ms and the GPU at 25-26 ms, the frames' median
33-36 ms but their 90th percentile 78-84 ms and the longest 176-183 ms. Those long frames are the game thread's own (its
waits for the renderer 0 in them, the render thread and GPU normal). Then 29.4-30.0. London: 30.00 from the start, the
GPU at 30.3 ms a frame (SMAA 2.4 ms of it; the biggest pass, PS 484F06FA13023A8A, the world's shader, 7.7 ms for 943
draws).

**The race's file reads.** In the windows of the long frames the game read 235 MB in 15 s, 79 % of it ranges it had
read before (`[io] ranges`), and the I/O range cache (`masseffect_io_ranges_mb`, 64 MB) thrashed: 26 hits / 289 misses,
252 evictions. The slowest read (144 ms) is the longest frames' size. Over a longer Tokyo race (con5) the game rereads
170-226 MB every 15 s (85-99 % rereads) of a working set of about 160 MB beyond the race's load. The cache keeps the
bytes the game asked for, so its answers are the file's own (exact); the memory governor drops it at the low mark
(app/src/renut_engine/gpu/render/surfaces.cpp), and the heap had 843 MB never handed out in the race. At 512 MB with a
128 KB floor (con20, the same straight drive): 50-55 % of the reads and ~80 % of the bytes from RAM, 0 evictions in the
first lap; the first 30 s of driving 26.4-28.1 fps (con18: 20.9-22.4), the longest frames 85-117 ms (176-183).

**Who waits for the reads (con23, `masseffect_io_warning_ms = 30`, `pgr3_io_async_trace`).** Every slow read of the
race is `Game\Areas\Tokyo_sunny.stream2` (0.5-5 MB, 30-90 ms) on the **Main XThread**, issued as an overlapped
NtReadFile with an APC routine (context 821A0F50, one status block at 8259681C, no event). The kernel completed every read
before returning (the `true ||` kept from Xenia), so the game's logic thread stood still for each one. New,
`pgr3_io_async_min_kb` (sdk/src/kernel/xboxkrnl/xboxkrnl_io.cpp, AsyncReadMain): an overlapped read (a file opened
without FILE_SYNCHRONOUS_IO_*, an explicit offset) of at least that many KB returns STATUS_PENDING and a background
thread reads it (XFile::Read, the same call), then writes the status block, sets the event (cleared at the issue, NT's
rule) and queues the APC to the issuing thread. The reader is an XHostThread: a guest context of its own, so
XThread::EnqueueApc takes the target's APC lock with it (NtQueueApcThread's path) and wakes the target's alertable
wait. The bytes are the file's; what changes is when the game sees them, as on the Xbox 360. con26 (Tokyo, the sticks
wandering): 1,634 reads in the background, every APC delivered, no fault; the first 30 s of driving 28.7-30.0 fps (con22
and con23 without it: 26.5-29.5). The defaults now: `masseffect_io_ranges_mb = 512`, `masseffect_io_ranges_min_kb = 128`,
`pgr3_io_async_min_kb = 64`.

Still left in the driving windows (29.5-30.0 fps on average): frames of 45-80 ms, about half of them the render thread's
(41-68 ms, the game then waiting at Swap's frames-ahead limit) and half the game thread's own. The first PGO profile was
trained on a car standing against a wall (con10), so the renderer's driving paths are cold in it: trained again on the
garage and on Tokyo and London with the car moving (below).

**The garage (con24, the PGO build; Gotham Career, View your cars, the sticks wandering): 30.00 fps in every window,
the 1 % low 29.4-29.7, the GPU 23 ms, the render thread 3.2 ms.**

**An audio decoder fault, once (con15).** A memory access fault in FFmpeg's `av_frame_unref`, from
`avcodec_receive_frame` in `XmaContext::DecodeFrame` (the XMA decoder thread): the frame's side-data array held a
misaligned pointer (0x280bbd9c2f) and the buffer reference read through it looked like sample data: heap corruption.
Once in about ten runs of the PGO build, not in its repeat (con15b) or since; the build compiles FFmpeg with LTO and
PGO (`BANJO_SWITCH_SDK_OPT`). Watched, not explained.

### PGO + LTO trained again on a driven race (2026-12-03)

After the per-draw batches 1-28 (docs/pgr3-draw-batch.md: the draw path's functions all changed, so the old profile
no longer matched them), the user: "do PGO+LTO make sure you train on an actual race by driving". The instrumented NRO
(app/out/switch-pgo-gen, commit c2d14c2f's tree, LTO, in place; out/elf/renut_pgo2_gen.*) played the Playtime route
into Tokyo's race and then drove it by script (tools/make_pgo_train_toml.py, out/pgo_train_tokyo.toml): from 230 s
the accelerator in 10 s bursts with a 3 s reverse after each, the steering (the left stick's x only:
`input_script_sticks_axes = 1`, `input_script_sticks_amp = 20000`, two SDK keys added for it) wandering. No autopilot:
the car drives through the race and the city streams in, scraping and backing off barriers (con80's shots: the
straight, the Bridgestone bridge, the start line, the au shop street at 800 s). The first try (con79: the accelerator
held throughout) pinned the car against the first turn's barrier at 0 mph from ~300 s and was stopped; its stream (5)
was not used. con80's stream (`banjo_pgo_6.stream`, 1,140 s: the menus, the grid, ~15 min of driving) alone was
merged into `pgo-inplace/` (495 files; the profile before it is in git's
history), and `tools/build_switch_release.bat` built the released form from it (app/out/switch-pgo-use; no profile
mismatch in its log; out/elf/renut_pgo2_use.*).

**con81 (Tokyo's start grid, 600 s, A/B 438, 443, 1; 17 windows each): 19.05 ms render thread a frame, 5.62 us a
draw, 30.00 fps, GPU 25.4 ms** — against 31.6 ms for the same grid without PGO and LTO (con77, batch 25: -40 %) and
28.0 ms for the PGO build of 2026-12-02 (con14, before the per-draw batches). The batch's items still count inside it:
438 -1.30 % (17/17), 443 -0.71 % (16/17), the control -0.03 %. The picture at 200 s is con73's and con77's. The game
is at its 30 fps cap with the GPU (25.4 ms) the longer of the two.

**con82 (the same release driving: out/con_release_drive.toml, the training route and driving with A/B target 1
for the 4 s lines): in the 82 driving halves the render thread 17.3 ms a frame on average and 21.9 ms in the worst,
29.64 fps on average and 28.6 in the worst, ~2,580 draws a frame (3,323 at most), the GPU 23.4 ms.**

**Trained on all five cities (the user: "Make sure you train on multiple tracks").** The same instrumented NRO drove
one Playtime street race in each of the other four cities (`tools/make_pgo_train_toml.py --city`, 600 s of driving
each; con83 Las Vegas, con84 New York, con85 London, con86 the Nurburgring, its 3D at 720 lines, below): in Las Vegas
and New York the scripted car finished its lap (the race results by 800 s). Their streams 7-10 and Tokyo's 6 merged
together (`pgo_merge.py --all`: summary runs = 5) into `pgo-inplace/` (the Tokyo-only profile is in
commit 9fbad5d4), and the release built clean from it (ninja does not
track the .gcda files).

### The 3D at 720 lines (2026-12-03)

The user: "could you try and increase the games internal 3d res to 720 so it matches the 720p res handheld option".
PGR3 draws its 3D at 1024x600 (the race's targets, every run's log: "depth target ... 1024x600", D3DDevice_Reset's
back buffer 1024x600) and the internal resolution's heights were for a game drawing its 3D at 720: the menu's handheld
1280x720 (`banjo_renut_render_height_handheld = 720`) was 1x, PGR3's 3D at its own 600 lines, upscaled. The new key
`banjo_renut_game_3d_height` (render/surfaces.cpp, 720 by default: other games as before) is the game's 3D height,
600 in app/pgr3_switch_defaults.toml: a chosen height h now scales the targets by h / 600, so the menu's 1280x720
gives PGR3's 3D 720 lines (its 1024x600 targets at 1228x720, x1.2) and the other rows their own heights (540: 0.9 x,
...); each mode's most stayed 1080 lines of scale (docked 1080: PGR3's 3D at 900 lines; fixed below). The HUD stays at
the display's resolution (the composite split after `banjo_renut_smaa_after_ps`). The width is not whole at x1.2
(1024 -> 1228.8: the targets 1228 wide). Not exact: a picture change, the user's request.

The five-city PGO + LTO release with it (out/elf/renut_pgo3_use.*; the log: "Internal heights: handheld 1536x864"),
the shipped settings (SMAA on):

| Run | Scene | Render thread | GPU | fps |
|---|---|---|---|---|
| con81 (Tokyo-only profile, 3D at 600) | Tokyo grid | 19.05 ms | 25.4 ms | 30.00 |
| **con87 (five cities, 3D at 720)** | Tokyo grid | **19.12 ms** | **32.0 ms** | **29.98** |
| con82 (Tokyo-only, 3D at 600) | Tokyo driving | 17.3 ms (21.9 worst) | 23.4 ms | 29.64 (28.6 worst) |
| **con88 (five cities, 3D at 720)** | Tokyo driving | **16.4 ms (21.0 worst)** | **29.0 ms (32.3 worst)** | **29.89 (29.1 worst)** |

The grid's GPU at 32.0 ms leaves 1.3 ms to the 30 fps frame; in the driving 5 of 82 4 s windows fell under 29.5 fps.
The pictures at 200 and 500 s: the grid, the HUD and the band where they were, the 3D sharper. The player's
pgr3.toml (out/console_runs/play_20261202/pgr3_after_play.toml, SMAA off) is back on the card with this NRO.

**Every menu row its own lines (2026-12-03; the user: "fix all the menu options for resolution to match for PGR3 like
making docked 1080 actually docked 1080").** The 360-1080 limit and the multiple-of-9 rounding were on the scale's
height (h x 720 / 600), so the docked rows 936 to 1080 all gave PGR3's 3D 900 lines (x1.5) and the rows between were
a few lines off. Now (render/surfaces.cpp `ScaleHeightForLines`) the limit is on the 3D frame's lines, and a game whose
3D is not 720 lines gets h x 720 / its height to the nearest (within half a unit, so its frame is exactly h lines);
720-line games are as before (a multiple of 9). The rows' 3D frame (PGR3's 1024x600), new against old:

| Row | Handheld | Before | Row | Docked | Before |
|---|---|---|---|---|---|
| 960x540 | 922x540 | 922x540 | 1280x720 | 1229x720 | 1229x720 |
| 1024x576 | 983x576 | 986x578 | 1408x792 | 1351x792 | 1357x795 |
| 1088x612 | 1044x612 | 1050x615 | 1536x864 | 1475x864 | 1472x863 |
| 1152x648 | 1106x648 | 1101x645 | 1600x900 | 1536x900 | 1536x900 |
| 1216x684 | 1168x684 | 1165x683 | 1664x936 | 1597x936 | 1536x900 |
| 1280x720 | 1229x720 | 1229x720 | 1728x972 | 1658x972 | 1536x900 |
| | | | 1792x1008 | 1721x1008 | 1536x900 |
| | | | 1920x1080 | 1843x1080 | 1536x900 |

The width is PGR3's own aspect (1024x600 is stretched to 16:9 at the end, as the 360's scaler did): the rows' lines
match, their widths are 4 % narrower before that stretch. The dynamic resolution's ends follow (docked 720-1080: "3D
at 720 780 870 930 1020 1080 lines"). The logs now give the game's lines ("Render resolution 2304x1296 (1.8x); the
game's 600-line 3D frame at 1080 lines").

con89 (out/elf/renut_pgo4_use.nro: the five-city profile, surfaces.cpp built again against it; the docked 1080 x1.8
tried in handheld, `banjo_renut_render_height_handheld = 1080`, the console not docked), the Tokyo grid with the
shipped settings (SMAA on): the 3D at 1843x1080, the pictures at 200 and 500 s as con87's (the idle car faded by the
game at 500 s in both). Render thread 18.2 ms, GPU 55.8 ms, 17.9 fps at the handheld GPU clock (460.8 MHz on the
overlay in con87). Docked the GPU runs at 768 MHz (x1.67): about 33.5 ms expected, at the edge of 30 fps (not measured:
the console was not docked). The card has this NRO and the player's pgr3.toml.

### The car preview's squashed car: BeginTiling's full viewport (2026-12-02)

The lobby's car preview and the colour select (the user's "obviously this isn't rendering right") showed the car
squashed to about half its height (its wheels 2:1 ellipses) above a full-size upside-down reflection, at 720 and at
native 600 alike (con28), so not the internal resolution. Those screens draw with predicated tiling (`[pgr3]
BeginTiling ... count 4 rects (0,0)-(1280,192) ... (0,576)-(1280,720)`). XDK 2.0.2099's BeginTiling sub_823D85A8 sets
the viewport from its static D3DVIEWPORT9 `{0, 0, 0x7FFFFFFF, 0x7FFFFFFF, 0.0, 1.0}` at 0x820E8114 (r30) around its
clear and again at its end (SetViewport sub_823CDBA0, clamped to the tiling extent); EndTiling sub_823D88D0 the same.
The hook's `kFullViewport` was RR6's 0 (no tiling in that XDK), so `native::SetViewport(d, 0)` read nothing and the
tiled scene kept the viewport the previous pass had left. Now 0x820E8114 (app/src/renut_engine/gpu/d3d/hooks/draw.cpp).
Confirmed on the console (con30, the same route): the Esprit whole in the preview, on its reflection.

### Vertex explosions: what the other ports found (2026-12-02)

The user: "look how sonic and sega all stars racing fixed its vertex explosions". Two findings are in the tree:

- **ssasr-nx (Sonic & SEGA All-Stars Racing), port 394, `ssasr_oob_triangles` (on):** its big flat triangles were a
  particle batch whose 41,040 indices ran past the vertex buffer's fetch range; the 360 fetches zeros there (the quads
  collapse), Renut let the GPU read whatever followed in the upload ring. The list is now drawn up to its first
  triangle past the range. PGR3's races never cut a draw (no `ssasr_oob_triangles:` line in any run): not PGR3's case.
- **sasrt-nx (Sonic & All-Stars Racing Transformed) and ilomilo-nx, `rr6_frames_ahead` (docs/off-by-default.md):**
  with one frame ahead the game rewrites a dynamic buffer for frame N+1 while Renut's render thread still reads it for
  frame N (Renut reads a draw's vertices when the render thread reaches it): sasrt's skinned models exploded, ilomilo's
  animated backdrop too; both fixed with `rr6_frames_ahead = 0` ("Frames ahead 0 fixes it performance is still good").
  PGR3 runs with 1, and its animation worker writes every frame's skin palettes to memory the GPU fetches (sub_8227D090,
  24 bytes a bone): the same shape. To be measured: the cost of 0 on the start grid and while driving.

### Pixel-identical shader work: the reordered blocks (2026-12-02; the user: "pixel identical gpu and shader optimisations")

**Measuring the console's own variants.** tools/deko3d_shader_stats.py builds its variants from pipeline lists, whose
keys lack what the renderer adds at run time (the bools, the alpha function, the fetch conversions): its world shader
compiled to 1,455 instructions where the console runs ~375. `banjo_deko3d_variant_log` writes every pipeline's real
constants (deko3d_variants.txt; keep the lines with ` 903=`: the others are the generic prebuild variants, drawn only
while the specialised one compiles), and tools/pgr3_variant_stats.py compiles exactly those with the PC build of uam,
per shader weighted by the console's GPU profile (`--stage vs` for the vertex shaders, `--base-glsl` for a before /
after).

**Where it went.** The world shader ps_484F06FA13023A8A (London grid: 7.7 ms of the GPU's 28.9 at 720 + SMAA) and the
reflection-map shader ps_D61DCF2AB92BF2EA are port 475's reordered state machines: each Xenos CF block runs under
`if (skipTo <= position)`. After a jump on a per-pixel predicate (`if (!p0) skipTo = 27`) skipTo is no longer a
constant the compiler folds, so every later block kept a select, a compare and a branch to the shader's end: 32 selects,
18 compares and 15 branches in the world shader's console variants (375 instructions, 42.5 GPRs).

**The change (XenosRecomp shader_recompiler.cpp, exact: the same statements in the same order).** (1) A block that no
edge of the reordered graph jumps over, with no block before it able to end the shader, is reached by every run with
skipTo equal to its position: its guard is always true and is dropped (2,658 of 3,856 blocks over 166 shaders). After it
skipTo is a constant again and the compiler folds the chain that follows. (2) A guarded block whose only predecessor is
the block before it, which goes nowhere else, runs exactly when that one runs: it is nested inside it without a test of
its own (424 blocks). `RENUT_REORDER_UNGUARD=0` / `RENUT_REORDER_CHAINS=0` in the shader build's environment turn
them off.

| | before | after |
|---|---|---|
| ps_484F06FA13023A8A (77 console variants) | 375 instructions, 42.5 GPRs, 32 flow | 279, 31, 2 |
| ps_D61DCF2AB92BF2EA | 168 | 124 |
| the top 16 pixel shaders, by GPU time | | -17 % |
| the top vertex shaders, by GPU time | | -17.5 % |
| **London start grid, 720 + SMAA (con32 / con33)** | **GPU 30.37 ms a frame** | **26.03 ms** |
| **Tokyo start grid (con31 / con34)** | **GPU 29.18 ms** | **26.15 ms** |

No run-time compile in either run (the DKSH cache rebuilt for the new text from the card's own pipeline list and the
variant log). The SD card's previous cache and package are kept in out/sd_pull/.

**Tried and not kept:** uam's dmc flags (shared scoreboard barrier 1048576, uniform phi 4194304; cache
deko3d_shaders_f5244351.bin): the London grid's GPU 27.03 ms against 26.03 with the default flags 1471.

**The bound fetches' byte order and index (commit 27fd1f28, exact).** The bound-fetch vertex shaders
(vs_CAFD4C8595F5CD6B, vs_D0E0CD0495F77299 under ps_385C40D2E7A78580, vs_4100C208869D1B3D) computed all four byte swaps
and a pick for every word they loaded, because the order lived only in the fetch slot. DescribeBoundFetches now also
puts the order (bits 22-23, bit 24 set) and the fetch index (bits 25-29, bit 30 set) in the type word, which the
pipelines already get as constants (920-923, 980-984); shader_common.h's vfetchBound takes them from there when the bits
are set. CheckBoundFetchEndians clears the order bits where the slot the copy wrote says otherwise. Tokyo start grid:
GPU 26.15 -> 25.77 ms (ps_385C40's pass 3.73 -> 3.33 ms). `pgr3_bound_fetch_endian = false`: as before.

**The reflection cube's faces drawn, not copied (commit ef809a81, exact).** A one-frame capture of the London grid
(`deadpool_frame_diag_at_s`, logs/frame_diag_*.log; con40) showed 20 full GPU waits a frame, 18 of them around the
reflection cube: the game draws six 256x256 RGBA16F faces into one target, each resolved into its face of the cube and
cleared (resolve flags 0x300), and the resolve into a face other than a 2D texture's went to the copy engine (a full
wait before, one after for its texture cache, one before the clear). `pgr3_resolve_layer_draw` draws it with the 2D
resolves' exact copy shader through a framebuffer over the one layer. Full waits 20 -> 2, copy-engine copies 6 -> 0;
in-run A/B 401 on the London grid (con42): GPU **25.44 against 25.84 ms a frame**, every pair; the render thread and fps
unchanged (the render thread is the limit there: 34 ms a frame); the garage's reflections as before (con43).

**What is left on the GPU (London grid capture, 25.8 ms).** The world shader 5.3 ms (943 draws; its vertex shader
vs_7BDFF0AF34C9EEA3 is two uniform branches on game constants, real work), the reflection faces 3.6 ms (about 400,000
indices for six 256x256 faces: bound by triangles, not pixels), SMAA 2.5 ms (the user's choice; already masked to its
edge pixels), resolves 2.2 ms (the 1024x600 colour ones are mostly handed over; the scene depth's resolve is drawn with
its words because a shader reads them), the 1/3-size blur ps_5896106FC05BD4FA 0.85 ms (13 taps of the 1024x600 RGBA16F
scene a pixel: texture-bound), the post shader ps_8E42C2E76F489581 1.8-2.0 ms (ten predicated taps, 50 registers; uam's
only cap is 32, which would spill heavily). No run-time shader compile in these runs. Tokyo, driving with all of the
above (con44, 2.5 minutes of wander): 27-30 fps (mostly 29), the GPU 19-20 ms a frame on the 10 s line (12.7 ms of work
in its profile), the render thread 21-31 ms: the render thread decides the frame rate, not the GPU.

### The data archives and LZ4 / ZXC (2026-12-02, the user: "decompress them and recompress them with L4Z or ZXC")

What the files are (6.0 GB): `.stream2` 3.74 GB (the cities' streaming data, an index then data), `.pak` 300 MB
(`ENSW`...`RT00`), `.pak_hrd` 135 MB, `.gm3`, `.pk2`: **zlib** inside, level 9 (`78 DA` streams; in Tokyo_sunny.stream2's
first 64 MB 3,110 of them, 8-160 KB each inflated; the bytes' entropy 7.94-7.99 bits). Already-compressed media besides:
`.wma` 1.0 GB, `.bik` 609 MB, `.xwb` 133 MB. Nothing is LZX: the image has zlib (its strings at 0x82008ab8..0x82009478)
and no XMemDecompress. **`sub_821B12D0` is zlib's `inflate()`** (it uses all six of inflate's error strings) and
`sub_821B0AA8` its `inflate_fast`; docs/pgr3-natives-worker-main.md and pgr3_hand_lzx.h call it "the LZX decoder": that
was wrong. A second zlib copy is at 0x8240xxxx (sub_8240D618 / 8240EBC0 / 8240FAC8 / 82404908).
What it costs (con61_play): racing, the two loader threads XT@82252AB0 (the streaming inflate) 0.36 % of a core on
average (7.2 % at most); the race's load, inflate about 4 % of a core on the Main XThread while the 15 s around it read
293.5 MB in 6.0 s (about 49 MB/s, the card's speed). RR6 measured the same on this console (rr6-nx docs/progress-log.md,
2026-11-10/11): ZXC 7 and LZ4 decoders at 200-590 MB/s against the card's 45-55 MB/s, the boot load 4.13-4.30 s whichever
it was; RR6's data went into .lz4b (sdk/src/filesystem/lz4_blocks.cpp, sdk/thirdparty/zxc: both in this SDK too).
So not for PGR3: its archives cannot get smaller as files (zlib-9 inside: LZ4 or ZXC over them gains nothing), and
inflating the zlib blocks to repack them would make them bigger (LZ4's and ZXC's ratios are below zlib 9's) and the
loads, which wait on the card, slower; what they would save is the inflate's few % of a core. The cheaper way to that
saving, if wanted, is a native of the game's inflate (the host's zlib on the guest z_stream: the same bytes out), with
no file changed.
Measured (the user: "Anything that compresses better than zlib ... but same speed", then "Measure it on a slice"; two 64
MB slices of Tokyo_sunny.stream2 at 0 and 300 MB, 3,690 and 9,929 zlib blocks, each recompressed on its own as the game
decodes them; Python 3.14's zstd 1.5.7, zlib, lzma; the PC, one thread): zlib 9 99.9 % of the game's bytes (the same
codec), decode 470-520 MB/s; zstd 9 99 %; **zstd 19 95 %**, decode 680-700 MB/s; zstd 22 the same 95 %; LZMA 9 88 %,
decode 47-53 MB/s (ten times slower than zlib). A zstd dictionary trained on slice A's blocks (64, 112, 256 KB) changed
nothing: 95.0-95.7 % with its size counted, on A and on B, which it never saw. The blocks are small (median 8-16 KB
inflated) and zlib 9 is near what they allow: about 5 % (~200 MB over the zlib archives, ~0.3 s of a race load's 6 s
of reading) is not worth repacking them. In the London race (play_20261202b) the two loader threads spent about 20 % of
a core in the inflate (Tokyo's route: 0.4 %), on the cores the game thread uses: the native inflate is the useful part.

**The native inflate** (2026-12-02, the user: "let's do this A native inflate using the system's zlib"):
`app/src/cpu/hot/pgr3_hand_inflate.h` (was pgr3_hand_lzx.h) in front of sub_821B12D0's copy, `app/src/pgr3_inflate.cpp`
on devkitPro's portlibs zlib 1.3.1 (`libz.a`, linked on the Switch only). A call on a fresh stream (mode HEAD, a zlib
header, no window yet, windowBits 8-15) holding the whole stream and room for all of its output is decoded by the host's
zlib straight into the guest's buffer, and the z_stream and inflate_state fields are set as zlib 1.2.1 leaves them at
DONE; Z_STREAM_END. Anything else declines and the copy runs (the streaming caller's later calls, raw or gzip wrapping,
a stream that does not end in the call, overlapping buffers). Inexact (hand.txt): zlib's own scratch (the last block's
Huffman tables) is not rebuilt; only zlib reads it, only before DONE. Verified on the console (con62_inflate, Tokyo's
route to the in-car view, `pgr3_inflate_verify = 3000`: the original runs and the host's decode of the same input is
compared with what it left): **3,000 calls compared, 0 differ** (output bytes, the return value, every z_stream and
state field listed above), 56 that the native would have declined (the copy decodes those as before). Its speed is
measured with the next race run (the verify run ran the original for its 3,000 calls).

### Fading models: alpha to coverage at MSAA 1x (2026-12-02, the user: "some lods are flashing ... get the lod tree flash fix from blur")

Blur's trees (blur-nx 9ef78183, 2026-11-17): Bizarre Creations fades models in and out through alpha to coverage, and
Renut at MSAA 1x made that an alpha test at 0.5 (`banjo_renut_alpha_to_mask_test`, package 31): a fading model vanished
at half its fade and came back. PGR3 draws with alpha to coverage too (116 such pipelines in the London race,
play_20261202b). Now as Blur ships: `banjo_renut_alpha_to_mask_test = false`, `banjo_deko3d_a2c_dither = true` (the
GPU's coverage dither: a fading model is a fine dot pattern, leaf edges too), in app/pgr3_switch_defaults.toml and the
generated tomls (tools/make_pgr3_tomls.py, which now also makes the keys that had been set in dist/ by hand). A picture
change the user asked for; not yet seen on the console by me. For the base: handoff 22 (out/handoffs/for_base_23eb87a4).

### The in-car camera (fixed) and the XMA decoder's rare crash (open) (2026-12-02)

**Fixed: the cockpit view and the drivers' vertex explosions were one fault, the code generator's vupkd3d128 type 6.**
PGR3's animation keys are NORMPACKED64 (4:20:20:20 in 64 bits): sub_8225F8A8, the key interpolator, loads two keys
into the vectors' low doubleword (`lvlx` + `vsldoi ...,8`), unpacks them with `vupkd3d128 ...,24` and decodes
round((u - 3.0) * 2^22) / 2^14. The generator's default form for type 6 read the high doubleword, converted the fields
to float and dropped the 3.0 bias, so a zero field decoded as (0 - 3) * 256 = -768 and the others as garbage: every
animated translation. The drivers' skeletons (22 bones, poses 7010E1C0 / 7010E240) came out kilometres apart (the
explosions at the race's start), and the cockpit camera (camera mode 2, sub_822FB6F0 -> sub_822FB108), which sits at
the driver's head bone (the animation manager sub_82281250's virtual +120, sub_8227FDE0 -> sub_82286E40 ->
sub_8227CCF8), was put at about (-2134, -2329, -3901): 2.3 km under the road, its rotation right. The world was culled
for that camera (the sky draws take the rotation alone). The SDK already had the console's form behind `vupkd3d_exact`
(port 144, Xenia's EmitULONG_4202020: the low doubleword, the 3.0 / 1.0 biases), off by default with its NORMSHORT2 /
NORMPACKED32 NaN changes. A new codegen key `vupkd3d_packed64_exact` takes that form for type 6 alone (sdk config.h,
config.cpp, builders/vector.cpp, test_recompiler.cpp); app/renut_config.toml sets it. sub_8225F8A8 is the only type-6
user, so nothing else is generated differently.
How it was found: RenderDoc in Ryujinx (out/emu_runs/ryucam3, out/rdc/ryucam3: the broken view's main pass and mirror
draw the sky alone, its world constants stale from the reflection cube), then logging natives on the console: the
cockpit camera's state (con55: the position above), a check after the hierarchy pass sub_8227BE80 (con56: every bone's
local translation (x, -768, -768)). The bumper and roof views (modes 3 / 4, sub_822FAE08) were never broken. After the
fix (Ryujinx, out/emu_runs/ryufix1): no bone past 500 units in a whole race, the cockpit camera at the car (672, -0.8,
-452), moving about 0.4 units a frame; the car now drives the lap where the earlier runs ended in a wall. Console
(con57_fix, the shipped build without the logging natives, the card's NRO since): the cockpit view drawn whole (the
interior, the mirror, the city through the windscreen, at 80 and 75 mph), and the start grid's grandstand full of
spectators where it was empty before (con56 against con57 at the same second: the crowd is animated through the same
skeletons, so its meshes had gone too).

**The in-car view as it was** (the third camera with LB: far chase, near chase, in-car, bumper, bonnet). Only the sky and the
distant horizon backdrop are drawn, the HUD over them. A one-frame capture (con50, `deadpool_frame_diag_at_s`): the
main 1024x600 pass has 22 draws (about 1,970 in the other views), no shadow-map pass; the reflection cube's six faces
(437 draws) and the mirror (a 336x80 corner of the main target, resolved) are drawn as always. The renderer drops
nothing (its skip counters are 0): the game does not issue the world's draws for this camera. The sky and the backdrop
are the draws that take the camera's rotation alone, so the camera's position (or the cull built from it) is what is
wrong. Ruled out on the console: the frustum-cull native (con51, `pgr3_hand_off = "82233B40"`); every switchable change
of 2026-12-02 at once (con53b: async reads, all PGR3 natives, the memcpy / memset natives, the fetch byte order, the
cube-face draw, the page hashes); the flush-to-zero build mode (con54: a build with `BLUR_FPCR_ONE_MODE=OFF`,
app/out/switch-exactfp). No file fails to open at the switch. Next: the same view under the emulated GPU on the PC (a
CPU fault if it is wrong there too), then the camera's state in guest memory.

**The XMA decoder's crash** (twice in about 55 console runs: 00:49 and con52 08:18, the software closed with 2345-0102):
`av_frame_unref` inside `avcodec_receive_frame`, from `XmaContext::DecodePacket` / `DecodeFrame` on the XMA worker,
right as the race's first XMA sounds start (PGR3 decodes very few: 3 kicks in 110 s). The crash handler could not
write rex_crash.log (the heap already corrupt). Read and ruled out: the context's locking (Work, Clear, Release,
Disable all hold lock_; the split's TakePending), FFmpeg 4.4's frame pool lifetime across OpenCodec, the static VLC,
sine-window and cosine tables (all once-guarded), the frame cache (off in PGR3: `banjo_xma_frame_cache = false`), its
limiter (locked), the music player's Ogg Opus path (one thread), xma_frame_ / cache_prev_packet_ overruns (one byte at
most, into raw_frame_ or padding), the GPU region's chunk release (after the submission's fence). con52 had every
switchable change of 2026-12-02 off. The pattern is a heap corruption with the XMA frame as its victim. Next: a build
with PLUME_DEKO3D_GUARDS (guard bytes after GPU blocks, checked) and heap checks around the XMA objects, or an ASan PC
run to a race.

**The XMA crash, read again and hardened (2026-12-02 afternoon).** The con52 report symbolised with its build's ELF:
the fault is at the return of `av_buffer_unref` in av_frame_unref.part.0's side-data loop (0x207cb50), i.e. freeing
the frame's side data. That side data is FFmpeg's own: with AV_CODEC_FLAG2_SKIP_MANUAL (OpenCodec sets it) decode.c
gives every decoded audio frame a SKIP_SAMPLES side data, and our AVFrame kept it, its two buffer references and its
decode data until the context's next decode, which in PGR3 is minutes later (3 XMA kicks in the 110 s before a race).
Both crashes came at the race's first XMA sounds, the race's load (heavy streaming and allocation) in between. Read and
ruled out this time: a second decoder of one context (the worker, the kick and the lock paths all go through Work under
the context's lock), FFmpeg built without threads (the Switch config is Linux's: HAVE_PTHREADS 1), wrapped malloc
(only libnx calls are wrapped), the music player (one thread per song sequence; UnregisterClient waits for a running
callback), the contexts' storage (a fixed array of 320), FFmpeg's buffer pool lifetime, save_bits and the frame sizes
(bounded). What is left is something writing over long-lived small heap blocks, the XMA frame's being the ones found.
Changes (sdk/src/audio/xma_context.cpp, context.h; the decoded samples are the same): the frame is released
(`av_frame_unref`) right after its samples are copied, in the decode, the cache's catch-up and the chain check, so no
FFmpeg frame block outlives a decode; DecodePacket checks the frame is empty and, if not, logs its words ("its FFmpeg
frame was written by something else") and decodes into a fresh one instead of letting FFmpeg free what it found;
xma_frame_ holds the largest packet (1 + 4097 bytes: the array was one byte short) and FFmpeg's 64 bytes of padding, as
does cache_prev_packet_. If the writer exists elsewhere it may now hit something else: a crash at another site, or the
check's log line, is the next clue.
Console, the hardened build (renut_xma_harden, the card's NRO since): three race starts (con58_xma1b-3b), no crash, the
check silent; in the race the XMA worker decodes 850-1,150 contexts a second (the "3 kicks in 110 s" is the menus
only), so the risky moment is the race's first decodes after the load. Three runs cannot prove a fault seen twice in
about 55 gone: the next crash at this site, or the check's line, says more.

**The writer found: the movie decoder's nvtegra driver reference (2026-12-02 evening, the user: "Hunt please").** A heap
quarantine (app/src/diag/pgr3_heap_quarantine.cpp, linked only with -DPGR3_HEAP_QUARANTINE=ON, on with
`pgr3_heap_quarantine = true`: free()d blocks up to 4 KB held back, poisoned with 0xF5EEF5EEF5EEF5EE, checked by a
thread for writes; free()/realloc() of arena, misaligned or held blocks logged) crashed the first run during the boot
movies with the fault address 0xF5EEF5EEF5EEF5FE, the poison + 0x10, in `av_buffer_ref` under `av_nvtegra_driver_init`,
from `nxv_open` (tools/switch/nxvideo) on the H.265 movie thread (pgr3_bink_hevc.cpp's DecodeTo). The disassembly of the
prebuilt FFmpeg 7.1 (devkitPro's, averne's nvtegra): av_nvtegra_driver_init keeps the driver state in a static
AVBufferRef, returns that very reference to its first caller (av_buffer_create's result) and av_buffer_ref of it to the
later ones; its free callback clears the static only when the last reference goes. Every NVDEC device takes one. When
the first device closes while another holds the state (the player opens the next movie ahead), av_buffer_unref frees
the static's AVBufferRef and the static is left dangling: the next device's av_buffer_ref reads a buffer pointer from
whatever got that memory and adds one to the word 16 bytes into it (AVBuffer's refcount). Out of the quarantine that is
a silent increment in somebody's block: FFmpeg's XMA side data, as the crashes found. Fixed in nxvideo.c (keep_driver):
before the first device opens, once (pthread_once), the shim takes the first reference and never releases it, so the
static stays valid and each device has its own; the driver stays initialised between movies. Console, the quarantine
build with the fix (con60_nvfix1-2): no crash, about 1.25 million freed blocks held and checked a run, 0 reports, the
race at 30 fps. The play build (renut_play_nvfix: the quarantine not linked) is the card's NRO. The XMA hardening stays
(it costs nothing and catches a future writer).
A test toml's keys go before its first [table] (`[input_p1]`): appended at the end they fell into `[input_p2]` and the
game ignored them (the first quarantine run, and the Ryujinx runs' `nfsmw_captura_cada_s`).

**The menu movies' noise on a second visit: the read cache kept the old movie id (2026-12-03; the user: "videos in
menus by going back and forth in menus they get glitchy").** The player's session (out/console_runs/play_20261203,
renut_112.log, and the Album's clips and screenshot in out/album_20261203: the career menu's video wall green and red
noise, the city movies green between cities) logged `a tagged frame of movie id 6 that is not open` at the second
visit to the championship select (08:07:13; only the first four are logged). Each open of a NAME.bik.hevc took a new
movie id (sfd_hevc.cpp, `NewId`) and the tags carrying it are written into the bytes a read returns; the exact-range
read cache under the handle (host_path_file.cpp, `masseffect_io_ranges_mb`: 512 MB, reads of 128 KB and more, 418 hits
between 08:07:00 and 08:07:15) keeps those bytes by path and offset. The second visit opened the movies again (ids
13-19) and Bink's reads were answered from the cache with the first visit's tags (ids 4-10), pruned 10 s after they
closed: the hook found no movie, Bink decoded nothing and the frame showed whatever was in its buffers. Now a movie
file keeps its first id across opens (`Registry::IdFor`: any cached copy of its bytes is right), and the hook's
decoders are keyed by Bink's frame buffers and the id (fb << 32 | id), so two players of one movie at once do not share
a decoder.

**The race start's pink buildings: textures read before their stream read landed (2026-12-03; the user: "yeah it's
not meant to be pink and glitched there", "I'd prefer if we could fix the issue instead of going to rr6_frames_ahead
= 0").** The player's clip 2026120308090600 (out/album_20261203; tools' pink scan: frame 595 of 655) shows Admiralty
Arch's inner wall and tower magenta and purple for a frame or two at a career event's restart countdown ("5"), the
stone's detail kept: the colour of a texture whose chroma is zero through PGR3's colour encoding. The log at that
second: `[levels] textures with an all-zero level: 53 marked` (39 at the race's first start; dishonored-nx's zero-level
recheck counts uploads that found a level of zeros). Since 2026-12-02 the game's overlapped stream reads complete in
the background (`pgr3_io_async_min_kb = 64`), as on the Xbox 360; the game draws a building whose textures its stream
is still reading, which the 360's GPU reaches a frame later with the read done, while Renut's render thread takes the
draw at once and read the texture before its bytes came (the read marks the pages when done, and the next check
uploaded it again: a frame or two of zeros). Ruled out on the way: the fences (they complete only after the render
thread read the batch, deferred texture fills and the cleaner's reads included), the kept answers (con92 with
`banjo_renut_fast_draw_verify` and `banjo_renut_texture_slot_skip_verify` over three restarts: no difference), the
resolve alias (same format and size only), the 720-line scale switch (the restarts keep 1.2x). Three Playtime runs
with 59 captures (tools/pgr3_console_run.py `--captures`: the Capture button held, the console's own clip; con90 at
720 lines, con91 at 600, con92 with the checks) showed no pink frame: the Playtime event streams less at its restart
(0-10 zero-level marks against the career event's 14).
The fix keeps the background reads and one frame ahead: the reads in flight register the physical range they write
(xboxkrnl_io.cpp, 64 slots, read without a lock), and before the render thread uploads a texture or hashes its bytes
it waits for a read still writing its guest extent (render/textures.cpp `WaitStreamReadsLocked`, at most 150 ms; one
atomic load when no read is in flight). The `[io]` summary's async line counts the waits.
con93 (out/elf/renut_pgo6_use.nro: this and the movie fix; the player's settings, three Playtime restarts, then the
event abandoned and two B presses back to the city select): 362 async reads, **0 waits** and no zero-level upload: the
Playtime restarts did not hit the case, so the wait is in but not yet seen to act; the race held 30.0 fps (render
18.5 ms, GPU 28.7 ms). Not proven: the career event's restart (the player's) is the reproduction; if the pink comes
again, its log's `[levels]` and async lines at that second say whether a read was in flight. The second visit to the
city select opened the movies under their first ids (4-10, `in_tokyo.bik` decoded, no "not open"), the video wall
playing (out/album_20261203/con93): the menu movie fix confirmed. The card has renut_pgo6_use.nro and the player's
pgr3.toml.

### The shader round and the base's shader sync (2026-12-03; the user: "25 shader optimisations go", then 50, A/B tested)

**The base synced** (b61b0c52): the renderer, plume, XenosRecomp, uam and the shader tools from the base at ea6c2573
(ports 461-525), a three-way merge from 7455b9c9. Its first run crashed at the first stored compile: the base's DKSH
cache sync thread was detached, and this libnx has no pthread_detach (fixed: never detached).

**Exact by check, not by argument.** tools/nvir_equiv.py runs uam's final nv50 IR (UAM_IR_DEBUG=1; uam prints each phi
source's block with UAM_IR_PHI_PREDS and float immediates' bits with UAM_IR_HEX_IMM) on 8,192 random inputs per variant,
NaN / infinities / -0 / denormals among them, with Maxwell's FMNMX, .SAT, XMAD, PRMT, ftz and fused mad; branches and
the loops Mesa makes of a switch or a do-while(false) (refused only if one goes round). tools/pgr3_shader_equiv.py
compares two GLSL trees, or one tree under two uam flag sets, on every console variant (deko3d_variants.txt).
Not checkable there: a constant the renderer guarantees equals a shared word (vfetchpgr3), and the preshader's registers.

**The passes** (GPU-weighted instructions on the console's variants; all exact on every variant checked):

| pass | where | effect |
|---|---|---|
| nan7e3 (GLSL) | every 7e3 output: the NaN select before the clamp (FMNMX / .SAT give 0) | -4.2 % pixel |
| selarm (GLSL) | predicated select chains on one condition | -0.8 % |
| negabs (GLSL) | the Xenos `-\|x\| > 0`; tools/pgr3_round_exclude.txt for 8 shaders (0 * c folding) | -1.8 % of those |
| SelectArms (uam) | selects of selects / guarded values (flag 33554432 off) | -1.8 % pixel, -0.5 % vertex |
| constant selects (uam) | selects on a constant condition (flag 67108864 off) | -0.75 % pixel, -0.65 % vertex |
| dowhile2 (GLSL) | do-while(false) exits that break from a nested if | vs_4100C208 61 -> 53 GPRs |
| switchif (GLSL) | a no-fall-through switch as an if chain (Mesa keeps a switch's loop) | bound-fetch vertex shaders -19 to -36 % |
| vfetchpgr3 (GLSL) | the base's vfetch constants (1361 + k) on this port's bound-fetch form | CAFD4C85 -7.7 %, D0E0CD04 -8.8 % |

Tried and dropped (nothing to gain here): trimfold (uam already folds the output trim), a bool round-trip pass and
compare reuse (folded or not cheaper), merged duplicate fetches (none), the GLSL passes on vertex shaders (no change),
perspective-free full-screen interpolation (the shared vertex shader's w comes from its data).

**The console** (the London drive, tools/pgr3_run_compare.py; the drive itself diverges once frame times differ, so the
grid before the throttle, 170-240 s, is the comparable stretch):
- con95 (pgo6, the player's build): grid GPU 25.9 ms, render thread 12.9 ms; the race's 1 % lows 24.4 fps.
- con97 (the sync, 99 % predicted cache, in-run A/B of 334 / 316 / 327 / 335): grid GPU 28.7, render 18.3.
- con98 (the sync + the round): grid GPU 24.4 ms (-4.3 against con97: world shader 5.72 -> 4.83, ps_385C40D2's pass
  1.42 -> 0.72), but render thread 17-22 ms and 1 % lows 16.0 fps: not shipped. On identical work (window 22 of both
  syncs and the pgo6 run: 819,035 draws) the GPU is the same and the render thread 21 ms against 14: the PGO profile
  is from before the sync (the changed functions lose it under -fprofile-partial-training); to train again.
- In-run A/B (con97, ~26 pairs of 4 s): batch 1 (316) GPU -3.6 ms; the texel-step items with the preshader (335) GPU
  -3.0; the preshader (334) GPU +0.0, render thread +1.5 ms: off in app/pgr3_switch_defaults.toml; batch 2 (327:
  ssasr_resolve_dirty_rect, ssasr_scanout_rows_handover) GPU +0.9, render +1.5. SSASR's advice (its notes): rotating
  targets biased its readings by ±0.6 ms; one target at a time, 2 s halves, a no-op control, before these are final.
- The predictor (the user: "do 99% predict"): every prediction kept (no score cut; ssasr-nx's 99.2 % level), from
  con96's list and the player's: 3,007 records, 5,796 predicted, 9,646 stage variants with the A/B halves (6,958
  shipped only); 64 run-time compiles were left in con97 and con98.

The card is back to renut_pgo6_use.nro, its cache and the player's pgr3.toml; the test files are renamed beside them.

**All 50, where each stands** (the user: "fully finishing all your shader work all 50 of the ideas"; the table's
repeats, 31-43, are the first 25 again in other words and share their rows):

| # | Idea | Where it stands |
|---|---|---|
| 1 | nan7e3 | in (exact, -4.2 % pixel) |
| 2 | selarm | in (exact) |
| 3 | negabs | in (exact; 8 shaders excluded) |
| 4 | SelectArms (uam) | in (exact) |
| 5, 6 | phi guard, if-sink (uam) | not done: the motion blur's taps already sit in its branch; what follows the join (the 10-term sum) is the part a sink would skip, and only for the pixels the blur leaves (alpha < 1; how many is not measured) |
| 7, 9' | constant selects, also from moved immediates (uam) | in (exact) |
| 8 | dead branches of the bound-fetch vertex shaders | in, as switchif and dowhile2 (exact) |
| 10' | the alpha test folded at "always" | nothing to do: DK_ALPHA_FUNC is a constant, uam folds it |
| 11 | range clamps | none found |
| 12 | early alpha discard (uam earlyDiscards, off-flag 134217728) | exact, moves nothing in the hot shaders |
| 13, 31 | perspective-free full-screen interpolation | dropped: the shared vertex shader's w comes from its data |
| 14, 32 | level-0 taps | not done: needs each draw's sampler state (levels, filters, anisotropy) in the pipeline key |
| 15 | blur tap order | not done |
| 16, 42 | the game's flag constants as specialisation | not done: per-draw variants of the world and reflection shaders, a compile and pipeline cost not shown to pay |
| 17 | lookup-texture conversion constants (slots 8-15) | in from the base (ssasr_gpu_fetch_conversion_hi, constants 1300 + r) |
| 18, 40 | the GLSL passes on vertex shaders | no change |
| 19, 41 | the base's vfetch constants on PGR3's bound fetches | in, as vfetchpgr3 |
| 20, 33 | early depth for 9FB36BC1 | dropped |
| 21, 35 | cheaper resolve copy | already a drawn texel copy (banjo_deko3d_draw_resolves); not done |
| 22, 37 | depth resolve as a view | not for PGR3: its depth resolves are read as float (sasrt_gpu_depth_resolve_float_ps) |
| 23, 38 | UI upscale fused into present | not possible: the HUD is drawn on the upscaled image |
| 24, 39 | overlay pass skipped | not done: "present and overlays" is the scan-out |
| 25, 43 | 99 % predicted cache | in |
| 26 | merged duplicate fetches | none |
| 27, 28 | fetch-early and list scheduling (uam) | not done |
| 29 | indirect constant loads made direct | not done |
| 30 | bone index clamps | dropped: not exact without a proven range |
| 34 | clear skip | not done |
| 36 | resolve of an unchanged source skipped | in from the base (banjo_renut_resolve_skip): 0 in the race, every source changed |
| 44-46 | shadow map 512, reflection faces 256, bloom 341x200 | `pgr3_xbox_size_aux` (+1 +2 +4): 7, on in app/pgr3_switch_defaults.toml (the user: "I want it on by default"); NOT pixel-identical |
| 47 | reflection cube 3 faces an update | `pgr3_cube_half_rate` (A/B 446), off; NOT pixel-identical |
| 48 | motion blur 5 taps of 10 | `pgr3_mblur_half_taps` (A/B 447; constant 1420, pass mbhalf: 1651 -> 1006 instructions, 12 -> 7 fetches), off; NOT pixel-identical |
| 49 | motion blur at half resolution | not done (48 instead) |
| 50 | each A/B half's GPU passes | in from the base ("GPU profile by A/B half") |

**Retrained and measured (2026-12-03 evening).** The five cities trained again on the round's instrumented NRO (con99-103:
Tokyo, Las Vegas, New York, London, the Nurburgring; streams 11-15 merged into `pgo-inplace/`), the release built clean
from it. London grid (170-240 s), render thread / GPU ms a frame: pgo6 12.87 / 25.93, con98 (stale profile) 17.13 /
24.42, con104 (fresh profile) 14.45 / 22.97. Per draw over the race: pgo6 5.58 us, con98 7.90, con104 6.79.

**The in-run A/B as pairs** (tools/pgr3_ab_pairs.py: each target's 2 s pairs over a span, no-op controls 1 and 509):
con106 on Tokyo's start grid (17 pairs each, controls within 0.07 ms render / 0.04 ms GPU) and con107 on the London
race. Off - on: the half-rate cube (446) render +1.24 ms, GPU +1.72; motion blur Off against High (447) GPU +1.19; the
base's batch 2 (327, 317, 318) and compute scan-out (337) nothing; the preshader's second set (336) render -0.51 on the
grid and -1.10 in the race (on costs), off with the preshader (the user: "turn both of the preshader things off"); the
scale codes (307) -0.31 and the texel step size (332) -0.24 on the grid, nothing in the race: off (the user: "just
turn off the two costly items"; the rest of batch 1 stays, 308-311 carrying vfetchpgr3). con98's race had credited
batch 1 and the Sunshine items with ~3 ms of GPU each; with two controls in the run nothing of it showed.
tools/deko3d_variant_cache.py --drop takes the constants of features now off out of the recorded pipelines.

**Settings added:** the game menu's Motion blur (High / Low / Off; `pgr3_motion_blur`, constant 1420 0-2; Low -0.82 ms,
Off -1.19 ms) and Right stick throttle (`input_right_stick_throttle`, off: the right stick pushed right as RT, from a
6 % dead zone to the whole trigger; the camera's stick then centred), src/pgr3_menu_rows.h (12 languages). The Xbox
sizes are on (the reflection faces needed the test before the multisampled one: PGR3's are multisampled on the 360).
NRO 1.0.0, ChanseyIsTheBest, the box-art icon (the user's file, kept out of git).

**The time trial crash (19:22, the player's test):** the uam thread's memcpy of a 49.8 KB variant's text overran a
buffer (rex_crash.log's last record: data abort writing at a page boundary, x25 = 49852, the copied bytes the variant's
#define lines; Atmosphere's report 2345-0102 from the handler). The time trial asked for 21 run-time variants of
484F06FA / D61DCF2A / 529F1AF6 in nine seconds; all 21 compile cleanly on the PC, under ASan and UBSan too. Not found
yet; the predicted cache now has them (--runtime-log of that session's log), so the time trial compiles none.

**DLC:** the user's three packs (Pack 1: 12 cars, Pack 2: the three Cadillacs, Pack 3: 12 cars; title 4D5307D1,
content type 2) go in the card's `dlc` folder, read in place (renut_engine/dlc_install.cpp). They hold no shaders (nor
do the base game's car files: every shader is in the executables); their pipelines are to be recorded on a run with
the cars. The extracted files are in D:\projectgothamracing3\dlc_packs, outside the repo.

## The DLC cars' lights and plates (2026-12-14, GitHub issue 1: "graphical issue on dlc cars in garage")

The report: the Audi RS4 (Pack 1) in the garage and the dealership with red and white stripes on its headlights, fog lights
and number plate, its grille smeared. It is the same on the PC in 1.0.0, and not in the emulated Xbox GPU
(`--gpu_plugin=xenos --banjo_renderer=emulated`), so the game's data is right and Renut's draws are not.

A car's parts come in two vertex sizes, 20 bytes (position, normal, texture coordinates) and 28 (with tangents, for the
bump map). `sub_82206700` sorts them: it asks each part's vertex declaration for its elements with Direct3D's
`D3DVertexDeclaration_GetDeclaration` (`sub_823CA6E0`) and adds up their sizes. Renut makes the declarations itself (a
guest handle, its own object behind it) and had no hook on that function: the original read the Xbox object's fields
out of Renut's handle, so every part counted as one without tangents. Such parts were then drawn with the 28-byte
layout where theirs is the 20-byte one, each vertex with the texture coordinates of the next. Every car goes through it; it showed
most on the RS4, whose light glasses and plate are such parts.

Fixed with the hook (`D3DVertexDeclaration_GetDeclaration_hook`, hooks/shader.cpp; the base has it since its first port,
unused here). XDK 2.0.2099's object: the element count at +8, the elements at +36 (later XDKs +24 and +52). gw.xex does not link the
function. Checked in the dealership's list, the showroom and the garage after a purchase, against the emulated GPU: the plate
reads "PGR", the lights and the grille are right. The blue windscreen in the garage is the game's own reflection of the
room's windows, the same in all three.

- **A hook added later needs `tools/post_codegen.py` again.** `tools/direct_calls.py` had turned the callers' calls of the unhooked
  function into direct ones, and the first build with the hook still drew the stripes.
- The other 49 Direct3D functions the game calls and Renut does not hook were read for the same fault (a field of an object
  that Renut makes): none.
- **Issue 2, "game crashes when I try to buy the Audi RS4":** the purchase goes through on the PC in 1.0.0 and now, from the
  list to the garage, and in the Switch build in Ryujinx with the DLC read in place and 94 shader variants compiled on the way. The
  function above is not its cause. Not tried on the console yet; the suspect stays the run-time compile crash of 2026-12-03 ("The time trial
  crash" above), since 1.0.0's shader list has none of the DLC cars' pipelines.

## The newest base (2026-12-14)

The base's 109 commits from port 460 to 770: [ultimate-sync.md](ultimate-sync.md) has what differs and why.

**Code checks** (`tools/run_pc.ps1` with `banjo_cpu_verify` and the guard on every call; the menus and a London race): 347,748,106
calls of 833 copies and natives compared with the originals, 0 differences.

**Natives from the library** (`natives/`, `tools/natives_find.py out/renut_image.bin --xdk 2.0.2099`: 25 of its functions are in
PGR3, 18 were here already). `app/src/cpu/hot/pgr3_hand_library.h`, `hand.txt`:

| Function | From | Calls compared |
|---|---|---|
| `sub_823C9DB0` SetVertexShaderConstantF (35 callers) | kameo-nx | 4,129,909 |
| `sub_823C9EF8` SetPixelShaderConstantF (26 callers) | kameo-nx | 1,347,137 |
| `sub_82478CF0` the C runtime's small memcpy | blur-nx | inside its callers' copies |
| `sub_8247E910` memmove | bangaio-nx | 30,440 |

Not taken: `sub_82479D68` (_finite, pgr4-nx's: nothing calls it directly) and `sub_8242A568` / `sub_8242A648` (the same shape as the
native of `sub_8242A3A8`, but over other decoders).

**In Ryujinx** (a plain build without prefetch rules; `renut_prefetch_selftest = false`, or the emulator ends at the first frame): the menus with
their movies, a London race and an eight-car Tokyo race to its results, no error in the log.

**The music** would have gone mute: PGR3 sets its volume to 0.0 and means it heard, and the base's default is now the title's own
volume. `xmp_volume_override = 1.0` in `app/pgr3_switch_defaults.toml` and, for the PC, in `renut_app.h`.

## The memory predictor (2026-12-14)

[memory-predictor.md](memory-predictor.md) has the method. Recorded with a `RENUT_MISS_CENSUS` PC build (it runs at 26 to 30 fps here, so
the races were driven) in four cities, seven opponents beside the car, a few seconds after the start: London, Tokyo at night, New
York, and Las Vegas, which the search never saw. The game drives itself from a text file: `input_live_file` (PC only, with an
`input_script` that is not empty). It lives in rexruntime.dll: copy the DLLs with a new renut.exe, or it does nothing.

Share of its time a recorded thread waits for memory, without rules: the first **56 %**, two others 15 and 17 %, a fourth 34 %. **The first is
`XT@8228E150`, the thread that decides how each sound plays, not the main thread** (first written here as "main" and "render"; Renut's render thread runs
none of the game's code, so no rule can reach it). `app/src/cpu/hot/prefetch_ahead.txt`: 108 rules at 83 loads, two searches (`--earlier 250`, then `--start` with
`--earlier 400 --top 140 --least 0.00015`). In the model, on Las Vegas:

| Thread | Cycles with the first 57 rules | With all |
|---|---|---|
| first (`XT@8228E150`, sound control) | -30.9 % | **-35.3 %** (waiting 57 -> 25 %) |
| second (sound mixing, by the functions its rules are in) | -8.6 % | -9.4 % |
| third (main, the same way) | -1.2 % | -3.4 % |
| fourth (small; perhaps `XT@822819E8`) | -5.2 % | -6.6 % |

**On the Switch** (2026-12-14, plain builds with and without the rules, parked on an eight-car grid, one run each; the game picks other rivals every
time, 3,650 against 3,090 draws, so threads that draw are compared by the draw, sound threads by their share of a core):

| Game thread | With the rules |
|---|---|
| Main | +3.2 % a draw (within a run's noise) |
| Sound mixing (`Audio Worker`) | -0.8 % |
| **Sound control (`XT@8228E150`)** | **-21.3 %** (19.6 -> 15.4 % of a core; its 10 s readings swing by a tenth, 8 of them against 3: 10 to 30 %) |
| Animation (`XT@822819E8`) | +5.4 % a frame (noise) |

A gain on one thread, 4 % of a core; none to be seen in the frame rate, and the driven races of the same day (1 reading against 2) do not show it.
The model names the right thread and promises too much: -35 % there, and -9 % on the mixing, which did not move.

`silent_stores.txt`: 23 stores that mostly change nothing. The audio mixer's native (`sub_82412BF8`) asks for its entries itself, as the rule in
the function it replaces does. All of it checked by the guard in an eight-car Tokyo race: 341,071,851 calls of 839 copies and natives, 0
differences.

**The main thread's machine code against Katamari's** (2026-12-15; the parked grid, build 791 without trail loads, against Katamari's
demos on base build S6, each with its own ELF; every sampled instruction of recompiled code in the main thread):

| A sample lands on | PGR3 | Katamari |
|---|---|---|
| a load | 59.8 % | 57.4 % |
| a prefetch | 0.6 % | 8.9 % |
| integer arithmetic | 16.4 % | 12.3 % |
| a store | 15.4 % | 11.0 % |
| FP / SIMD | 6.1 % | 7.7 % |
| a byte swap | 1.3 % | 1.3 % |
| (loads and stores through x27, the guest registers, and the stack) | 15.0 % | 9.4 % |
| machine code's share of the main thread | 49 % (10.7 of 21.2 ms) | 87 % |

A sample lands on the oldest unfinished instruction, so "a load" is a cache miss or a load at the head of a dependent chain (an L1 hit
still takes 4 cycles, and every guest pointer is swapped and rebased before the next load); the console's counters are not for programs
(PMUSERENR_EL0 0). The memory model of 2026-12-14 (15-17 % of the main thread waiting) and the trail (no gain at 291 K lines asked for a
second) say most of PGR3's are the second kind: work for code generation (guest registers kept in host registers, address arithmetic folded
into the load), not for prefetching. Half of PGR3's main thread is the renderer's capture code, which code generation does not touch.

**Where a sampled load's address came from** (the same two runs; the 24 instructions before each sample traced back; `out/prof/chain.py` of
pgr3-nx; PGR3 1,136 samples, Katamari 3,014; shares of the main thread's machine-code samples):

| The sample is on | PGR3 | Katamari |
|---|---|---|
| a load whose address was itself just loaded from memory (a chain link) | 23.6 % | 25.9 % |
| of them, two / three loads feeding each other in a row | 6.5 / 0.2 % | 4.7 / 4.7 % |
| a load whose address was known early | 21.0 % | 24.3 % |
| a guest register loaded from the context, or a load through one just reloaded | 6.5 % | 3.6 % |
| a spilled value reloaded from the host stack, or a load through one | 7.6 % | 3.5 % |
| not a load | 40.2 % | 42.6 % |

Chain links are 2.5 ms of PGR3's main thread a frame (12 % of it) and 22 % of Katamari's main thread. No single guest register stands out
in the context reloads (r3 0.8 %, r4 0.6 %, r1 0.3 %). Ideas against the chains, none tried: the pointer guessed from the last visit and
checked by a predicted branch (the trail found 86 to 100 % of visits repeat), host function pointers beside the vtables, hot pointer fields
kept little-endian at every site that touches them.

**Tried and taken out: the trail** (base ports 779-790, 2026-12-15): the base's predictor that learns the order of the game's loads as it runs,
with PGR3's own list (339 loads from the recorder's census, no `fan` rules) and the base's settings (2 threads, a look every 100 us). The parked
eight-car Tokyo grid, the console's normal clocks, a full shader cache, two runs of each, ms of CPU a frame:

| Thread | Trail on | On the list, `memory_trail = false` | Not on the list | The build before port 787 |
|---|---|---|---|---|
| Main | 21.73 / 21.65 | 21.17 / 21.21 | **20.91 / 20.93** | 21.54 / 21.29 |
| Render | 30.13 / 30.25 | 29.81 / 29.80 | 30.05 / 29.89 | 29.40 / 29.28 |
| Sound control (`XT@8228E150`) | 2.54 / 2.54 | 2.58 / 2.58 | 2.48 / 2.49 | 2.42 / 2.41 |
| Animation (`XT@822819E8`) | 10.51 / 10.55 | 10.53 / 10.46 | 10.52 / 10.55 | 10.46 / 10.49 |
| The trail's helper | 5.64 / 5.71 | 0 | 0 | 0 |

It learns the order almost perfectly (the main thread 100.0 % "as the last time", 1.08 M visits a second; animation 89.5 %; in a race sound
control 96.5 %, 1.8 M visits) and is still slower: the main thread +0.5 ms on, +0.3 ms with only its loads in the code, and the helper 17 % of a
core. Out of the list. A driven race shows none of this: there the GPU sets the pace (43 to 72 ms a frame).

**Tried and taken out: numbers that pick a pointer from a table** (`index`, 2026-12-14). What is left waits mostly in an expression graph
(`sub_823BBE18`, `sub_823BB6E0`, `sub_823BA318`, `sub_823B9F60`: a node's inputs are 16-bit numbers of nodes, looked up in a table, each
evaluated through its vtable). A rule kind that looks up the next number's node was written for it, into the code, the model and the search (203
such places in the game, tests passed). At best -0.7 % of the main thread on its own, and 0.3 to 3 % **slower** on top of the rules
above: the nodes lie in memory about in the order they are evaluated, so "so many bytes ahead" gets there for less.

## The shader predictor with today's renderer (2026-12-15)

The packed vertices and the raw vertex inputs changed most vertex shaders' keys, so no older cache fits. A driven race with a cache made for the
parked grid alone compiled the rest as it went: 2 to 6 fps. Counted against that race's own log (153 shaders compiled while it ran):

| Cache made from | Shaders | Of the 153 |
|---|---|---|
| The lists of 3 December and the parked grid, predicted | 8,852 | 30 |
| The same with `--generic` | 11,256 | 99 |
| And a race recorded in the emulator (an eight-car Tokyo night race, `banjo_deko3d_variant_log = true`) | 12,222 | 131 |
| And the console's log (`--runtime-log`) | 12,418 | 153 |

A city the new lists had never seen (London, alone, in the emulator, the car stopped at a barrier) asked for 66 shaders that were not shipped; the
last cache had 62 of them. With London's own list it is 12,646 shaders, 55 MB.

**But record on the console.** The next race on the console (an eight-car Tokyo night race with that cache) still compiled 333 shaders: 699 of its
906 were in the cache, and nearly all the rest differ in the game's own on/off constants (1128-1156; 1148 above all), which the emulator's save and
settings set otherwise. None of them made a draw wait (the generic versions drew meanwhile), but the compiles took about 550 s of a core. With that
run's `pipeline_list.bin`, `deko3d_variants.txt` and log the cache is 13,390 shaders, 57 MB, and has all 906.

**Testing on the console: a driven race starves the system core.** In an eight-car race core 3 is 0.4 to 12 % idle (`system core 3: idle` in
rex_profile.log; 50 to 60 % before the start): `Audio Worker c0` and `renut stage` run there at 0x2B / 0x2E. The console's own network then
answers one ping in three, sys-botbase and FTP time out, and rex_profile.log has no report from the race (its writer is at 0x3B on that core).
The two races that lost it (2026-12-15) compiled hundreds of shaders in the background (684 and 333 the prebuild waited for, `uam compile` at
0x2B on core 2); the one that kept it, 97. Both left the game running (the closing presses were lost). The renderer's 10 s lines in the log still come. Use the parked grid for CPU comparisons, and read a race from the renderer's lines.

So after a change to the vertex layout: a race in the emulator (the layouts), then one on the console, both with `banjo_deko3d_variant_log = true`.
Their `pipeline_list.bin` for `--sample`, `--list` and `--raw-inputs`, their `deko3d_variants.txt` for `--variants`, the console's log for
`--runtime-log`.

    python tools/deko3d_variant_predict.py --sample NEW --sample OLD --table out/deko3d_shaders/shader_cache_deko3d.cpp \
      --glsl out/deko3d_shaders/glsl_opt --out predicted.txt
    python tools/deko3d_variant_cache.py --list NEW --list OLD --predicted predicted.txt --raw-inputs NEW --variants deko3d_variants.txt \
      --runtime-log renut.log --shipped-only --generic --code-copy 4:6 --glsl out/deko3d_shaders/glsl_opt --jobs 10 --out deko3d_shaders.bin

## Loads and branches: what can be predicted (2026-12-15)

The user: "I need crazy innovative ideas to overcome this cost", "try all 6 in one build", then "how do we predict single slow loads",
"spend your effort here: value feeds a comparison or test ... the branch's direction", "figure out what the game is actually waiting on in
terms of memory". What was built, what the console said, and what is left.

### Pointer guesses (tools/value_guess.py): no gain, the rules are empty

A load whose value is a pointer the next load needs was given a guess (the value it had the last time, a word per rule), the next load
started from the guess, and the guess checked against the load behind it (`REX_VG_LAST` / `REX_VG_SLOW`; 287 rules from the PC recording).
In-run A/B 453 on the parked grid, 22 windows of 4 s each way, the corrected macro (build vg2: the off half does no bookkeeping either):

| | Main thread, ms a frame | All threads |
|---|---|---|
| Guesses on against off | -0.02 (middle half -0.06 to +0.02) | +0.05 (-0.2 to +0.3) |
| Diagnostic 454: the same 287 loads two cycles later, guesses off | +0.20 (+0.12 to +0.23) | +0.4 |

Nothing. The first build (vg1) had shown -0.26 ms, but its off half still stored the memo: an upper bound, not a gain. The diagnostic says what
there was to win: two cycles at every one of those loads are 0.2 ms of the main thread, and a guess saves about that while its own load,
compare and branch cost as much. The cache model had said the same beforehand (guesses 100.05 to 101.6 % of the cycles; guesses that are
never wrong and cost nothing 99.7 %). The pass stays (CMake RENUT_VALUE_GUESS, the test), `value_guess.txt` has no rules.

Also in that round: the game's memory is on 2 MB blocks already (base, 2026-11-05; the `[tlb]` lines: every view within 2.3 ns of the best
but +0xE0000000, +34.9 ns, 7 % of the accesses: the model's page-walk share is 0.002 %, left); 66 virtual-call sites promoted from a PC
census (`app/indirect_promotions.txt`, 89 % of the calls); flipped fields and a scout were dropped on the diagnostic above.

### What the game waits for (the cache model over a recorded race, tools/miss_replay.cpp)

Three one-second traces of an eight-car Tokyo night race with today's 108 prefetch rules. A thread's share is of all the modelled waiting:
main 35 %, sound control 30 %, animation 21 %, audio mixing 11 %; in its own time the main thread waits 17 %, sound control 23 %, animation 25 %.

| What is read | Thread | Share of the waiting | The data |
|---|---|---|---|
| Animation keys: the binary search over a track's key times, then the key (`sub_8225FA20`) | animation | 10.7 % | 905 KB, 14,500 lines |
| The sound engine's graph: each node's first word, then its fields (seven functions around `sub_823BB6E0`) | sound control | 17 % | about 1 MB |
| Sample buffers (`sub_82410420`, `sub_82412BF8`) | audio mixing | 4.2 % | 700 KB, in order |
| Streamed data being unpacked (`sub_821B0AA8`) | streaming | 2.2 % | 1.8 MB, in order |
| The track's object table, a byte an object (`sub_82251088`) | main | 1.7 % | 378 KB |

The cause is size: a core's first cache is 32 KB and the second 2 MB for all four cores and the renderer, and the animation keys and the
sound graph are about 1 MB each, read again every frame. `python tools/miss_wait_what.py` prints the table from a recording.

### The branch census (app/src/cpu/branch_census.cpp, tools/branch_census.py)

The Switch's counters are closed to programs, so the numbers come from a PC census build (-DRENUT_BRANCH_CENSUS=ON, after
`python tools/branch_census.py --gen app/generated`; `--restore` after it): every conditional branch and table jump of the generated code goes
through models of a branch predictor, a set a thread: two bits a branch by its address, the same counters picked by the address and the last
12 or 16 outcomes, and for a table jump its last target and its target after the same two jumps. `logs/branch_census.txt` every 15 s;
`logs/branch_census.go` starts the counts again. `tools/branch_report.py` and `tools/branch_shape.py` read it. A wrong guess is taken as
16 cycles of the A57 (15.7 ns).

An eight-car Tokyo night race, 96 s, 658 game frames (the census build is slow; the main and animation threads work by the frame, the sound
threads by the clock):

| Thread | Branches a frame | Wrong: by the branch alone | 12 outcomes | 16 outcomes | ms a frame (12 / 16) |
|---|---|---|---|---|---|
| Main | 878,000 | 8.2 % | 8.0 % | 4.6 % | 1.22 / 0.75 |
| Animation | 229,000 | 17.3 % | 8.9 % | 7.3 % | 0.32 / 0.26 |
| Streaming (two threads) | 223,000 | 8 to 20 % | 8 to 14 % | 5 to 12 % | 0.44 / 0.35 |
| Audio mixing | 637,000 | 5.1 % | 1.9 % | 1.6 % | 0.19 / 0.16 |
| Sound control | 75,000 | 8.4 % | 7.7 % | 3.1 % | 0.09 / 0.04 |

The main thread's are spread thin: 8,401 branches, 18 of them a quarter of the wrong guesses, 105 half, 553 three quarters. By what the branch
skips: another block 38 %, stores or calls 23 %, a table jump 16 % (42 switches; five hold most: 823499D4, 82246798, 82257668, 82208C70,
82246B10, the script evaluators' dispatch), one to three register moves 12 % (853 branches: the only ones a select could replace, and 3 % at
coin-flip branches), the rest loops and returns. No single change there is worth more than about 0.1 ms.

The one concentrated branch is the rotation sampler's search, `sub_8225FA20` at 8225FA7C: 35,000 times a frame, taken 51 %, wrong 47 % by
itself and 28 % with history: 0.15 ms a frame, and its loop's end (8225FA94) another 0.05. The translation sampler's search has two keys on
most tracks and is guessed right (2 to 5 % wrong).

### The key search: the next record's lines a record early, and a select (tools/key_search.py)

Where the memory and the branches meet. On the parked grid the console's profile has 59 % of the animation thread's samples in
`sub_8226E568`, and 16 % of the thread's (1.6 ms a frame) on two instructions of the rotation sampler inlined there: the search's `ldrh`
(344 of 3,725 samples) and the key's load behind it (252). The peek of the next record's header by today's prefetch rule is another 58.

**What does not predict it.** A track's own last answer: on the recording the answer is the same as the track's last one 9 % of the time
and more than eight keys away 75 % (the same clip is sampled by several objects at their own times, and a frame moves on by more than a
key). The attempt of 2026-12-02 (docs/pgr3-natives-worker-main.md) remembered each track's answer and loaded the search's path in front of
the search: no lead, the same misses a few instructions earlier, slower.

**What does.** The caller samples a row of 52-byte records at one time t, rotation and then translation of each. The next record's answer
lies about as far through its keys as this one's: guessed as (lo + 1) * n' / n - 1, the guess is within 4 keys of the answer 55 % of the
time and within 16 for 93 % (counts: median 192, 546 at most; 2 % of neighbours have the same count). The search's path to the guess is
the search's path to the answer except at its last steps, so the lines of the middles down to a range of 32 times, the two ends of that
range and the key's line with its nearer neighbour are 95.7 % of the lines the next search reads and 89.7 % of its keys' lines, for 4.9
prefetches a search (it reads 3.8 lines). They are asked for when this record's search has its answer: this record's key decoding and its
translation track lie between the prefetch and the use.

The pass (`app/src/cpu/hot/key_search.txt`: the loop's address, the bytes to the next record's track, the keys' offset and size) reads the
loop's registers from its statements and refuses a loop that is not this search statement for statement; all it adds are lines:
`REX_KS_AT` (the track and its count, where the times' pointer is loaded), `REX_KS_NEXT` behind the loop, and `REX_KS_PICK` in front of the
search's two-armed step: the same two assignments by a mask, then a jump over the original statements, which stay in the text and run when
the part is off. The next record's three words are read only on the page this record's were just read from. Nothing the search computes
changes: `python tools/tests/key_search_test.py` runs the marked statements against themselves on 22,433 searches of arrays of 1 to 300
keys (registers, flags and probes the same with the select and with the branch; every line a search reads was asked for when the guess is
the answer) and compiles the block for the Switch with -Wall -Werror. The whole generated code has two loops of this shape, the two
samplers; the translation sampler's has two keys on most tracks and branches the predictor gets right, and has no rule.

**The console** (build ks2, the parked grid, in-run A/B, 22 or 23 windows of 4 s each way, CPU 1020 / GPU 460.8 / memory 1600 MHz;
"other threads" is all threads less main, render and stage: the animation thread and the sound's):

| A/B | Other threads, ms a frame (middle half) | Main thread | Kept |
|---|---|---|---|
| 1, control | -0.03 (-0.20 to +0.24) | -0.02 | |
| 455, the next record's lines a record early | **-1.49** (-1.74 to -1.26) | +0.01 | yes |
| 456, the search's branch as a select | +0.03 (-0.32 to +0.21) | -0.02 | no: the rule has no `select` |
| 457, the prefetches into the first cache, against the second only | -0.59 (-0.82 to -0.46) | +0.02 | the first cache |
| 458, the header of the record after the next asked for too | +0.04 (-0.28 to +0.25) | 0.00 | no: taken out |

The animation thread's 10.1 ms a frame becomes about 8.6. The frame rate does not move (the render thread holds it).

### The same scene at two processor clocks (2026-12-15)

The system refuses an application's request for its boost configurations in handheld (`apmSetPerformanceConfiguration`: 0x494 for
0x92220009 / 0x9222000B and for 0x9222000A / 0x9222000C; `appletSetCpuBoostMode` answers 0 and moves nothing), so `pgr3_diag_cpu_boost`
measures nothing on this console. The user's own overclock did it instead: stand_ks2 ran at CPU 1020 MHz and stand_clk3 (the same
scene, the next build) at CPU 2397 MHz, the memory at 1600 MHz in both (GPU 460.8 and 1228.8). With time = C / clock + M, M is the part
that does not follow the processor's clock: waiting for memory, and whatever else takes a fixed time (system calls, timed waits):

| Thread | ms a frame at 1020 MHz | at 2397 MHz | Ratio (2.35: all of it follows the clock) | Does not follow the clock |
|---|---|---|---|---|
| renut render | 29.23 | 13.71 | 2.13 | 8 %, 2.2 ms |
| Main | 20.35 | 11.30 | 1.80 | 23 %, 4.6 ms |
| Animation (XT@822819E8), the key search's prefetches in | 9.62 | 4.45 | 2.16 | 7 %, 0.6 ms |
| Audio Worker | 7.24 | 3.95 | 1.83 | 21 %, 1.5 ms |
| renut stage | 4.58 | 2.16 | 2.12 | 8 %, 0.4 ms |
| rnbg ring cleaner | 2.66 | 1.80 | 1.48 | 44 %, 1.2 ms (it sleeps and polls) |
| Sound control (XT@8228E150) | 2.39 | 1.55 | 1.54 | 39 %, 0.9 ms |

Two builds and two GPU clocks, so a few per cent either way; but the order is clear: the main thread has the most time that a faster
processor does not shorten (4.6 ms, the game's own code and the renderer's recording of its calls together), then the audio worker
and the sound control thread; the animation thread, with the key search's lines asked for early, has little left.

**The rule search on the new recording** (tools/prefetch_tune.py with `--logs`, from the 108 rules): 26 more rules, the modelled cycles
gone 14.55 % -> 15.96 % on the traces searched and 14.70 % on a trace it did not see. Not taken: a tenth of a per cent of the model is
below what the console's A/B can show.

### The main thread's time that does not follow the clock, by function (the user: "figure out the functions")

A matched pair, `python tools/pgr3_profile_two_clocks.py stand_ks2 out/prof/ks2.elf stand_ks2oc out/prof/ks2.elf`: the same build (ks2)
on the parked grid at CPU 1020 MHz (51 reports, 7,066 samples of the thread) and at 2397 MHz (36 reports, 2,695 samples), the memory at
1600 MHz in both. The thread: 20.35 -> 11.21 ms a frame, 4.44 ms (22 %) not following the clock; the game's recompiled code 10.06 -> 5.85
(2.74 ms, 27 %), the port's own code 8.81 -> 4.56 (1.41 ms, 16 %), the hand natives 1.49 -> 0.80 (0.29 ms).

| Family | Functions | ms at 1020 MHz | at 2397 MHz | Does not follow the clock |
|---|---|---|---|---|
| Game: the scene interpreter (82246000-8224BFFF: sub_82246730, sub_82249D70, sub_82246A88, ...) | 19 | 3.96 | 2.15 | 0.80 +-0.18 ms |
| Port: state calls (SetTexture, Rr6Bind, SetIndices, the map lookups) | 72 | 3.36 | 1.78 | 0.62 +-0.17 |
| Port: handing draws to the render thread (QueuePrefetchedPlain, CaptureDelta, QueueDraw, records) | 19 | 4.05 | 2.02 | 0.51 +-0.18 |
| Port: other | 103 | 2.16 | 1.11 | 0.32 +-0.14 |
| Game: the track's object table (sub_82251088 and two more) | 3 | 0.45 | 0.37 | 0.30 +-0.07 (67 % of its time) |
| Game: 8234xxxx (sub_82349870's hash lookups) | 7 | 0.21 | 0.26 | 0.29 +-0.06 |
| Game: 8215xxxx (sub_82156F28, sub_8215F850, sub_82157EF8) | 10 | 0.40 | 0.33 | 0.28 +-0.07 |
| Game: 8223xxxx (sub_82235888, sub_82233480) | 12 | 0.81 | 0.45 | 0.18 +-0.08 |
| Game: 821Cxxxx (sub_821CE950) | 17 | 0.32 | 0.23 | 0.17 +-0.06 |
| Game: 8217xxxx | 17 | 0.14 | 0.14 | 0.13 +-0.05 |
| Game: its D3D library (823C0000-823DFFFF) | 50 | 0.81 | 0.37 | 0.05 +-0.08 |

The single functions: sub_82251088 0.27 +-0.07 ms (0.42 -> 0.34), QueuePrefetchedPlain 0.27 +-0.09 (0.80 -> 0.50), sub_82246730 0.21 +-0.07,
sub_82349870 0.19 +-0.05 (0.12 -> 0.16), sub_82249D70 0.19 +-0.08, SetTexture 0.17 +-0.06, sub_82246A88 0.16 +-0.08, sub_82156F28 0.10,
sub_8215F850 0.10, sub_82235888 0.09, the unordered map's lookup 0.09, sub_82233480 0.09. Fifteen functions are more than two standard
errors above zero, 1.9 ms together; the 620 functions sampled have the rest in hundredths. No function has a tenth of it.

What they read (the PC recording of a race; the grid is another scene, so by kind only): the object table pass reads one byte of each
object over 378 to 473 KB (27 % of those loads miss the first cache); the interpreter follows node pointers over 60 to 100 KB a function
(`lwz r10,0(r29)` in sub_82246A88 misses 49 %, `lhz r10,0(r31)` in sub_82246730 15 %); sub_82349870 and sub_82347240 are hash buckets and keys.
The port's part is lines that travel between the main thread's core and the render thread's: each of the 3,441 draws is written into a ring
slot the render thread emptied, and the state records it reads back.

### Prefetches in those functions (the user: "any more prefetches we can add in the 15 functions?")

Inside the fifteen functions that are clearly above zero in the two-clock table, by instruction (the same two profiles), the time that
does not follow the clock is concentrated in two: `sub_82251088` (two loads, 0.14 ms each: a visited record's byte at +4 and its word at
+48 / +96) and `QueuePrefetchedPlain` (0.29 ms on the exchange of a ring run's state word, RingRunAppend's). The others have it a sample an
instruction: the interpreter's node loads, `sub_82349870`'s buckets (no address before the hash is made), the rest too thin to place.

**Rules that never ran.** Five rules of prefetch_ahead.txt sit in functions the console runs as hand natives, written before the rules
were found: `sub_82251088` (82251134 ahead 192 and 256, 822511F0 ahead 104), `sub_8239A5D0` (8239A670 ahead 192), `sub_8239D0E0` (8239D13C
ahead 327f). A native is not marked by tools/prefetch_ahead.py.

What was built, each with a bit of `g_pgr3_ks_mode` and an in-run A/B target, and the console's word (build pf1, the parked grid,
**CPU 2397 / GPU 1228.8 / memory 1600 MHz**, 22 or 23 windows of 4 s each way; the log of so long a run rotates: `logs/renut_N.1.log` is its
first part):

| A/B | What | Main thread, ms a frame (middle half) | Other threads | Kept |
|---|---|---|---|---|
| 1 | control | +0.02 (-0.03 to +0.03) | +0.08 (-0.04 to +0.28) | |
| 458 | `sub_82251088`'s native: the next visited record's three lines, found in the bitmap, a whole entry early (pgr3_hand_main2.h) | **-0.23** (-0.28 to -0.20) | -0.10 | yes |
| 459 | the draw run's lines taken for writing at QueueDraw's start (`render_thread::PrefetchRunAppend`) | -0.04 (-0.08 to 0.00) | -0.03 | yes: small |
| 462 | the audio natives' two lost rules (pgr3_hand_audio_fx.h) | -0.03 | -0.10 (-0.22 to -0.03) | yes: small |
| 460 | six stride rules of the rule search (tools/prefetch_try.py, group 1) | -0.01 (-0.04 to +0.04) | +0.17 | no |
| 461 | four learned-order rules of it (group 2) | **+0.10** (+0.07 to +0.14) | +0.05 | no |
| 455 | the key search's prefetches again, at this clock | +0.03 | -0.78 (-0.86 to -0.62) | (1.49 at 1020 MHz) |

tools/prefetch_try.py is how a rule gets an A/B without a second build: a rule named in app/src/cpu/hot/prefetch_try.txt (and in
prefetch_ahead.txt, whose pass writes the statement) has its statement wrapped in `REX_PF_TRY(group, ...)`, which looks at the word's bit.

## The Music Volume setting (2026-12-15, the user: "the music volume setting does nothing ... even if you turn the music to 0")

**What the game does.** Its music (the front end's MP3, the radio's WMA) plays as XMP title playlists, and the only volume it ever gives
XMP is 0.0, once, as it takes the playback controller (`sub_82290038` -> `sub_82459D58` -> `sub_82459A48`, message 0x7000C; the
generated code has no other call). The Music Volume of Options > Sound > Basic Options goes into its sound engine (the engine's variable
"MusicVolume"; pause, fades and ducking come out of the graph as "MusicVolumeOut"), and the engine's update (`sub_823A05C0`, on the sound
thread, under its lock) calls `sub_82293598(f1 = the volume, r4 = set it even if unchanged)`: that keeps it at 0x82796F70 and, when it
changed, sets it times the float at 0x82796F68 on the music's voice (the object at 0x82796860, through `sub_82413DD8`), with the line
"setting music volume to %.2f"; with the byte at 0x82796F5B set it sets 0.0 there. On the console that voice plays the playlist. Here
the host's decoder plays it (rex/audio/wma_player.cpp) at `xmp_volume_override` (1.0: XMPSetVolume's 0.0 would mute it), so the voice's
volume reached nothing.

**The fix.** `app/src/cpu/pgr3_music_volume.cpp` hooks `sub_82293598`: the game's function runs as it stood, then the volume it means for
the voice becomes the host player's scale (`rex::audio::WmaPlayer::SetTitleScale`, new in the SDK: a gain beside the player's own, any
thread, a change spread over the 256-sample frame). Key `pgr3_music_volume` (true). The log has "[pgr3] the game's music volume: x" at
the first value and at each change of 0.05.

**What the game asks for.** PC, the menu's slider driven by an input script from 10 to 0 and back (out/pc_runs/music1): 0.25 at 10, then
0.16, 0.09, 0.04, 0 and up again: (slider / 20) squared. So the game's loudest music is a quarter of the decoder's full scale, a
quarter of what this port played until now (always 1.0).

**The level.** The user, told of that: "the games original balance is a bit quiet could you return the original since the volume slider
works now". `pgr3_music_volume_gain` (4.0) is a factor on the game's volume, the result held at 1.0: Music Volume 10 plays at full scale as
before, 5 at a quarter, 0 silent, and the pause and the fades keep their shape. 1.0 is the game's own balance.

**Other games.** The SDK half is the base's to take. PGR4 has the same engine's names in its image (MusicVolume, MenuMusicVolume,
UIMusicVolume, UIMusicVolumeOut, MusicVolumeOption) but not the "setting music volume" line: its setter has to be found from its own
XMPSetVolume call and those names.

On the PC build the front end's music restarts every five seconds ("0.0 s of audio decoded (Opus)" for PGR3_UI_music.mp3's stand-in):
seen in these runs, not looked into (the console plays it).

## 1.0.1: the base at 5adb06d02, trained again, PGO + LTO (2026-12-18, the user: "Sync up with the base and prepare instrumented builds for both PGR3 and PGR4 and make a final build for both bumped up by 0.0.1 with PGO+LTO", "make sure to turn off all logging besides crash logging for PGO+LTO build")

**The sync:** docs/ultimate-sync.md, "Ports 792 to 907". Two bugs of the base's port 906 found and fixed on the way (both sent to the
base): a PC build failed on `REX_R1`, and the vec3 load edit (idea 359) nested two of its scopes so a copy read the wrong address
(the guarded PC run: `sub_821F1FB0`'s copy wrote another float). The guarded run again with the fix (verify_1218b, 540 s, the Tokyo
script): 388 million calls compared, 0 differences.

**Shaders:** the synced XenosRecomp, GLSL passes (pwl_exact new) and uam (its kill switches) made the package and the variant
cache again on the fast PC: 1,698 variants from the card's recorded pipelines, 8.6 MB, none failed (out/con_base770/shaders_1218.bin).
The cache tag stays `uam110-sw8-bnx7`, so the player's cache of 12-15 still loads.

**Instrumented:** `-DBANJO_PGO=generate -DSASRT_HOT_IN_PLACE=ON -DSASRT_HOT_GUARD_FORMS=OFF`, no LTO (GCC instruments before its
inliner), on the fast PC (app/out/sw-pgo-gen1218; out/con_base770/gen1218.nro, 81.6 MB, symbols out/prof/gen1218.elf). In the
emulator it reached Tokyo's race and drew it as before.

**Trained** on the console as for 1.0.0, one Playtime street race in each of the five cities with the scripted driving
(tools/make_pgo_train_toml.py --city C --drive-s 600: out/con_base770/train1218_*.toml), CPU 1020 / GPU 460.8 / memory 1600 MHz.
In Tokyo the car finished the lap (the results at 700 s). The five streams (6.9 to 7.0 MB each) merged on the fast PC
(`tools/pgo_merge.py ... --all`): 499 .gcda files, summary runs = 5; the 1.0.0 profile is kept there as pgo-inplace_100. The
player's files were set aside and put back (the save as before, the five test logs removed).

**Release:** `-DBANJO_PGO=use -DBANJO_SWITCH_LTO=ON -DBANJO_SWITCH_LTO_JOBS=14 -DBANJO_RENUT_RELEASE_SHADERS=ON`, the four shaders the
game makes at run time built in (`tools/renut_release_shaders.py --keep tools/pgr3_nro_shaders.json`), version 1.0.1. Logging: the
built-in settings keep `log_level = "off"` and `log_file_writer = false`, with which the base writes no log, no deko3d.log and no
rex_profile.log, and keeps stderr in memory for a crash report: only logs/rex/rex_crash.log (and rex_assert.log) at a crash.

**MAKO and uam patch 19 (base ports 945 to 948; the user: "put in the MAKO and uam commits ... don't bother with retraining
since only a small part of the code not related to CPU will change"):** `tools/ult_port_sync.py` with 48d26006f and 667b7a7c6
(20 files clean, none in conflict; the Katamari defaults skipped), `tools/tests/mako_upscale_test.py`, MAKO's GPL-3.0-or-later
notice in THIRD_PARTY_NOTICES.md and dist/switch/README.txt. The game menu's Upscaling row gains MAKO
(`banjo_renut_upscale_filter` 6, its fast FP16 form on by default); the default stays bilinear (0). The PC uam rebuilt with patch
19 on the fast PC, then the release again with the same profile (pgo-inplace, no new training), no profile mismatch warnings.
Patch 19 changes only a shader that packs a texture result into halves: the variant cache of the player's recorded pipelines
with it on and off (`UAM_BANJO_FLAGS2=4`) is byte-identical (1,669 variants), so the player's cache and the installer's shader
files are unchanged by it.

**A stale shader build, found by the installer's test:** `tools_fast/p3_shaders_1218.bat` copied the new XenosRecomp.exe into
app/out/pc/xenos_recomp/build/XenosRecomp/ without its dxcompiler.dll and dxil.dll, so it loaded a DXC without SPIR-V
("SPIR-V CodeGen not available", every shader): no SPIR-V, and glsl_opt, the package and the NRO's four shaders were made from
the GLSL of 12-03 by the passes of 12-18. The page's GLSL against it: 100 the same, 209 different (1.0.0's test: 273 and 36).
With the two DLLs beside the exe (`p3_shaders_fix.bat`): 313 SPIR-V, and the page against the native GLSL 273 the same, 36
different (the 11 no-fall-through shaders among them, which the page does not rewrite, and DXC's version), as for 1.0.0. Two of
the NRO's four shaders (ps_2d09adad45f92e67, ps_75c2852f48c8a45f) differed: the release linked again with them
(`p3_rel_fix.bat`, 2 minutes): 56,889,530 bytes, out/con_base770/rel1218.nro (the stale one kept as rel1218_staleshaders.nro).
The out/sync1218 variant cache was made from the stale GLSL too (not used for anything shipped).

**The prediction for the installer:** the synced `tools/switch_shaders.ps1` leaves out/deko3d_shaders/shader_cache_deko3d.cpp
empty (the build's table is app/out/renut_switch/shader_cache_switch.cpp, made from the PC build's), so
`deko3d_variant_predict.py --table` on it predicted from no shaders ("0 pixel shaders drawn of 0", 1,516 pipelines). With
`--table` the build's shader_cache_switch.cpp (the same 313 entries as 1.0.0's table, every one equal) and the fresh GLSL:
12,279 pipelines from 9,908 sampled records, 97 of 207 pixel shaders drawn (out/release1218/predicted.txt; 1.0.0's 11,718).

**On the console** (CPU 1020 / GPU 460.8 / memory 1600 MHz, handheld, the player's own shader files, dynamic resolution off:
the 3D at 720 lines; the renderer's 10 s reports):
- The MAKO build with `banjo_renut_upscale_filter = 6` (relmako): menus 30 fps (the frame limiter the limit); the race's load stalled
  31 s on shader compiles; the race 11 to 25 fps by window, the GPU 40 to 81 ms a frame and the render thread 20 to 51 ms: the GPU the
  limit. MAKO's FP16 form 1.6 to 2.5 ms a frame, once a frame. No crash.
- The release linked again with the fresh shaders (relfix, `banjo_renut_upscale_filter` 0): menus 30 fps, the game thread waiting 740 to
  900 ms a second on the frame limiter; 63 variants the prebuild waited for in the front end (1 % lows down to 2 fps in those windows).
  The race's load: one frame of 29 s, 68 compiles a draw waited for (2.9 MB of GLSL, 14:24:35 to 14:25:04). The player's cache of
  12-15 lacks the variants of this build's keys; the run puts the cache copy back, so every test run compiles them again, a player
  once. The race (70 s of it): 13.7 to 14.3 fps, the GPU 70 to 73 ms a frame, the render thread 28 to 31 ms, the game thread waiting on
  Swap's frames-ahead limit about 100 ms a second: the GPU the limit; no compiles after its first seconds (8). No crash, only
  XMPGetInfo in the log. (An earlier note here had 17 to 27 fps for the race: those were the menus' 1 % lows.)
- The release with the 1.0.1 installer's own 99 % files (inst99: its deko3d_glsl.bin, deko3d_shaders.bin of 7,013 variants and
  pipeline_list.bin in place of the player's, everything renamed back after): front end 30 fps, 35 compiles waited for (2 by a
  draw, 33 by the prebuild); the race's load 37 compiles a draw waited for, the longest render-thread frame 1.6 s (29 s with the
  player's old cache); the race 22 to 28 fps (12.8 in the window right after the load), the GPU 36 to 44 ms a frame, the render
  thread 18 to 23 ms: the GPU the limit, no compiles. 118 uam compiles in all (180 with the old cache). The scripted route went
  another way this time (the wrong way into a tunnel by the end), so the races' frame rates are not a like-for-like comparison.
- **What the installer lacks:** all 37 of the race-load compiles were vertex shaders with the raw vertex inputs' words (1430 +
  location, pgr3_gpu_raw_vertex_inputs, 12-15). deko3d_variant_cache.py adds those only with `--raw-inputs LIST` (a list recorded
  by a build with the packed vertex elements), which the 1.0.1 make_release run did not pass: none of the installer's 6,721
  variants has them. The player's card list does not serve: it was recorded before the packed vertex elements (the tool gave
  layouts for 38 vertex shaders, and 1 of the 38 layouts the console asked for was among them: location 0 as format 3,
  R32G32B32_FLOAT, where 1.0.1 asks 13, R16G16B16A16_SSCALED). Not shipped. It needs lists recorded by 1.0.1 itself (one race in
  each city, the run's pipeline_list.bin kept before the player's is put back), then make_release.py with
  `--variant-arg=--raw-inputs --variant-arg=<those lists>`.
- **The fix, shipped (installer 9f61851):** five lists recorded by 1.0.1 itself, one driven street race a city
  (out/con_base770/lists101/<city>.bin, `train1218_<city>.toml`, no pipeline list at the start, the installer's 99 % files in
  place of the player's), then make_release.py with `--variant-arg=--raw-inputs` for each: layouts of 30 vertex shaders, 216 of
  the 1,731 variants at 95 % and 572 of the 6,743 at 99 %. Of inst99's 38 race-load compiles, 19 have their layout in the set (the
  rest are layouts the Playtime races never drew: the eight-car race's cars). Tokyo's list alone gave 18 of them.

