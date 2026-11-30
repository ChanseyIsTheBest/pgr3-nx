# Project Gotham Racing 3: the not-exact forms, with their censuses

The base's not-exact code-generation forms (docs/off-by-default.md sections 2, 4, 7 and 13), checked on PGR3. Each
census is a PC run of the plain PC build (`BLUR_FPCR_ONE_MODE` OFF there) with `banjo_diag_runtime_census = true`, the
"[census]" lines every 10 s. The rule: a form whose census counts 0 in every gameplay window is cleared; one that counts
has its sites looked at, and stays off until the user decides.

## The scene

| Run | What it played | Windows | Flush-mode switches a second | FPU-mode regions a second |
|---|---|---|---|---|
| census1 (2026-12-01 04:26-04:37, `tools/cg13_census.ps1 -Seconds 660`, the porting prompt's extra keys) | the logos, the intro, the front end, the garage, then a London street race (the accelerator held from 420 s, the sticks wandering from 520 s; lap 1 of 3 at the end) | 65 of 10 s | about 764,000 (each an `msr fpcr` on the console that the Switch build leaves out) | about 383,000 |

The run took the build at about a tenth of its normal speed (the census and verify keys), so the presses were spaced
20-30 s apart. One scene only: the other cities, the weather, night and Geometry Wars are not measured yet.

## The table

| Item | Switch | Census (census1, cumulative or per window) | Sites | Verdict | In the build |
|---|---|---|---|---|---|
| CG-13, one flush mode | `BLUR_FPCR_ONE_MODE` (ON in the base's Switch build) | 44 of 65 windows met denormals; at most 1,590 regions and 12,052 any-mode cold paths a second (of about 383,000 FPU-mode regions: 0.4 %) | 97.4 % at one scalar load, `sub_823A12E0` `lfs f1,12(r3)`: a virtual float getter (slots 74 and 84 of the vtable at `0x820E1348`; the game has no RTTI) returning a field that holds denormals; then vector forms (on: the Xenon's VMX flushes anyway) and a few scalar loads, stores and one `fmuls` (`sub_822FF518`) | **Not classified**: the top site's value is unknown (a field near zero, flushed to 0 by the Switch build). Left as the base ships it (ON on the Switch), **a decision for the user** with this evidence | ON (the base's Switch default) |
| #1 signalling NaNs at float copy stores | REX_NX_SNAN_PASS (BLUR_NEAR_EXACT) | 0 | none | Cleared | off (the cleared set's second NRO not built) |
| #2 NaNs into float-to-integer conversions | REX_NX_FCTI_NO_NAN (BLUR_NX_ONLY) | 23,510 | not listed | Not cleared | off |
| #17 divisions by zero, INT_MIN / -1 | REX_NX_DIV_NO_CHECK | 0 signed, 0 INT_MIN / -1, 0 unsigned | none | Cleared | off |
| #41 float compares with a NaN | REX_NX_FCMP_NO_UN | 29,579 | not listed | Not cleared | off |
| #42 vector max / min lanes that differ | REX_NX_VMINMAX_FAST (BLUR_NX_ONLY) | 2,311,724 of 296,053,371 lanes | not listed | Not cleared | off |
| #5 integer compares copying XER[SO] = 1 | REX_NX_XER_SO_ZERO | 0 | none | Cleared | off |
| fp_sign_ops (exact only without round-up / round-down) | `BANJO_GEN_FP_SIGN_OPS` (ON in the base) | FPSCR rounding mode written: to nearest 29.1 M, toward zero 94,036, **up or down 1,152,480** | | **Not exact for this game** | **OFF** (`app/CMakeLists.txt`'s default here, both builds) |
| h. the denormal flush of the float copies | REX_SSASR_PURE_FLUSH | denormal singles through float copies 174,929 | | Not cleared | off |
| g. relaxed floats | SSASR_RELAXED_FLOATS | single operations with an input that is not a single 232,944 of 1.098 G; the relaxed result 1 ulp or less apart 57,358, more than 1 ulp 0, NaN / infinite differences 0 | | a picture change: the user's decision | off |

The related exact items (cumulative, census1): #3 FPSCR writes 30.3 M (2.49 M changing the mode, 1.25 M to a mode other
than nearest), #4 FPSCR reads 30.3 M; #32 33 words written by guest compare-and-swaps, 22 by one thread only (1.11 M of
1.62 M); #38 card marks of the generated tree 31.1 G. The verify lines: generated-code self-checks 0 differences (1.91 G
loads folded to constants), the r1 mirror 0 differences after 4.32 G calls, stack forwards 0 differences (46.2 M).

## The threading keys (step 7 k)

| Key | Census (a second on average) | Threshold | Verdict |
|---|---|---|---|
| kernel_handle_lookup_striped | handle lookups 259,671 (36 found the lock taken) | about 10,000 or any found taken | **census fine**; on once a check run with it is clean (PC, then Ryujinx): not run yet |
| kernel_critsec_direct_futex | critical-section waits 46 | about 100 | below: off |
| thread_mutant_acquire_fast | mutant waits 36 | about 1,000 | below: off |
| thread_event_pulse_exact | PulseEvent 0, SignalObjectAndWait on an event 0 | both above 0 | off |

## The four log-decided keys (step 5)

| Key | The port's log (census1, gameplay windows) | Setting |
|---|---|---|
| ultimate_renut_replay_inherit_same | the line never prints: PGR3 records no D3D command buffers (BeginCommandBuffer is not linked in this XDK), 0 of 0 | false (app/pgr3_switch_defaults.toml) |
| sasrt_gpu_skip_inert_draws | 1,902-3,606 a window in the race | true (the base's) |
| banjo_renut_tags_check | no "changed without a mark" line (no command-buffer recording) | 256 |
| banjo_renut_stream_redeem | its line printed 16 times | true (the base's) |

`switch_perf_count_calls` is false in the player's toml (dist/switch/pgr3-nx/renut_play.toml).

## Not measured yet

The stale-read and memo censuses (step 7 d), the guard races (c, f, g, i), the merged loads verify (l), the loose
barriers' self-loop check on the Switch ELF (e), the cc entry / exit censuses' follow-ups (both clean: docs/pgr3-notes.md).
