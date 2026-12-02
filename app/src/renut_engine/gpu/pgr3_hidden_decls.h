/**
 * @file    gpu/pgr3_hidden_decls.h
 * @brief   pgr3-nx (2026-12-03, CMake PGR3_RENUT_HIDDEN_DECLS, off): included first (-include) by the render thread's
 *          renderer files when the option is on. Every declaration after it is hidden, so PIE code reaches a global that
 *          another file defines PC-relatively (adrp, add) instead of through the GOT (adrp, a load of its address from
 *          the 47 KB .got, then the load itself: 74 such loads in FastDrawLocked, 55 of PushFloatConstants' 103 adrps).
 *          The NRO is one statically linked executable: every symbol it references is its own, and the linker gives a
 *          symbol the most restrictive visibility of its references. (-fno-pie, the other way, cannot link: its tables of
 *          pointers land in read-only data that needs relocating.) The standard library's own default-visibility
 *          pragmas still apply inside its namespaces. No weak declaration is in these files' headers (a hidden undefined
 *          weak symbol cannot be addressed PC-relatively).
 */
#pragma GCC visibility push(hidden)
