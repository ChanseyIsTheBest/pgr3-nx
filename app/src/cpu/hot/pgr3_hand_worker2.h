// pgr3-nx (2026-12-02, the user: "write a whole bunch of hand natives"): hand-written natives of the worker threads, batch 2 (8225FA20, 8225F8A8, 8225E2B8, 8225E058, 82263078, 822797B0, 82278588, 823A2B10, 8238B378, 823B5C68).
// The rules: pgr3_hand_common.h. Included inside `namespace banjo::hand` at the end of banjo_hand_natives.h; no
// #include lines. hand.txt lines: the draft file of the same name (.draft.txt), merged by hand.
//
// Tried and taken out (2026-12-02, console runs con44 / con46): PREFETCH natives of the animation samplers
// sub_8225FA20 / sub_8225F8A8 (each track's last key remembered in a host table, the copy's binary-search probe path
// for it loaded at once and checked, the key data prefetched; the copy then ran). sub_8226E568's copy went from 50.6 %
// to 65.9 % of the worker's samples: the native's own first key load took the miss the copy's search had (54 samples),
// the table and the check added about 20, the copy's search and data loads still missed (25 + 20), and the call sites
// moved 22 vector registers through the context each call (a member with a native loses the by-reference form).
// docs/pgr3-natives-worker-main.md, batch 2.
#pragma once
