/**
 * @file    render/hot_epochs.h
 * @brief   pgr3-nx (2026-12-03, #179): the render thread's per-draw epoch counters on one aligned pair of lines. Every
 *          fast draw reads most of them (the surface and framebuffer epochs, the texture frame and epochs, the layout
 *          epoch, the write sequence, the binding generation, the export generation, the kick interval's serial); as
 *          ten globals of four files they sat on about six lines. The old names stay: constexpr references to the
 *          fields, which every use reaches directly. Initial values as their definitions had them.
 */
#pragma once

#include <cstdint>

namespace renut::gpu {

struct alignas(64) HotEpochs {
  // Line 0: what the fast path reads at every draw.
  uint64_t surface_epoch = 1;      // surfaces.h SurfaceEpochLocked
  uint64_t framebuffer_epoch = 1;  // surfaces.h FramebufferEpochLocked
  uint64_t texture_frame = 1;      // textures.h TextureFrameLocked
  uint64_t texture_epoch = 1;      // textures.h
  uint64_t layout_epoch = 1;       // textures.h
  uint64_t depth_epoch = 1;        // textures.h
  uint64_t surface_write_seq = 0;  // surfaces.h
  uint64_t export_generation = 1;  // render/draw.cpp
  // Line 1: the geometry proofs' interval and the texture slots' binding generation.
  uint64_t flush_serial = 0;       // render/draw.cpp
  uint64_t texture_bind_gen = 1;   // textures.h
};
extern HotEpochs g_hot_epochs;  // render/surfaces.cpp

inline constexpr uint64_t &g_surface_epoch = g_hot_epochs.surface_epoch;
inline constexpr uint64_t &g_framebuffer_epoch = g_hot_epochs.framebuffer_epoch;
inline constexpr uint64_t &g_texture_frame = g_hot_epochs.texture_frame;
inline constexpr uint64_t &g_texture_epoch = g_hot_epochs.texture_epoch;
inline constexpr uint64_t &g_layout_epoch = g_hot_epochs.layout_epoch;
inline constexpr uint64_t &g_depth_epoch = g_hot_epochs.depth_epoch;
inline constexpr uint64_t &g_surface_write_seq = g_hot_epochs.surface_write_seq;
inline constexpr uint64_t &g_export_generation = g_hot_epochs.export_generation;
inline constexpr uint64_t &g_flush_serial = g_hot_epochs.flush_serial;
inline constexpr uint64_t &g_texture_bind_gen = g_hot_epochs.texture_bind_gen;

}  // namespace renut::gpu
