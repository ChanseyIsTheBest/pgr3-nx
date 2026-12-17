/**
 * @file    gpu/d3d/hooks/state.cpp
 * @brief   N&B's D3D state calls, hooked with the native ports (d3d_native.h).
 *
 * The render and sampler state setters are the ones N&B's state tables name
 * (D3D::InitializeApiState puts them into every device's dispatch table,
 * which the game's inline SetRenderState / SetSamplerState call through).
 * The rest are D3DDevice_Set* and the CDevice internals that write the ring.
 */
#include "pgr3_title.h"  // pgr3-nx gw: the running executable
#include "renut_engine/gpu/ssasr_host50.h"  // ssasr-nx (2026-11-26, batch 4)
#include <rex/latched_switch.h>  // port 459
#include <cstring>

#include <rex/hook.h>

#include "renut_engine/gpu/banjo_renut_select.h"
#include <rex/types.h>

#include "renut_engine/gpu/d3d/d3d_native.h"
#include "renut_engine/gpu/guest/guest_memory.h"
#include "renut_engine/gpu/banjo_renut_tuning.h"  // blur-nx (2026-11-10, port 76; its key 213): OcclusionQueriesOn
#include "renut_engine/gpu/log.h"
#include "renut_engine/gpu/render/surfaces.h"  // blur-nx (2026-11-10, port 76; its key 215): NoteSurfaceHeader
#include "renut_engine/gpu/backend/queued.h"  // dmc_devil-nx: FlushDeferredVertices (D3DDevice_EndIndexedVertices_hook)
// Port 395 (Gears-NX): real occlusion queries (renut_occlusion_real)
#include "renut_engine/gpu/backend/backend.h"
#include "renut_engine/gpu/banjo_renut_record.h"  // record::ReportCounter
#include "renut_engine/gpu/backend/render_thread.h"
#include "renut_engine/gpu/backend/video.h"
#include "renut_engine/gpu/guest/command_buffers.h"
#include <atomic>
#include <memory>
#include <mutex>
#include <unordered_map>
#include <plume_render_interface.h>
#if defined(PLUME_DEKO3D)
#include <plume_deko3d.h>
#endif
#include <algorithm>
#include <bit>
#include <chrono>

#include <rex/cvar.h>
#include "renut_engine/gpu/occlusion_count_rule.h"  // port 550 (tested)

// katamari-nx (2026-11-24, the collection screen's columns 2 and 4): the game's viewport and scissor calls as given,
// and what the device holds after each, for a short window.
REXCVAR_DEFINE_INT32(katamari_diag_viewport_log_s, 0, "Katamari/Debug",
                     "Diagnostic: this many seconds after the first SetViewport, log the next "
                     "katamari_diag_viewport_log_count SetViewport / SetScissorRect calls with their arguments and the "
                     "device's viewport and window scissor after each ([vplog]; 0 = off)");
REXCVAR_DEFINE_INT32(katamari_diag_viewport_log_count, 400, "Katamari/Debug",
                     "Diagnostic: how many calls katamari_diag_viewport_log_s logs");
// dmc_devil-nx (527367bb, its D3DDevice_EndVertices_hook; BUGLOG DMC-02): see D3DDevice_EndIndexedVertices_hook.
REXCVAR_DEFINE_BOOL(dmc_end_vertices_flush, true, "Banjo/Enhancements",
                    "dmc_devil-nx: the end of a Begin*Vertices draw (EndIndexedVertices, or XDK 21119's called "
                    "EndVertices, where a port binds the same body) queues the device's deferred draw at once, with "
                    "its vertices and indices as the game has written them, as an ordinary draw is queued at its call "
                    "(on the 360 the inline data is complete in the ring at End). Exact: the device's next hook "
                    "copied the same bytes. "
                    "Inert until a port binds the hook. false: the ring pointer restored only, as before")
    .lifecycle(rex::cvar::Lifecycle::kInitOnly);

using namespace renut::gpu;

namespace {

// Whether this call is in katamari_diag_viewport_log_s's window (game thread only): from that second for 15 s, calls
// that pass 'wanted' (the full-screen ones are thousands a frame), at most katamari_diag_viewport_log_count.
bool ViewportLogOn(bool wanted = true) {
  static const int32_t at = REXCVAR_GET(katamari_diag_viewport_log_s);
  if (at <= 0) [[likely]]
    return false;
  static const auto start = std::chrono::steady_clock::now();
  static int32_t left = REXCVAR_GET(katamari_diag_viewport_log_count);
  const auto since = std::chrono::steady_clock::now() - start;
  if (!wanted || left <= 0 || since < std::chrono::seconds(at) || since > std::chrono::seconds(at + 15))
    return false;
  --left;
  return true;
}

void ViewportLogAfter(const char *what, u32 device) {
  const native::Device d = native::DeviceAt(device);
  if (!d)
    return;
  const auto f = [&](u32 o) { return std::bit_cast<float>(d.W(o)); };
  const u32 tl = d.W(native::off::WindowScissorTL), br = d.W(native::off::WindowScissorBR);
  RGPU_INFO("[vplog]   after {}: viewport {} {} {} {} | scissor rect {} {} {} {} test {} | window {},{} - {},{} | "
            "vport x {} + {} y {} + {}",
            what, f(0x3160), f(0x3164), f(0x3168), f(0x316C), i32(d.W(0x317C)), i32(d.W(0x3180)), i32(d.W(0x3184)),
            i32(d.W(0x3188)), d.W(0x2E48), tl & 0x7FFF, (tl >> 16) & 0x7FFF, br & 0x7FFF, (br >> 16) & 0x7FFF,
            f(0x2908), f(0x290C), f(0x2910), f(0x2914));
}

template <u32 State>
void SetRenderStateHook(u32 device, u32 value) {
  // ssasr-nx (2026-11-26, batch 4 #11): the state's function at compile time; pgr4-nx (A/B 610): the item from the
  // setter line
  const native::SetterHot &h = native::g_setter_hot;
  if (h.on ? h.fixed_states : ::ssasr::host50::On(11)) {
    native::SetRenderStateFixed<State>(native::DeviceAt(device), value);
    return;
  }
  native::SetRenderState(native::DeviceAt(device), State, value);
}

template <u32 State>
void SetSamplerStateHook(u32 device, u32 sampler, u32 value) {
  const native::SetterHot &h = native::g_setter_hot;  // pgr4-nx (A/B 610)
  if (h.on ? h.fixed_samplers : ::ssasr::host50::On(10)) {  // ssasr-nx (2026-11-26, batch 4 #10)
    native::SetSamplerStateFixed<State>(native::DeviceAt(device), sampler, value);
    return;
  }
  native::SetSamplerState(native::DeviceAt(device), sampler, State, value);
}

template <u32 State>
u32 GetRenderStateHook(u32 device) {
  return native::GetRenderState(native::DeviceAt(device), State);
}

template <u32 State>
u32 GetSamplerStateHook(u32 device, u32 sampler) {
  return native::GetSamplerState(native::DeviceAt(device), sampler, State);
}

// The device's AddRef of a resource it hands out (D3DResource_AddRef,
// resource.cpp).
u32 AddRefResource(u32 resource) {
  return native::AddRefResource(resource);
}

// rr6-nx (2026-11-02): XDK 2.0.2135's setters take the game's own objects and keep a binding on them (hooks/resource.cpp, "XDK
// 2.0.2135's own objects"). Renut's state code sees the object's shadow. What each slot holds as the game knows it is kept
// here: one title device in this game (1 CreateDevice call site).
constexpr u32 kRr6Samplers = 26, kRr6Streams = 16, kRr6Targets = 4;
u32 g_rr6_textures[kRr6Samplers] = {}, g_rr6_streams[kRr6Streams] = {}, g_rr6_targets[kRr6Targets] = {};
u32 g_rr6_depth = 0, g_rr6_indices = 0, g_rr6_declaration = 0;

// Binds the new and returns the old, for the caller to unbind after the native setter: that setter fences what it replaces
// (TagResourceFence), and an old object unbound first may be gone by then, its fence landing in the record heap's free list.
inline u32 Rr6Rebind(u32 &slot, u32 value) {
  if (slot == value)
    return 0;
  native::Rr6Bind(value);
  const u32 old = slot;
  slot = value;
  return old;
}

void Rr6SetTexture(u32 device, u32 sampler, u32 texture) {
  const u32 old = sampler < kRr6Samplers ? Rr6Rebind(g_rr6_textures[sampler], texture) : 0;
  native::SetTexture(native::DeviceAt(device), sampler, native::Rr6TextureShadow(texture));
  native::Rr6Unbind(old);
}
void Rr6SetRenderTarget(u32 device, u32 index, u32 surface) {
  const u32 shadow = native::Rr6SurfaceShadow(surface);
  const u32 old = index < kRr6Targets ? Rr6Rebind(g_rr6_targets[index], surface) : 0;
  native::SetRenderTarget(native::DeviceAt(device), index, shadow);
  native::Rr6Unbind(old);
}
void Rr6SetDepthStencil(u32 device, u32 surface) {
  const u32 shadow = native::Rr6SurfaceShadow(surface);
  const u32 old = Rr6Rebind(g_rr6_depth, surface);
  native::SetDepthStencilSurface(native::DeviceAt(device), shadow);
  native::Rr6Unbind(old);
}
void Pgr3SetBlendState_hook(u32 device, u32 index, u32 state) {  // pgr3-nx gw: native::SetBlendState
  native::SetBlendState(native::DeviceAt(device), index, state);
}
u32 Rr6GetRenderTarget(u32 device, u32 index) {
  const native::Device d = native::DeviceAt(device);
  const u32 shadow = d && index < 4 ? d.W(native::off::RenderTargets + index * 4) : 0;
  const u32 surface = shadow ? native::Rr6SurfaceGuest(shadow) : 0;
  if (surface)
    native::Rr6AddRefAny(surface);
  return surface;
}
u32 Rr6GetDepthStencil(u32 device) {
  const native::Device d = native::DeviceAt(device);
  const u32 shadow = d ? d.W(native::off::DepthStencil) : 0;
  const u32 surface = shadow ? native::Rr6SurfaceGuest(shadow) : 0;
  if (surface)
    native::Rr6AddRefAny(surface);
  return surface;
}
void Rr6SetStreamSource(u32 device, u32 stream, u32 vertex_buffer, u32 offset, u32 stride) {
  const u32 old = stream < kRr6Streams ? Rr6Rebind(g_rr6_streams[stream], vertex_buffer) : 0;
  native::SetStreamSource(native::DeviceAt(device), stream, vertex_buffer, offset, stride);
  native::Rr6Unbind(old);
}
void Rr6SetIndices(u32 device, u32 index_buffer) {
  const u32 old = Rr6Rebind(g_rr6_indices, index_buffer);
  native::SetIndices(native::DeviceAt(device), index_buffer);
  native::Rr6Unbind(old);
}
void Rr6SetVertexDeclaration(u32 device, u32 declaration) {
  const u32 old = Rr6Rebind(g_rr6_declaration, declaration);
  native::SetVertexDeclaration(native::DeviceAt(device), declaration);
  native::Rr6Unbind(old);
}

// XDK 2135's render state 57 (between ColorWriteEnable3 and TessellationMode), which N&B's order does not have: its setter
// stores the value in four device words where Renut's device has its own fields, so it is kept here (zuma-nx's).
u32 g_rr6_render_state57 = 0;
void Rr6SetRenderState57(u32 /*device*/, u32 value) {
  g_rr6_render_state57 = value;
}
u32 Rr6GetRenderState57(u32 /*device*/) {
  return g_rr6_render_state57;
}

// D3DSurface *GetRenderTarget(D3DDevice*, DWORD Index) [0x82636ED0]
u32 D3DDevice_GetRenderTarget_hook(u32 device, u32 index) {
  const native::Device d = native::DeviceAt(device);
  const u32 surface = d && index < 4 ? d.W(native::off::RenderTargets + index * 4) : 0;
  if (surface)
    AddRefResource(surface);
  return surface;
}

// D3DSurface *GetDepthStencilSurface(D3DDevice*) [0x82636F10]
u32 D3DDevice_GetDepthStencilSurface_hook(u32 device) {
  const native::Device d = native::DeviceAt(device);
  const u32 surface = d ? d.W(native::off::DepthStencil) : 0;
  if (surface)
    AddRefResource(surface);
  return surface;
}

// D3DVertexBuffer *GetStreamSource(D3DDevice*, UINT StreamNumber,
//     UINT *pOffsetInBytes, UINT *pStride) [0x82636E40]: the offset is the
// stream's fetch constant address less the buffer's.
u32 D3DDevice_GetStreamSource_hook(u32 device, u32 stream, mapped_u32 offset, mapped_u32 stride) {
  const native::Device d = native::DeviceAt(device);
  if (!d || stream >= 16)
    return 0;
  const u32 buffer = d.W(native::off::StreamSources + stream * 4);
  u32 bytes = 0;
  if (buffer) {
    const u32 fetch = d.W(native::off::TextureFetch + (95 - stream) * 8);
    bytes = fetch - native::GpuAddress(GuestPtr<const be_u32>(buffer)[3]);  // pgr3-nx: XDK 2099, +0x0C
    AddRefResource(buffer);
  }
  if (offset)
    *offset = bytes;
  if (stride)
    *stride = u32(d.B(native::off::StreamStrides + stream)) << 2;
  return buffer;
}

// void D3DDevice_GetViewport(D3DDevice*, D3DVIEWPORT9*) [0x82244B18]
void D3DDevice_GetViewport_hook(u32 device, mapped_u32 viewport) {
  const native::Device d = native::DeviceAt(device);
  if (!d || !viewport)
    return;
  for (u32 i = 0; i < 4; ++i)  // fctidz, the low word
    viewport[i] = u32(native::TruncateToI64(d.F(d3d::kDeviceOffsetViewport + i * 4)));  // dmc_devil-nx: d3d.h's (katamari-nx: 0x3170->0x3160)
  viewport[4] = d.W(d3d::kDeviceOffsetViewport + 16);  // min z, 0x3170 (katamari-nx: 0x3180->0x3170)
  viewport[5] = d.W(d3d::kDeviceOffsetViewport + 20);  // max z, 0x3174 (katamari-nx: 0x3184->0x3174)
}

// void D3DDevice_SetClipPlane(D3DDevice*, DWORD Index, const float *pPlane) [0x826370E8]
void D3DDevice_SetClipPlane_hook(u32 device, u32 index, mapped_u32 plane) {
  native::Device d = native::DeviceAt(device);
  if (!d || !plane || index >= 6)
    return;
  for (u32 i = 0; i < 4; ++i)
    d.SetW(0x2820 + index * 16 + i * 4, plane[i]);
  d.Dirty(4, u64(1) << (54 - index));
}

// void D3DDevice_SetVertexFetchConstant(D3DDevice*, UINT VertexFetchRegister,
//     D3DVertexBuffer*, UINT Offset) [0x82637138]: a vertex fetch slot of the
// 3 in a fetch constant, made a vertex fetch constant first.
void D3DDevice_SetVertexFetchConstant_hook(u32 device, u32 reg, u32 vertex_buffer, u32 offset) {
  native::Device d = native::DeviceAt(device);
  const auto *vb = vertex_buffer ? GuestPtr<const be_u32>(vertex_buffer) : nullptr;
  if (!d || !vb || reg > 0x5F)
    return;
  const u32 slot = (0x5F - reg) / 3;
  const u32 part = (0x5F - reg) - slot * 3;
  const u32 constant = native::off::TextureFetch + slot * 24;
  const u32 type = d.W(constant) & 3;
  if (type == 0 || type == 2)
    std::memset(d.bytes + constant, 0, 24);
  d.TouchRange(constant, 24);  // banjo-nx (2026-10-26, banjo_renut_tags)
  d.SetW(constant, native::Insert(d.W(constant), 1, 0, 2));
  d.Dirty(3, u64(1) << (31 - slot));
  // pgr3-nx: XDK 2099's vertex buffer has its fetch constant at +0x0C (words 3 and 4; d3d.h VertexBuffer)
  d.SetW(constant + part * 8, native::GpuAddress(u32(vb[3]) + offset));
  d.SetW(constant + part * 8 + 4, native::Insert(u32(vb[4]) - offset, 1, 28, 2));
}

// The boolean and integer shader constants (D3DDevice_Set{Vertex,Pixel}
// ShaderConstant{B,I}): bits from 0x2780 (vertex) / 0x2790 (pixel), a word
// of x, y, z bytes each from 0x27A0 / 0x27E0.
void SetShaderConstantsB(u32 device, u32 base, u32 start, mapped_u32 data, u32 count) {
  native::Device d = native::DeviceAt(device);
  if (!d || !data)
    return;
  // pgr4-nx (2026-12-10, the main game thread's host code): each word's bits gathered and set once (SetW's
  // compare-on-set and mark once a word, not once a bool). The same words, the same marks.
  for (u32 i = 0; i < count;) {
    const u32 first = start & 31;
    const u32 n = std::min<u32>(32 - first, count - i);
    u32 mask = 0, bits = 0;
    for (u32 k = 0; k < n; ++k) {
      mask |= 1u << (first + k);
      bits |= (u32(data[i + k]) & 1) << (first + k);
    }
    const u32 word = base + (start >> 5) * 4;
    d.SetW(word, (d.W(word) & ~mask) | bits);
    i += n;
    start += n;
  }
  d.Dirty(4, u64(1) << 56);
}

void SetShaderConstantsI(u32 device, u32 base, u32 start, mapped_u32 data, u32 count) {
  native::Device d = native::DeviceAt(device);
  if (!d || !data)
    return;
  for (u32 i = 0; i < count; ++i) {
    const u32 x = u32(data[i * 4]) & 0xFF, y = u32(data[i * 4 + 1]) & 0xFF;
    const u32 z = u32(data[i * 4 + 2]) & 0xFF;
    d.SetW(base + (start + i) * 4, (z << 16) | (y << 8) | x);
  }
  d.Dirty(4, u64(1) << 56);
}

// void D3DDevice_SetVertexShaderConstantB(D3DDevice*, UINT StartRegister,
//     const BOOL*, UINT BoolCount) [0x821F0B40], and the others alike.
void D3DDevice_SetVertexShaderConstantB_hook(u32 device, u32 start, mapped_u32 data, u32 count) {
  SetShaderConstantsB(device, 0x2780, start, data, count);
}
void D3DDevice_SetPixelShaderConstantB_hook(u32 device, u32 start, mapped_u32 data, u32 count) {
  SetShaderConstantsB(device, 0x2790, start, data, count);
}
void D3DDevice_SetVertexShaderConstantI_hook(u32 device, u32 start, mapped_u32 data, u32 count) {
  SetShaderConstantsI(device, 0x27A0, start, data, count);
}
void D3DDevice_SetPixelShaderConstantI_hook(u32 device, u32 start, mapped_u32 data, u32 count) {
  SetShaderConstantsI(device, 0x27E0, start, data, count);
}

// void D3DDevice_EndIndexedVertices(D3DDevice*) [0x8263ED90]: the inline end
// of BeginIndexedVertices, back to the ring pointer it saved.
// dmc_devil-nx (527367bb): XDK 21119 ends both Begin*Vertices forms with a called D3DDevice_EndVertices (DmC's
// sub_8253A390, "D3DDevice_EndVertices / EndIndexedVertices"); a port at such an XDK binds this body there:
//   BANJO_RENUT_HOOK(sub_<its address>, D3DDevice_EndIndexedVertices_hook);
// The saved ring pointer is d3d.h's kDeviceOffsetVerticesRingEnd (0x3474 here, the literal before), the one
// BeginVertices / BeginIndexedVertices store, so a port's remap of d3d.h moves both.
void D3DDevice_EndIndexedVertices_hook(u32 device) {
  native::Device d = native::DeviceAt(device);
  if (d)
    d.SetW(native::off::Ring, d.W(d3d::kDeviceOffsetVerticesRingEnd));  // katamari-nx: 0x3484->0x3474
  // dmc_devil-nx (dmc_end_vertices_flush): the draw's data is complete here; queued now rather than at the device's
  // next hook (the same bytes: the game writes a Begin*Vertices draw's data only between Begin and End).
  static std::atomic<int8_t> flush_latch{0};  // port 459: latched without a guard
  const bool flush = ::rex::LatchedFlag(flush_latch, [&] { return bool(REXCVAR_GET(dmc_end_vertices_flush)); });
  if (flush && d)
    FlushDeferredVertices(device);
}

// void D3DDevice_SetTexture(D3DDevice*, DWORD Sampler, D3DBaseTexture*,
//     UINT64 PendingMask3) [0x821FE558]; the mask is the sampler's fetch
// constant bit, which the port derives from Sampler.
void D3DDevice_SetTexture_hook(u32 device, u32 sampler, u32 texture) {
  namespace h50 = ::ssasr::host50;
  if (h50::CensusOn()) [[unlikely]] {  // ssasr-nx (2026-11-26, batch 4 #50, #8): its time, and whether it changed anything
    const native::Device d = native::DeviceAt(device);
    const uint64_t before = d ? native::g_touch[d.slot].chunks : 0;
    if (d)
      native::g_touch[d.slot].chunks = 0;
    const uint64_t t0 = h50::Ticks();
    native::SetTexture(d, sampler, texture);
    h50::Add(h50::kTextureTicks, h50::Ticks() - t0);
    h50::Add(h50::kTextureCalls);
    if (d) {
      if (!native::g_touch[d.slot].chunks)
        h50::Add(h50::kTextureSame);
      native::g_touch[d.slot].chunks |= before;
    }
    return;
  }
  native::SetTexture(native::DeviceAt(device), sampler, texture);
}

// void D3DDevice_SetStreamSource(D3DDevice*, UINT StreamNumber, D3DVertexBuffer*,
//     UINT OffsetInBytes, UINT Stride, UINT64 PendingMask3) [0x821F9438]
void D3DDevice_SetStreamSource_hook(u32 device, u32 stream, u32 vertex_buffer, u32 offset,
                                    u32 stride) {
  namespace h50 = ::ssasr::host50;
  if (h50::CensusOn()) [[unlikely]] {  // ssasr-nx (2026-11-26, batch 4 #50, #12)
    const native::Device d = native::DeviceAt(device);
    const uint64_t before = d ? native::g_touch[d.slot].chunks : 0;
    if (d)
      native::g_touch[d.slot].chunks = 0;
    const uint64_t t0 = h50::Ticks();
    native::SetStreamSource(d, stream, vertex_buffer, offset, stride);
    h50::Add(h50::kStreamTicks, h50::Ticks() - t0);
    h50::Add(h50::kStreamCalls);
    if (d) {
      if (!native::g_touch[d.slot].chunks)
        h50::Add(h50::kStreamSame);
      native::g_touch[d.slot].chunks |= before;
    }
    return;
  }
  native::SetStreamSource(native::DeviceAt(device), stream, vertex_buffer, offset, stride);
}

// void D3DDevice_SetIndices(D3DDevice*, D3DIndexBuffer*) [0x821DE438]
void D3DDevice_SetIndices_hook(u32 device, u32 index_buffer) {
  native::SetIndices(native::DeviceAt(device), index_buffer);
}

// void D3DDevice_SetVertexDeclaration(D3DDevice*, D3DVertexDeclaration*) [0x821D5060]
void D3DDevice_SetVertexDeclaration_hook(u32 device, u32 declaration) {
  native::SetVertexDeclaration(native::DeviceAt(device), declaration);
}

// void D3DDevice_SetViewport(D3DDevice*, const D3DVIEWPORT9*) [0x821F2090]
void D3DDevice_SetViewport_hook(u32 device, u32 viewport) {
  static std::atomic<int8_t> vplog_latch{0};  // port 459: latched without a guard
  const bool vplog = ::rex::LatchedFlag(vplog_latch, [&] { return bool(REXCVAR_GET(katamari_diag_viewport_log_s) > 0); });
  const auto *v = vplog ? GuestPtr<const be_u32>(viewport) : nullptr;
  if (v && ViewportLogOn(u32(v[2]) <= 300 || u32(v[3]) <= 300)) [[unlikely]] {
      RGPU_INFO("[vplog] SetViewport(struct {:08X}): {} {} {} {} z {} {}", viewport, u32(v[0]), u32(v[1]), u32(v[2]),
                u32(v[3]), std::bit_cast<float>(u32(v[4])), std::bit_cast<float>(u32(v[5])));
    native::SetViewport(native::DeviceAt(device), viewport);
    ViewportLogAfter("SetViewport", device);
    return;
  }
  native::SetViewport(native::DeviceAt(device), viewport);
}

// void D3D::SetViewport(D3DDevice*, float X, float Y, float Width, float Height,
//     float MinZ, float MaxZ) [0x821F2110]
void D3D_SetViewport_hook(u32 device, float x, float y, float width, float height, float min_z,
                          float max_z) {
  static std::atomic<int8_t> vplog_latch{0};  // port 459: latched without a guard
  const bool vplog = ::rex::LatchedFlag(vplog_latch, [&] { return bool(REXCVAR_GET(katamari_diag_viewport_log_s) > 0); });
  if (vplog && ViewportLogOn(width <= 300.0f || height <= 300.0f)) [[unlikely]] {
    RGPU_INFO("[vplog] D3D::SetViewport(floats): {} {} {} {} z {} {}", x, y, width, height, min_z, max_z);
    native::SetViewport(native::DeviceAt(device), x, y, width, height, min_z, max_z);
    ViewportLogAfter("D3D::SetViewport", device);
    return;
  }
  native::SetViewport(native::DeviceAt(device), x, y, width, height, min_z, max_z);
}

// void D3DDevice_SetScissorRect(D3DDevice*, const RECT*) [0x821F2368]
void D3DDevice_SetScissorRect_hook(u32 device, mapped_u32 rect) {
  if (!rect)
    return;
  static std::atomic<int8_t> vplog_latch{0};  // port 459: latched without a guard
  const bool vplog = ::rex::LatchedFlag(vplog_latch, [&] { return bool(REXCVAR_GET(katamari_diag_viewport_log_s) > 0); });
  const bool log = vplog && ViewportLogOn(!(u32(rect[0]) == 0 && u32(rect[1]) == 0 &&
                                            ((u32(rect[2]) == 65535 && u32(rect[3]) == 65535) ||
                                             (u32(rect[2]) == 1280 && u32(rect[3]) == 720))));
  if (log) [[unlikely]]
    RGPU_INFO("[vplog] SetScissorRect: {} {} {} {}", i32(u32(rect[0])), i32(u32(rect[1])), i32(u32(rect[2])),
              i32(u32(rect[3])));
  native::SetScissorRect(native::DeviceAt(device), i32(u32(rect[0])), i32(u32(rect[1])),
                         i32(u32(rect[2])), i32(u32(rect[3])));
  if (log) [[unlikely]]
    ViewportLogAfter("SetScissorRect", device);
}

// void D3D::SetSurfaceClip(CDevice*, int, int, int, int) [0x821F2460]: the
// window scissor and per-tile clip packets, nothing else.
void D3D_SetSurfaceClip_hook(u32 /*device*/, u32, u32, u32, u32) {}

// void D3DDevice_SetRenderTarget(D3DDevice*, DWORD Index, D3DSurface*) [0x82248BD0]
void D3DDevice_SetRenderTarget_hook(u32 device, u32 index, u32 surface) {
  NoteSurfaceHeader(surface);  // blur-nx (2026-11-10, port 76; its key 215: blur_renut_stack_surface_headers)
  native::SetRenderTarget(native::DeviceAt(device), index, surface);
}

// void D3DDevice_SetDepthStencilSurface(D3DDevice*, D3DSurface*) [0x82248FB0]
void D3DDevice_SetDepthStencilSurface_hook(u32 device, u32 surface) {
  NoteSurfaceHeader(surface);  // blur-nx (2026-11-10, port 76; its key 215: blur_renut_stack_surface_headers)
  native::SetDepthStencilSurface(native::DeviceAt(device), surface);
}

// void D3D::SetSurfaceInfo(CDevice*, D3DSurface*) [0x82248F20]
void D3D_SetSurfaceInfo_hook(u32 device, u32 surface) {
  native::SetSurfaceInfo(native::DeviceAt(device), surface);
}

// void D3DDevice_SetPredication(D3DDevice*, DWORD PredicationMask) [0x821F9A48]
void D3DDevice_SetPredication_hook(u32 device, u32 mask) {
  native::SetPredication(native::DeviceAt(device), mask);
}

// void D3DDevice_SetCommandBufferPredication(D3DDevice*, DWORD TilePredication,
//     DWORD RunPredication) [0x826411C0]
void D3DDevice_SetCommandBufferPredication_hook(u32 device, u32 tile_predication,
                                                u32 run_predication) {
  native::SetCommandBufferPredication(native::DeviceAt(device), tile_predication,
                                      run_predication);
}

// void D3DDevice_SetShaderGPRAllocation(D3DDevice*, DWORD Flags,
//     DWORD VertexShaderCount, DWORD PixelShaderCount) [0x821EFD38]
void D3DDevice_SetShaderGPRAllocation_hook(u32 device, u32 flags, u32 vertex_count,
                                           u32 pixel_count) {
  native::SetShaderGPRAllocation(native::DeviceAt(device), flags, vertex_count, pixel_count);
}

// pgr3-nx (2026-12-01): XDK 2099's SetShaderGPRAllocation reads r3, r5 and r6 only (tools/arg_regs_compare.py:
// Katamari's r3-r6): it always allocates (`rlwimi r6,r5,8,17,23`, the flags-0 form). Four of its five call sites pass
// r4 = 0; the fifth leaves r4 as it was. Renut's handler branches on r4's bit 0, so the flags are 0 here.
void Pgr3SetShaderGPRAllocation_hook(u32 device, u32 /*r4: not read by 2099*/, u32 vertex_count, u32 pixel_count) {
  native::SetShaderGPRAllocation(native::DeviceAt(device), 0, vertex_count, pixel_count);
}

// void D3D::CleanupGprAllocationSetup(CDevice*) [0x82637208]
void D3D_CleanupGprAllocationSetup_hook(u32 device) {
  native::CleanupGprAllocationSetup(native::DeviceAt(device));
}

// void D3DDevice_SetScreenExtentQueryMode(D3DDevice*, D3DSCREENEXTENTQUERYMODE)
// [0x826414C0]
void D3DDevice_SetScreenExtentQueryMode_hook(u32 device, u32 mode) {
  native::SetScreenExtentQueryMode(native::DeviceAt(device), mode);
}

// pgr3-nx (2026-12-01): XDK 2.0.2099's sub_823CA040(device, register, const BOOL*, count) is
// D3DDevice_SetPixelShaderConstantB: it writes the bits from +0x2790, which is m_Constants.PixelShaderB in Renut's
// layout too (the float constants matched it already: SetVertexShaderConstantF sub_823C9DB0 writes +0x780). The game
// calls it with registers 0 and 28; the material shader's g_textureSet_N branches read them. Bound to Renut's
// SetPixelShaderConstantB below (first taken for a single 256-bit array with the vertex shader's half first, which
// left the pixel shader's bools unset: the trees' leaves drawn as grey or wrongly textured squares).

// pgr3-nx (2026-12-01): XDK 2.0.2099's sub_823D8E08(device, pixel, register, count): float constants set through the
// command ring. It writes a SET_CONSTANT packet header for count registers (index ((register - pixel * 256) * 4) &
// 0x7FC) and returns where the caller writes their count * 16 bytes (the game's three callers: a 4x4 matrix at c0 or
// c64 of the vertex shader). The ring is not read here, so the caller writes them into the device's own constants
// instead, marked pending as a setter marks them: the draws that follow read them there.
u32 Pgr3BeginShaderConstantF4_hook(u32 device, u32 pixel, u32 start, u32 count) {
  native::Device d = native::DeviceAt(device);
  const u32 reg = (start - pixel * 256) & 0x1FF;
  const bool ps = reg >= 256;
  const u32 r = reg & 255;
  if (!d || !count || r + count > 256) {
    static std::atomic<int> logged{0};
    if (logged.fetch_add(1) < 4)
      RGPU_WARN("[pgr3] BeginShaderConstantF4: device {:08X} pixel {} register {} count {}: out of range", device,
                pixel, start, count);
    return d ? device + 0x780 : 0;  // the vertex shader's c0.. as scratch (never seen)
  }
  const u32 base = device + u32(offsetof(d3d::Device, m_Constants)) +
                   u32(ps ? offsetof(d3d::Constants, PixelShaderF) : offsetof(d3d::Constants, VertexShaderF));
  uint64_t groups = 0;
  for (u32 g = r / 4; g <= (r + count - 1) / 4; ++g)
    groups |= uint64_t(1) << (63 - g);
  d.Dirty(ps ? 1 : 0, groups);
  return base + r * 16;
}

// void D3DDevice_UnsetAll(D3DDevice*) [0x82634C10]
void D3DDevice_UnsetAll_hook(u32 device) {
  native::UnsetAll(native::DeviceAt(device));
}

// void D3D::ResetAllState(CDevice*, BOOL) [0x82255C98]
void D3D_ResetAllState_hook(u32 device, u32 /*skip_packets*/) {
  native::ResetAllState(native::DeviceAt(device));
}

// void D3D::InvalidateConstants(D3DDevice*) [0x82634B90]
void D3D_InvalidateConstants_hook(u32 device) {
  native::InvalidateConstants(native::DeviceAt(device));
}

// void D3DDevice_BlockUntilIdle(D3DDevice*) [0x82640010] (IDA: the second
// D3D::InvalidateConstants): waits for the device's current fence (N&B calls
// it before releasing a device).
void D3DDevice_BlockUntilIdle_hook(u32 device) {
  native::InvalidateConstantsAndWait(native::DeviceAt(device));
}

} // namespace

// blur-nx (2026-11-10/11, port 76; its key 213: blur_renut_occlusion_queries): D3DQuery_GetData's answer. Renut runs no
// GPU packets, so the counts an occlusion query waits for never come: under Renut, Issue(END) leaves the sample blocks
// as they were (zeros, then whatever the memory held) and GetData said "not ready" to every query for ever, so whatever
// a game hides by a query was never drawn (Blur's light glows, the tail lights' red glow). AnswerOcclusionQuery, called
// before the game's own GetData runs, writes into every block of an issued occlusion query what the reference's GPU
// writes at the ZPASS event (the SDK's command_processor.cpp, ExecutePacketType3_EVENT_WRITE_ZPD): the block zeroed,
// Total_A and ZPass_A = 1000 samples passed (little-endian, as the GPU writes them), and clears the issue's fence word,
// which GetData compares with the GPU's read pointer: the counts are in.
// The query object as XDK 2.0.11164's GetData reads it (blur-nx, sub_8224CD70; D3DQuery_Issue is sub_8224CAE8, the two
// functions holding the 0xFFFFFEED sentinel): type 9 (occlusion) at +4, issued (bit 0x40) in the byte at +20, the fence
// at +24, up to 30 sample-block pointers from +28 and their number at +148, 64-byte blocks (END counts at +0, BEGIN at
// +32). A game at another XDK checks its own GetData against this before it registers it.
// Not hooked in the base: Beautiful Katamari's XDK 2.0.5632 image links no D3DQuery_Issue / GetData (no instruction or
// data word of it holds 0xFFFFFEED). A game whose image has GetData adds RENUT_D3DQUERY_GETDATA_HOOK(sub_<address>) to
// the hook list below (or calls AnswerOcclusionQuery from a GetData hook of its own), and runs post-codegen again
// (tools/post_codegen.py: direct_calls.py --redo) so GetData's callers go through the hooked entry.
namespace renut::gpu::native {
namespace {
constexpr u32 kQueryFakeSamples = 1000;  // the SDK's query_occlusion_fake_sample_count
u32 QueryBe(const u8 *p) { return u32(p[0]) << 24 | u32(p[1]) << 16 | u32(p[2]) << 8 | u32(p[3]); }
void QueryLe(u8 *p, u32 v) {
  p[0] = u8(v);
  p[1] = u8(v >> 8);
  p[2] = u8(v >> 16);
  p[3] = u8(v >> 24);
}
}  // namespace

// blur-nx (2026-11-11, port 76; its key 213): a query block's physical address as the game's GetData forms it from a
// pointer at query +28: (p & 0x1FFFFFFF) + (((p >> 20) + 0x200) & 0x1000), read through the 0xC0000000 mapping. A
// pointer in the 0xE0000000 range (Blur's blocks: E6D8DFC0) is a page further on (the console's 4 KB offset of that
// range). Answers written at the pointer's own page were never read: GetData read the sentinel there and said not ready.
u32 QueryBlockPhysical(u32 p) { return (p & 0x1FFFFFFFu) + ((((p >> 20) + 0x200u) & 0x1000u)); }

// Port 395 (Gears-NX, StevensND/Gears-NX 1.0.0, 2026-11-20; renut_occlusion_real, off): real occlusion queries. A game
// that culls by occlusion queries (Gears' UE3 culls nearly everything it draws by them) read "1000 samples passed" for
// every one, so nothing behind a wall was ever culled. With this on (deko3d), the game's D3DQuery_Issue (a port's
// RENUT_D3DQUERY_ISSUE_HOOK) puts a samples-passed report of the GPU (DkCounter_SamplesPassed) into the render
// thread's stream at BEGIN and END, in order with the draws, into a ring of report pairs; AnswerOcclusionQuery (the
// port's RENUT_D3DQUERY_GETDATA_HOOK, blur_renut_occlusion_queries on) answers END minus BEGIN once the GPU has written
// both (each report's timestamp word, zeroed when its pair is handed out, no longer 0), and 1000 until then, as before:
// never a wait (UE3 spins on GetData until it is ready, so a query the GPU has not run yet reads visible instead of
// stalling the game on the GPU). Gears' console: 442,000 -> 317,000-335,000 draws a 10 s, GPU 28.5 -> 24.1 ms, render
// thread 23.2 -> 16.4 ms, 23 -> 26-27 fps; a picture change only in that culled primitives are not drawn, as on the 360.
// The query object's layout (the type at +4, the issued state, the fence, the blocks and their count) is the XDK's:
// this file's is Blur's XDK; Gears' 2.0.3529 had to change AnswerOcclusionQuery's offsets (its docs/gears-notes.md).
REXCVAR_DEFINE_BOOL(renut_occlusion_real, false, "Banjo/Renut",
                    "deko3d, with blur_renut_occlusion_queries and a port's D3DQuery_Issue and GetData hooks: occlusion "
                    "queries answered with the GPU's real count of samples passed when it is in by the time the game "
                    "asks (visible until then): primitives behind walls culled as on the 360 (Gears-NX: 23 -> 26-27 "
                    "fps). false: every query reads 1000 samples passed, as before")
    .lifecycle(rex::cvar::Lifecycle::kInitOnly);

namespace {
constexpr u32 kOcclusionPairs = 4096;  // ~100 queries a frame: a pair is handed out again ~40 frames later
// Port 550 (fnxf_xiii-2, renut_edram_stencil): report pairs of the renderer's own draws inside an open query, after the
// query pairs in the same pool (OcclusionExcludeBeginLocked); a query pair keeps up to kExclusionsPerPair of them.
constexpr u32 kExcludePairs = 64, kExclusionsPerPair = 4;
std::unique_ptr<plume::RenderQueryPool> g_occlusion_pool;           // render thread
std::atomic<const volatile uint64_t *> g_occlusion_words{nullptr};  // its memory (CPU uncached), 2 words a report
std::atomic<bool> g_occlusion_pool_asked{false};
std::mutex g_occlusion_mutex;
struct OcclusionPair {
  u32 pair = 0;
  bool ended = false;
  // pgr3-nx (2026-12-01, OcclusionLatest): the ended pairs this query object had before, newest first. A game that
  // issues the same query every frame and reads it before issuing it again (PGR3's sun glare) would never find its
  // newest pair in: under Renut the render thread and the GPU run a frame or two behind the game.
  u32 older[3] = {};
  u32 older_count = 0;
  uint64_t begun_ns = 0;  // pgr3-nx: when the newest pair's BEGIN was issued (steady clock), for OcclusionLatest
};
std::unordered_map<u32, OcclusionPair> g_occlusion_queries;  // by query object; g_occlusion_mutex
u32 g_occlusion_next = 0;
std::atomic<uint64_t> g_occlusion_counts[4];  // answered with a count above 0, with 0, not in yet, without a pair
// pgr3-nx (2026-12-01): host samples per guest sample of each pair's draws (the render thread's
// g_occlusion_draw_ratio at its END; 0: no draw between, taken as 1).
std::atomic<float> g_occlusion_ratio[kOcclusionPairs];
// Port 550: each query pair's exclusions (the renderer's own draws while it was open: indices into the exclusion pairs);
// g_occlusion_mutex. Render thread: the open pair and the next exclusion pair.
struct OcclusionExclusions {
  u32 slot[kExclusionsPerPair] = {};
  u32 count = 0;
};
OcclusionExclusions g_occlusion_excl[kOcclusionPairs];
u32 g_occlusion_open_pair = UINT32_MAX;
u32 g_occlusion_excl_next = 0;
int32_t g_occlusion_excl_pending = -1;  // the exclusion pair begun and not ended (-1: none)
}  // namespace
bool g_occlusion_query_open = false;  // render thread: between a BEGIN and its END (draw.cpp keeps such draws)
float g_occlusion_draw_ratio = 0.0f;  // render thread: render/draw.cpp's BindTargets, inside a query (pgr3-nx)

bool RealOcclusionOn() {
#if defined(PLUME_DEKO3D)
  static const bool on = REXCVAR_GET(renut_occlusion_real) && IsDeko3D() && banjo::renut_gpu::OcclusionQueriesOn();
  return on;
#else
  return false;
#endif
}

namespace {
void OcclusionReportLocked(u32 index) {
#if defined(PLUME_DEKO3D)
  VideoState &s = State();
  // Through the record wrapper: with the deko3d command stage (port 251) the list is the stage's proxy (plume's own call
  // on it aborted deko3d at the first query in Gears-NX).
  if (s.command_list && g_occlusion_pool)
    banjo::renut_gpu::record::ReportCounter(s.command_list, g_occlusion_pool.get(), index, 2);  // DkCounter_SamplesPassed
#else
  (void)index;
#endif
}
}  // namespace

// D3DQuery_Issue(query, flags), on the game's thread, after the game's own: BEGIN (flags bit 2) hands the query a pair
// and queues its first report, END (bit 1) its second; the draws between went into the stream in between (the deferred
// Begin*Vertices ones are flushed first).
void NoteOcclusionIssue(u32 query, u32 flags) {
  if (!RealOcclusionOn())
    return;
  const u8 *q = GuestPtr<u8>(query);
  if (!q || QueryBe(q + 4) != 9 || !(flags & 3))
    return;
  const u32 device_va = QueryBe(q);
  if (IsRecordingCommandBuffer(device_va))
    return;
  const volatile uint64_t *words = g_occlusion_words.load(std::memory_order_acquire);
  if (!words) {
    if (!g_occlusion_pool_asked.exchange(true)) {
      render_thread::Queue([] {
        VideoState &s = State();
        g_occlusion_pool = s.device ? s.device->createQueryPool((kOcclusionPairs + kExcludePairs) * 2) : nullptr;
#if defined(PLUME_DEKO3D)
        if (g_occlusion_pool)
          g_occlusion_words.store(plume::Deko3DQueryPoolWords(g_occlusion_pool.get()), std::memory_order_release);
#endif
        RGPU_INFO("[renut] occlusion queries: a ring of {} report pairs {} (renut_occlusion_real)", kOcclusionPairs,
                  g_occlusion_pool ? "made" : "NOT made");
      });
    }
    return;
  }
  FlushDeferredVertices(device_va);
  u32 index;
  {
    std::lock_guard lock(g_occlusion_mutex);
    if (flags & 2) {  // BEGIN
      const u32 pair = g_occlusion_next++ % kOcclusionPairs;
      auto *w = const_cast<uint64_t *>(words) + size_t(pair) * 4;  // both reports' value and timestamp words
      w[0] = w[1] = w[2] = w[3] = 0;
      OcclusionPair next{pair, false};
      next.begun_ns = uint64_t(std::chrono::duration_cast<std::chrono::nanoseconds>(
                                   std::chrono::steady_clock::now().time_since_epoch()).count());
      // pgr3-nx (2026-12-01): the query's earlier pairs kept, newest first (OcclusionLatest); OcclusionSamples (Gears)
      // reads only the newest, as before.
      if (const auto it = g_occlusion_queries.find(query); it != g_occlusion_queries.end()) {
        const OcclusionPair &was = it->second;
        if (was.ended)
          next.older[next.older_count++] = was.pair;
        for (u32 i = 0; i < was.older_count && next.older_count < 3; ++i)
          next.older[next.older_count++] = was.older[i];
      }
      g_occlusion_queries[query] = next;
      g_occlusion_excl[pair].count = 0;  // port 550: the pair's exclusions start again
      index = pair * 2;
    } else {  // END
      const auto it = g_occlusion_queries.find(query);
      if (it == g_occlusion_queries.end() || it->second.ended)
        return;
      it->second.ended = true;
      index = it->second.pair * 2 + 1;
    }
  }
  const bool begin = (flags & 2) != 0;
  render_thread::Queue([index, begin] {
    OcclusionReportLocked(index);
    // pgr3-nx (2026-12-01): the units of the pair's count, from the targets its draws went to (BindTargets).
    if (begin)
      g_occlusion_draw_ratio = 0.0f;
    else
      g_occlusion_ratio[index / 2].store(g_occlusion_draw_ratio, std::memory_order_release);
    g_occlusion_query_open = begin;
    g_occlusion_open_pair = begin ? index / 2 : UINT32_MAX;  // port 550: the pair the renderer's own draws are taken off
  });
}

// Port 550 (fnxf_xiii-2, renut_edram_stencil; gpu/occlusion_count_rule.h): the renderer's own samples inside a query
// pair (its exclusions' report pairs); false while any of them is not written yet.
bool PairOwnSamples(u32 pair, const volatile uint64_t *words, uint64_t &own) {
  own = 0;
  OcclusionExclusions excl;
  {
    std::lock_guard lock(g_occlusion_mutex);
    excl = g_occlusion_excl[pair % kOcclusionPairs];
  }
  for (u32 i = 0; i < excl.count && i < kExclusionsPerPair; ++i) {
    const volatile uint64_t *w = words + size_t(kOcclusionPairs + excl.slot[i] % kExcludePairs) * 4;
    if (!w[1] || !w[3])
      return false;
    own += OcclusionOwnSamples(w[0], w[2]);
  }
  return true;
}

// Port 550 (renut_edram_stencil, render/draw.cpp EdramStencilFromColourLocked): render thread, State().mutex held. The
// renderer's own draws between these two, while a game query is open, are kept out of its count: a pair of reports of
// their own around them, taken off the query's when it is answered. Nothing while no query is open.
void OcclusionExcludeBeginLocked() {
  g_occlusion_excl_pending = -1;
  if (!RealOcclusionOn() || !g_occlusion_query_open || g_occlusion_open_pair >= kOcclusionPairs)
    return;
  const volatile uint64_t *words = g_occlusion_words.load(std::memory_order_acquire);
  if (!words)
    return;
  const u32 e = g_occlusion_excl_next++ % kExcludePairs;
  auto *w = const_cast<uint64_t *>(words) + size_t(kOcclusionPairs + e) * 4;
  w[0] = w[1] = w[2] = w[3] = 0;
  OcclusionReportLocked((kOcclusionPairs + e) * 2);
  g_occlusion_excl_pending = int32_t(e);
}

void OcclusionExcludeEndLocked() {
  if (g_occlusion_excl_pending < 0)
    return;
  const u32 e = u32(g_occlusion_excl_pending);
  g_occlusion_excl_pending = -1;
  OcclusionReportLocked((kOcclusionPairs + e) * 2 + 1);
  if (g_occlusion_open_pair >= kOcclusionPairs)
    return;
  std::lock_guard lock(g_occlusion_mutex);
  OcclusionExclusions &x = g_occlusion_excl[g_occlusion_open_pair];
  if (x.count < kExclusionsPerPair) {
    x.slot[x.count++] = e;
  } else {
    static std::atomic<bool> told{false};
    if (!told.exchange(true))
      RGPU_INFO("[renut] occlusion queries: more than {} renderer draws in one query: the rest counted as the game's "
                "(renut_edram_stencil)", kExclusionsPerPair);
  }
}

// pgr3-nx (2026-12-01, the user: "please fix the sun glare"; renut_occlusion_real): the newest of a query object's
// pairs (its last BEGIN / END, then up to three before it) that the GPU has written both reports of, its count in
// guest samples (divided by g_occlusion_ratio: the render scale squared and the host's samples per pixel over the
// guest's). Unlike OcclusionSamples (Gears: the newest pair or visible), a game reading a query each frame before it
// issues it again gets a count a frame or two old.
// The answer (d3d_native.h OcclusionAnswer): kOcclusionIn with the count; kOcclusionPending while the query was issued
// under a second ago and no pair is in (a GetData hook answers "not ready", S_FALSE, as the console's D3D does while its
// GPU has not written the counts); kOcclusionNever for a query never issued (the console's GetData then sums blocks
// holding no counts: S_OK, 0 samples; PGR3's glare issues a query only after a GetData that said S_OK, so answering
// S_FALSE there stopped every glare query for good: Ryujinx run ryuglare4); kOcclusionStale when it has been pending
// for a second (a GPU that writes no reports: the hook answers as without real queries); kOcclusionOff.
int OcclusionLatest(u32 query, u32 &samples) {
  if (!RealOcclusionOn())
    return kOcclusionOff;
  const volatile uint64_t *words = g_occlusion_words.load(std::memory_order_acquire);
  if (!words)
    return kOcclusionNever;  // the pool is being made: its first query is issued after this answer
  u32 pairs[4];
  u32 count = 0;
  bool known = false;
  uint64_t begun_ns = 0;
  {
    std::lock_guard lock(g_occlusion_mutex);
    const auto it = g_occlusion_queries.find(query);
    if (it != g_occlusion_queries.end()) {
      known = true;
      begun_ns = it->second.begun_ns;
      if (it->second.ended)
        pairs[count++] = it->second.pair;
      for (u32 i = 0; i < it->second.older_count; ++i)
        pairs[count++] = it->second.older[i];
    }
  }
  bool in = false;
  for (u32 i = 0; i < count && !in; ++i) {
    const volatile uint64_t *w = words + size_t(pairs[i]) * 4;
    if (!w[1] || !w[3])
      continue;
    const uint64_t a = w[0], b = w[2];
    if (b < a)
      continue;
    uint64_t own = 0;  // port 550: the renderer's own draws inside it
    if (!PairOwnSamples(pairs[i], words, own))
      continue;
    float ratio = g_occlusion_ratio[pairs[i]].load(std::memory_order_acquire);
    if (!(ratio > 0.0f))
      ratio = 1.0f;
    samples = u32(std::min(double(OcclusionGameSamples(a, b, own)) / double(ratio) + 0.5, double(0xFFFFFFFFu)));
    g_occlusion_counts[samples ? 0 : 1].fetch_add(1, std::memory_order_relaxed);
    in = true;
  }
  int answer = kOcclusionIn;
  if (!in) {
    const uint64_t now_ns = uint64_t(std::chrono::duration_cast<std::chrono::nanoseconds>(
                                         std::chrono::steady_clock::now().time_since_epoch()).count());
    answer = !known ? kOcclusionNever : now_ns - begun_ns < 1'000'000'000ull ? kOcclusionPending : kOcclusionStale;
    g_occlusion_counts[answer == kOcclusionPending ? 2 : 3].fetch_add(1, std::memory_order_relaxed);
  }
  static std::atomic<uint32_t> calls{0};
  const uint32_t n = calls.fetch_add(1, std::memory_order_relaxed) + 1;
  if (n <= 4 || n % 2000 == 0)
    RGPU_INFO("[renut] occlusion queries (renut_occlusion_real, OcclusionLatest), so far: {} with the GPU's count ({} "
              "of them 0 samples), {} not in yet, {} never issued or stale; this one {:08X}: {}",
              g_occlusion_counts[0].load() + g_occlusion_counts[1].load(), g_occlusion_counts[1].load(),
              g_occlusion_counts[2].load(), g_occlusion_counts[3].load(), query,
              in ? fmt::format("{} samples", samples)
                 : std::string(answer == kOcclusionPending ? "not in yet"
                               : answer == kOcclusionNever ? "never issued" : "stale"));
  return answer;
}

// The samples GetData reads for an issued query: the GPU's count once both reports are in, else the fallback.
u32 OcclusionSamples(u32 query, u32 fallback) {
  if (!RealOcclusionOn())
    return fallback;
  const volatile uint64_t *words = g_occlusion_words.load(std::memory_order_acquire);
  u32 pair = 0;
  bool have = false;
  {
    std::lock_guard lock(g_occlusion_mutex);
    const auto it = g_occlusion_queries.find(query);
    if (it != g_occlusion_queries.end() && it->second.ended) {
      pair = it->second.pair;
      have = true;
    }
  }
  u32 samples = fallback;
  if (!have || !words) {
    g_occlusion_counts[3].fetch_add(1, std::memory_order_relaxed);
  } else {
    const volatile uint64_t *w = words + size_t(pair) * 4;
    uint64_t own = 0;  // port 550: the renderer's own draws inside it
    if (w[1] && w[3] && PairOwnSamples(pair, words, own)) {
      const uint64_t a = w[0], b = w[2];
      samples = b >= a ? u32(std::min<uint64_t>(OcclusionGameSamples(a, b, own), 0xFFFFFFFFull)) : fallback;
      g_occlusion_counts[samples ? 0 : 1].fetch_add(1, std::memory_order_relaxed);
    } else {
      g_occlusion_counts[2].fetch_add(1, std::memory_order_relaxed);
    }
  }
  static std::atomic<uint32_t> calls{0};
  if ((calls.fetch_add(1, std::memory_order_relaxed) + 1) % 5000 == 0)
    RGPU_INFO("[renut] occlusion queries (renut_occlusion_real), so far: {} answered with the GPU's count ({} of them 0 "
              "samples: culled), {} not in yet (visible), {} without a pair (visible)",
              g_occlusion_counts[0].load() + g_occlusion_counts[1].load(), g_occlusion_counts[1].load(),
              g_occlusion_counts[2].load(), g_occlusion_counts[3].load());
  return samples;
}

bool AnswerOcclusionQuery(u32 query) {
  if (!banjo::renut_gpu::OcclusionQueriesOn())
    return false;
  u8 *q = GuestPtr<u8>(query);
  if (!q || QueryBe(q + 4) != 9 || !(q[20] & 0x40))
    return false;
  const u32 blocks = std::min<u32>(QueryBe(q + 148), 30);
  // Port 395 (Gears-NX): the GPU's count in the first block and 0 in the rest with renut_occlusion_real; off, 1000 in
  // every block, as before.
  const bool real = RealOcclusionOn();
  u32 samples = real ? OcclusionSamples(query, kQueryFakeSamples) : kQueryFakeSamples;
  bool answered = false;
  for (u32 i = 0; i < blocks; ++i) {
    const u32 pointer = QueryBe(q + 28 + 4 * i);
    if (!pointer)
      continue;
    // Every issued query, not only blocks holding the sentinel (under Renut they hold zeros or leftover memory): the
    // reference's answer for every query is 1000 passed.
    u8 *block = GuestPhysicalPtr<u8>(QueryBlockPhysical(pointer));
    std::memset(block, 0, 64);
    QueryLe(block + 0, samples);   // Total_A
    QueryLe(block + 16, samples);  // ZPass_A
    if (real)
      samples = 0;  // port 395: the later blocks add nothing (the count is the first block's)
    answered = true;
  }
  if (answered) {
    std::memset(q + 24, 0, 4);
    static uint32_t logged = 0;
    if (logged++ < 4)
      RGPU_INFO("[renut] occlusion query {:08X}: {} block(s) answered with {} samples passed, as the reference's GPU "
                "does (blur_renut_occlusion_queries)", query, blocks, kQueryFakeSamples);
  }
  return answered;
}
}  // namespace renut::gpu::native

// blur-nx (2026-11-10/11, port 76; its key 213): D3DQuery_GetData(query, data, size, flags) at the game's own address:
// the answer above, then the game's GetData (its __imp__), whose result the game gets. Under the emulated renderer the
// game's GetData alone (BANJO_RENUT_HOOK). One line in the hook list: RENUT_D3DQUERY_GETDATA_HOOK(sub_8224CD70);
// (blur-nx's address; the base registers none, see AnswerOcclusionQuery).
#define RENUT_D3DQUERY_GETDATA_HOOK(subroutine)                                                                   \
  REX_IMPORT(__imp__##subroutine, renut_query_get_data_original_##subroutine, u32(u32, u32, u32, u32));          \
  static u32 renut_query_get_data_##subroutine(u32 query, u32 data, u32 size, u32 flags) {                        \
    ::renut::gpu::native::AnswerOcclusionQuery(query);                                                            \
    return renut_query_get_data_original_##subroutine(query, data, size, flags);                                  \
  }                                                                                                               \
  BANJO_RENUT_HOOK(subroutine, renut_query_get_data_##subroutine)

// Port 395 (Gears-NX; renut_occlusion_real): a port's D3DQuery_Issue (the device at query +0, flags bit 2 BEGIN, bit 1
// END), the game's own first, then the query's report into the render thread's stream. One line in the hook list:
// RENUT_D3DQUERY_ISSUE_HOOK(sub_82242AC0); (Gears' address; the base registers none).
#define RENUT_D3DQUERY_ISSUE_HOOK(subroutine)                                                                     \
  REX_IMPORT(__imp__##subroutine, renut_query_issue_original_##subroutine, void(u32, u32));                       \
  static void renut_query_issue_##subroutine(u32 query, u32 flags) {                                              \
    renut_query_issue_original_##subroutine(query, flags);                                                        \
    ::renut::gpu::native::NoteOcclusionIssue(query, flags);                                                       \
  }                                                                                                               \
  BANJO_RENUT_HOOK(subroutine, renut_query_issue_##subroutine)

// Port 629 (nier-nx dc28b744, 2026-12-08; LoLrD/nier-nx): the XDK's D3DDevice_GpuLoadShaderConstantF4Pointer(device,
// pixel, start, count, constant buffer, offset in vectors) loads a shader's float constants from a constant buffer by a
// LOAD_ALU_CONSTANT packet the game's own code writes into its ring, past every SetShaderConstantF: Renut never saw them
// (NieR's sky, many of its materials and every effect pass drew with the constants before). At the game's own address the
// constants are copied from the buffer (its data address at +24, as a vertex buffer's) into the device's m_Constants and
// their groups marked in m_Pending, as SetVertexShaderConstantF / SetPixelShaderConstantF do. Hardened: at most 256
// registers, the device, the buffer and its data checked. renut_gpu_load_shader_constants = false: the game's own
// function, as before. One line in the hook list: RENUT_GPU_LOAD_SHADER_CONSTANTS_HOOK(sub_8260C7D0); (NieR's address;
// the base registers none: Katamari does not call it).
REXCVAR_DEFINE_BOOL(renut_gpu_load_shader_constants, true, "Renut",
                    "A port's D3DDevice_GpuLoadShaderConstantF4Pointer (RENUT_GPU_LOAD_SHADER_CONSTANTS_HOOK) copies "
                    "the constants into the device as SetShaderConstantF does (nier-nx). false: the game's own "
                    "function, whose ring packet Renut does not read")
    .lifecycle(rex::cvar::Lifecycle::kInitOnly);
namespace renut::gpu::native {
bool GpuLoadShaderConstantsOn() {
  static const bool on = REXCVAR_GET(renut_gpu_load_shader_constants);
  return on;
}
void GpuLoadShaderConstantF4Pointer(u32 device_va, u32 pixel, u32 start, u32 count, u32 buffer_va, u32 offset) {
  auto *device = GuestPtr<d3d::Device>(device_va);
  const auto *buffer = GuestPtr<const be_u32>(buffer_va);
  if (!device || !buffer || !count || start >= 256)
    return;
  count = std::min(count, 256u - start);
  const u32 data_va = u32(buffer[6]) + offset * 16;
  const auto *data = GuestPtr<const u8>(data_va);
  if (!data)
    return;
  auto *registers = pixel ? device->m_Constants.PixelShaderF : device->m_Constants.VertexShaderF;
  std::memcpy(registers[start], data, size_t(count) * 16);
  uint64_t mask = 0;
  for (u32 group = start >> 2; group <= (start + count - 1) >> 2; ++group)
    mask |= uint64_t(1) << (63 - group);
  device->m_Pending[pixel ? 1 : 0] = uint64_t(device->m_Pending[pixel ? 1 : 0]) | mask;
  static uint32_t logged = 0;
  if (logged++ < 4)
    RGPU_INFO("[renut] GpuLoadShaderConstantF4Pointer: {} constants {}-{} from {:08X} (renut_gpu_load_shader_constants)",
              pixel ? "pixel" : "vertex", start, start + count - 1, data_va);
}
}  // namespace renut::gpu::native
#define RENUT_GPU_LOAD_SHADER_CONSTANTS_HOOK(subroutine)                                                           \
  REX_IMPORT(__imp__##subroutine, renut_gpu_load_constants_original_##subroutine,                                 \
             void(u32, u32, u32, u32, u32, u32));                                                                \
  static void renut_gpu_load_constants_##subroutine(u32 device, u32 pixel, u32 start, u32 count, u32 buffer,        \
                                                    u32 offset) {                                                   \
    if (::renut::gpu::native::GpuLoadShaderConstantsOn()) {                                                         \
      ::renut::gpu::native::GpuLoadShaderConstantF4Pointer(device, pixel, start, count, buffer, offset);            \
      return;                                                                                                       \
    }                                                                                                               \
    renut_gpu_load_constants_original_##subroutine(device, pixel, start, count, buffer, offset);                    \
  }                                                                                                                 \
  BANJO_RENUT_HOOK(subroutine, renut_gpu_load_constants_##subroutine)

// Render states, by their index in N&B's table (off_82E506F0).
BANJO_RENUT_HOOK(sub_823CBCB0, SetRenderStateHook<10>);  // D3DDevice_SetRenderState_ZEnable  // rr6-nx: the game's state table; Katamari 824DC2F8  // pgr3-nx: RR6 sub_82255838 (struct)
BANJO_RENUT_HOOK(sub_8202E1E8, SetRenderStateHook<10>);  // pgr3-nx gw: gw.xex's twin of sub_823CBCB0
BANJO_RENUT_HOOK(sub_823CBD38, SetRenderStateHook<11>);  // D3DDevice_SetRenderState_ZFunc  // rr6-nx: the game's state table; Katamari 824DC368  // pgr3-nx: RR6 sub_822558C0 (struct)
BANJO_RENUT_HOOK(sub_8202E270, SetRenderStateHook<11>);  // pgr3-nx gw: gw.xex's twin of sub_823CBD38
BANJO_RENUT_HOOK(sub_823CBD00, SetRenderStateHook<12>);  // D3DDevice_SetRenderState_ZWriteEnable  // rr6-nx: the game's state table; Katamari 824DC338  // pgr3-nx: RR6 sub_82255888 (struct)
BANJO_RENUT_HOOK(sub_8202E238, SetRenderStateHook<12>);  // pgr3-nx gw: gw.xex's twin of sub_823CBD00
BANJO_RENUT_HOOK(sub_823CB5F8, SetRenderStateHook<13>);  // D3DDevice_SetRenderState_FillMode  // rr6-nx: the game's state table; Katamari 824DBBD8  // pgr3-nx: RR6 sub_82255180 (struct)
BANJO_RENUT_HOOK(sub_8202DB30, SetRenderStateHook<13>);  // pgr3-nx gw: gw.xex's twin of sub_823CB5F8
BANJO_RENUT_HOOK(sub_823CB5C0, SetRenderStateHook<14>);  // D3DDevice_SetRenderState_CullMode  // rr6-nx: the game's state table; Katamari 824DBBA8  // pgr3-nx: RR6 sub_82255148 (struct)
BANJO_RENUT_HOOK(sub_8202DAF8, SetRenderStateHook<14>);  // pgr3-nx gw: gw.xex's twin of sub_823CB5C0
BANJO_RENUT_HOOK(sub_823CB678, SetRenderStateHook<15>);  // D3DDevice_SetRenderState_AlphaBlendEnable  // rr6-nx: the game's state table; Katamari 824DBC40  // pgr3-nx: RR6 sub_82255200 (struct)
BANJO_RENUT_HOOK(sub_8202DBB0, SetRenderStateHook<15>);  // pgr3-nx gw: gw.xex's twin of sub_823CB678
BANJO_RENUT_HOOK(sub_823CBA48, SetRenderStateHook<16>);  // D3DDevice_SetRenderState_SeparateAlphaBlendEnable  // rr6-nx: the game's state table; Katamari 824DBFD0  // pgr3-nx: RR6 sub_822555D0 (struct)
BANJO_RENUT_HOOK(sub_8202DF80, SetRenderStateHook<16>);  // pgr3-nx gw: gw.xex's twin of sub_823CBA48
BANJO_RENUT_HOOK(sub_823CBB90, SetRenderStateHook<17>);  // D3DDevice_SetRenderState_BlendFactor  // rr6-nx: the game's state table; Katamari 824DC100  // pgr3-nx: RR6 sub_82255718 (struct)
BANJO_RENUT_HOOK(sub_8202E0C8, SetRenderStateHook<17>);  // pgr3-nx gw: gw.xex's twin of sub_823CBB90
BANJO_RENUT_HOOK(sub_823CB7B0, SetRenderStateHook<18>);  // D3DDevice_SetRenderState_SrcBlend  // rr6-nx: the game's state table; Katamari 824DBD60  // pgr3-nx: RR6 sub_82255338 (struct)
BANJO_RENUT_HOOK(sub_8202DCE8, SetRenderStateHook<18>);  // pgr3-nx gw: gw.xex's twin of sub_823CB7B0
BANJO_RENUT_HOOK(sub_823CB848, SetRenderStateHook<19>);  // D3DDevice_SetRenderState_DestBlend  // rr6-nx: the game's state table; Katamari 824DBDF0  // pgr3-nx: RR6 sub_822553D0 (struct)
BANJO_RENUT_HOOK(sub_8202DD80, SetRenderStateHook<19>);  // pgr3-nx gw: gw.xex's twin of sub_823CB848
BANJO_RENUT_HOOK(sub_823CB718, SetRenderStateHook<20>);  // D3DDevice_SetRenderState_BlendOp  // rr6-nx: the game's state table; Katamari 824DBCD0  // pgr3-nx: RR6 sub_822552A0 (struct)
BANJO_RENUT_HOOK(sub_8202DC50, SetRenderStateHook<20>);  // pgr3-nx gw: gw.xex's twin of sub_823CB718
BANJO_RENUT_HOOK(sub_823CB958, SetRenderStateHook<21>);  // D3DDevice_SetRenderState_SrcBlendAlpha  // rr6-nx: the game's state table; Katamari 824DBEF0  // pgr3-nx: RR6 sub_822554E0 (struct)
BANJO_RENUT_HOOK(sub_8202DE90, SetRenderStateHook<21>);  // pgr3-nx gw: gw.xex's twin of sub_823CB958
BANJO_RENUT_HOOK(sub_823CB9D0, SetRenderStateHook<22>);  // D3DDevice_SetRenderState_DestBlendAlpha  // rr6-nx: the game's state table; Katamari 824DBF60  // pgr3-nx: RR6 sub_82255558 (struct)
BANJO_RENUT_HOOK(sub_8202DF08, SetRenderStateHook<22>);  // pgr3-nx gw: gw.xex's twin of sub_823CB9D0
BANJO_RENUT_HOOK(sub_823CB8E0, SetRenderStateHook<23>);  // D3DDevice_SetRenderState_BlendOpAlpha  // rr6-nx: the game's state table; Katamari 824DBE80  // pgr3-nx: RR6 sub_82255468 (struct)
BANJO_RENUT_HOOK(sub_8202DE18, SetRenderStateHook<23>);  // pgr3-nx gw: gw.xex's twin of sub_823CB8E0
BANJO_RENUT_HOOK(sub_823CB630, SetRenderStateHook<24>);  // D3DDevice_SetRenderState_AlphaTestEnable  // rr6-nx: the game's state table; Katamari 824DBC08  // pgr3-nx: RR6 sub_822551B8 (struct)
BANJO_RENUT_HOOK(sub_8202DB68, SetRenderStateHook<24>);  // pgr3-nx gw: gw.xex's twin of sub_823CB630
BANJO_RENUT_HOOK(sub_823CBAE8, SetRenderStateHook<25>);  // D3DDevice_SetRenderState_AlphaRef  // rr6-nx: the game's state table; Katamari 824DC068  // pgr3-nx: RR6 sub_82255670 (struct)
BANJO_RENUT_HOOK(sub_8202E020, SetRenderStateHook<25>);  // pgr3-nx gw: gw.xex's twin of sub_823CBAE8
BANJO_RENUT_HOOK(sub_823CBB58, SetRenderStateHook<26>);  // D3DDevice_SetRenderState_AlphaFunc  // rr6-nx: the game's state table; Katamari 824DC0D0  // pgr3-nx: RR6 sub_822556E0 (struct)
BANJO_RENUT_HOOK(sub_8202E090, SetRenderStateHook<26>);  // pgr3-nx gw: gw.xex's twin of sub_823CBB58
BANJO_RENUT_HOOK(sub_823CBD80, SetRenderStateHook<27>);  // D3DDevice_SetRenderState_StencilEnable  // rr6-nx: the game's state table; Katamari 824DC3A0  // pgr3-nx: RR6 sub_82255908 (struct)
BANJO_RENUT_HOOK(sub_8202E2B8, SetRenderStateHook<27>);  // pgr3-nx gw: gw.xex's twin of sub_823CBD80
BANJO_RENUT_HOOK(sub_823CBDD0, SetRenderStateHook<28>);  // D3DDevice_SetRenderState_TwoSidedStencilMode  // rr6-nx: the game's state table; Katamari 824DC3E0  // pgr3-nx: RR6 sub_82255958 (struct)
BANJO_RENUT_HOOK(sub_8202E308, SetRenderStateHook<28>);  // pgr3-nx gw: gw.xex's twin of sub_823CBDD0
BANJO_RENUT_HOOK(sub_823CBE50, SetRenderStateHook<29>);  // D3DDevice_SetRenderState_StencilFail  // rr6-nx: the game's state table; Katamari 824DC448  // pgr3-nx: RR6 sub_822559D8 (struct)
BANJO_RENUT_HOOK(sub_8202E388, SetRenderStateHook<29>);  // pgr3-nx gw: gw.xex's twin of sub_823CBE50
BANJO_RENUT_HOOK(sub_823CBE98, SetRenderStateHook<30>);  // D3DDevice_SetRenderState_StencilZFail  // rr6-nx: the game's state table; Katamari 824DC480  // pgr3-nx: RR6 sub_82255A20 (struct)
BANJO_RENUT_HOOK(sub_8202E3D0, SetRenderStateHook<30>);  // pgr3-nx gw: gw.xex's twin of sub_823CBE98
BANJO_RENUT_HOOK(sub_823CBEE0, SetRenderStateHook<31>);  // D3DDevice_SetRenderState_StencilPass  // rr6-nx: the game's state table; Katamari 824DC4B8  // pgr3-nx: RR6 sub_82255A68 (struct)
BANJO_RENUT_HOOK(sub_8202E418, SetRenderStateHook<31>);  // pgr3-nx gw: gw.xex's twin of sub_823CBEE0
BANJO_RENUT_HOOK(sub_823CBE18, SetRenderStateHook<32>);  // D3DDevice_SetRenderState_StencilFunc  // rr6-nx: the game's state table; Katamari 824DC418  // pgr3-nx: RR6 sub_822559A0 (struct)
BANJO_RENUT_HOOK(sub_8202E350, SetRenderStateHook<32>);  // pgr3-nx gw: gw.xex's twin of sub_823CBE18
BANJO_RENUT_HOOK(sub_823CC018, SetRenderStateHook<33>);  // D3DDevice_SetRenderState_StencilRef  // rr6-nx: the game's state table; Katamari 824DC5B8  // pgr3-nx: RR6 sub_82255BA0 (struct)
BANJO_RENUT_HOOK(sub_8202E550, SetRenderStateHook<33>);  // pgr3-nx gw: gw.xex's twin of sub_823CC018
BANJO_RENUT_HOOK(sub_823CC040, SetRenderStateHook<34>);  // D3DDevice_SetRenderState_StencilMask  // rr6-nx: the game's state table; Katamari 824DC5D8  // pgr3-nx: RR6 sub_82255BC8 (struct)
BANJO_RENUT_HOOK(sub_8202E578, SetRenderStateHook<34>);  // pgr3-nx gw: gw.xex's twin of sub_823CC040
BANJO_RENUT_HOOK(sub_823CC068, SetRenderStateHook<35>);  // D3DDevice_SetRenderState_StencilWriteMask  // rr6-nx: the game's state table; Katamari 824DC5F8  // pgr3-nx: RR6 sub_82255BF0 (struct)
BANJO_RENUT_HOOK(sub_8202E5A0, SetRenderStateHook<35>);  // pgr3-nx gw: gw.xex's twin of sub_823CC068
BANJO_RENUT_HOOK(sub_823CBF50, SetRenderStateHook<36>);  // D3DDevice_SetRenderState_CCWStencilFail  // rr6-nx: the game's state table; Katamari 824DC518  // pgr3-nx: RR6 sub_82255AD8 (struct)
BANJO_RENUT_HOOK(sub_8202E488, SetRenderStateHook<36>);  // pgr3-nx gw: gw.xex's twin of sub_823CBF50
BANJO_RENUT_HOOK(sub_823CBF98, SetRenderStateHook<37>);  // D3DDevice_SetRenderState_CCWStencilZFail  // rr6-nx: the game's state table; Katamari 824DC550  // pgr3-nx: RR6 sub_82255B20 (struct)
BANJO_RENUT_HOOK(sub_8202E4D0, SetRenderStateHook<37>);  // pgr3-nx gw: gw.xex's twin of sub_823CBF98
BANJO_RENUT_HOOK(sub_823CBFE0, SetRenderStateHook<38>);  // D3DDevice_SetRenderState_CCWStencilPass  // rr6-nx: the game's state table; Katamari 824DC588  // pgr3-nx: RR6 sub_82255B68 (struct)
BANJO_RENUT_HOOK(sub_8202E518, SetRenderStateHook<38>);  // pgr3-nx gw: gw.xex's twin of sub_823CBFE0
BANJO_RENUT_HOOK(sub_823CBF18, SetRenderStateHook<39>);  // D3DDevice_SetRenderState_CCWStencilFunc  // rr6-nx: the game's state table; Katamari 824DC4E8  // pgr3-nx: RR6 sub_82255AA0 (struct)
BANJO_RENUT_HOOK(sub_8202E450, SetRenderStateHook<39>);  // pgr3-nx gw: gw.xex's twin of sub_823CBF18
BANJO_RENUT_HOOK(sub_823CC090, SetRenderStateHook<40>);  // D3DDevice_SetRenderState_CCWStencilRef  // rr6-nx: the game's state table; Katamari 824DC618  // pgr3-nx: RR6 sub_82255C18 (struct)
BANJO_RENUT_HOOK(sub_8202E5C8, SetRenderStateHook<40>);  // pgr3-nx gw: gw.xex's twin of sub_823CC090
BANJO_RENUT_HOOK(sub_823CC0B8, SetRenderStateHook<41>);  // D3DDevice_SetRenderState_CCWStencilMask  // rr6-nx: the game's state table; Katamari 824DC638  // pgr3-nx: RR6 sub_82255C40 (struct)
BANJO_RENUT_HOOK(sub_8202E5F0, SetRenderStateHook<41>);  // pgr3-nx gw: gw.xex's twin of sub_823CC0B8
BANJO_RENUT_HOOK(sub_823CC0E0, SetRenderStateHook<42>);  // D3DDevice_SetRenderState_CCWStencilWriteMask  // rr6-nx: the game's state table; Katamari 824DC658  // pgr3-nx: RR6 sub_82255C68 (struct)
BANJO_RENUT_HOOK(sub_8202E618, SetRenderStateHook<42>);  // pgr3-nx gw: gw.xex's twin of sub_823CC0E0
BANJO_RENUT_HOOK(sub_823CC108, SetRenderStateHook<43>);  // D3DDevice_SetRenderState_ClipPlaneEnable  // rr6-nx: the game's state table; Katamari 824DC678  // pgr3-nx: RR6 sub_82255C90 (struct)
BANJO_RENUT_HOOK(sub_8202E640, SetRenderStateHook<43>);  // pgr3-nx gw: gw.xex's twin of sub_823CC108
BANJO_RENUT_HOOK(sub_823CC450, SetRenderStateHook<44>);  // D3DDevice_SetRenderState_PointSize  // rr6-nx: the game's state table; Katamari 824DC9A0  // pgr3-nx: RR6 sub_82255FD8 (struct)
BANJO_RENUT_HOOK(sub_8202E988, SetRenderStateHook<44>);  // pgr3-nx gw: gw.xex's twin of sub_823CC450
BANJO_RENUT_HOOK(sub_823CC4A8, SetRenderStateHook<45>);  // D3DDevice_SetRenderState_PointSizeMin  // rr6-nx: the game's state table; Katamari 824DCA00  // pgr3-nx: RR6 sub_82256030 (struct)
BANJO_RENUT_HOOK(sub_8202E9E0, SetRenderStateHook<45>);  // pgr3-nx gw: gw.xex's twin of sub_823CC4A8
BANJO_RENUT_HOOK(sub_823CC440, SetRenderStateHook<46>);  // D3DDevice_SetRenderState_PointSpriteEnable  // rr6-nx: the game's state table; Katamari 824DC990  // pgr3-nx: RR6 sub_82255FC8 (struct)
BANJO_RENUT_HOOK(sub_8202E978, SetRenderStateHook<46>);  // pgr3-nx gw: gw.xex's twin of sub_823CC440
BANJO_RENUT_HOOK(sub_823CC4F8, SetRenderStateHook<47>);  // D3DDevice_SetRenderState_PointSizeMax  // rr6-nx: the game's state table; Katamari 824DCA58  // pgr3-nx: RR6 sub_82256080 (struct)
BANJO_RENUT_HOOK(sub_8202EA30, SetRenderStateHook<47>);  // pgr3-nx gw: gw.xex's twin of sub_823CC4F8
BANJO_RENUT_HOOK(sub_823CC2B8, SetRenderStateHook<48>);  // D3DDevice_SetRenderState_MultiSampleAntiAlias  // rr6-nx: the game's state table; Katamari 824DC840  // pgr3-nx: RR6 sub_82255E40 (struct)
BANJO_RENUT_HOOK(sub_8202E7F0, SetRenderStateHook<48>);  // pgr3-nx gw: gw.xex's twin of sub_823CC2B8
BANJO_RENUT_HOOK(sub_823CC2F0, SetRenderStateHook<49>);  // D3DDevice_SetRenderState_MultiSampleMask  // rr6-nx: the game's state table; Katamari 824DC870  // pgr3-nx: RR6 sub_82255E78 (struct)
BANJO_RENUT_HOOK(sub_8202E828, SetRenderStateHook<49>);  // pgr3-nx gw: gw.xex's twin of sub_823CC2F0
BANJO_RENUT_HOOK(sub_823CE278, SetRenderStateHook<50>);  // D3DDevice_SetRenderState_ScissorTestEnable  // rr6-nx: the game's state table; Katamari 824DE720  // pgr3-nx: RR6 sub_82257C68 (struct)
BANJO_RENUT_HOOK(sub_820307D8, SetRenderStateHook<50>);  // pgr3-nx gw: gw.xex's twin of sub_823CE278
BANJO_RENUT_HOOK(sub_823CC150, SetRenderStateHook<51>);  // D3DDevice_SetRenderState_SlopeScaleDepthBias  // rr6-nx: the game's state table; Katamari 824DC6D0  // pgr3-nx: RR6 sub_82255CD8 (struct)
BANJO_RENUT_HOOK(sub_8202E688, SetRenderStateHook<51>);  // pgr3-nx gw: gw.xex's twin of sub_823CC150
BANJO_RENUT_HOOK(sub_823CC210, SetRenderStateHook<52>);  // D3DDevice_SetRenderState_DepthBias  // rr6-nx: the game's state table; Katamari 824DC798  // pgr3-nx: RR6 sub_82255D98 (struct)
BANJO_RENUT_HOOK(sub_8202E748, SetRenderStateHook<52>);  // pgr3-nx gw: gw.xex's twin of sub_823CC210
BANJO_RENUT_HOOK(sub_823CC320, SetRenderStateHook<53>);  // D3DDevice_SetRenderState_ColorWriteEnable  // rr6-nx: the game's state table; Katamari 824DC890  // pgr3-nx: RR6 sub_82255EA8 (struct)
BANJO_RENUT_HOOK(sub_8202E858, SetRenderStateHook<53>);  // pgr3-nx gw: gw.xex's twin of sub_823CC320
BANJO_RENUT_HOOK(sub_823CC368, SetRenderStateHook<54>);  // D3DDevice_SetRenderState_ColorWriteEnable1  // rr6-nx: the game's state table; Katamari 824DC8D0  // pgr3-nx: RR6 sub_82255EF0 (struct)
BANJO_RENUT_HOOK(sub_8202E8A0, SetRenderStateHook<54>);  // pgr3-nx gw: gw.xex's twin of sub_823CC368
BANJO_RENUT_HOOK(sub_823CC3B0, SetRenderStateHook<55>);  // D3DDevice_SetRenderState_ColorWriteEnable2  // rr6-nx: the game's state table; Katamari 824DC910  // pgr3-nx: RR6 sub_82255F38 (struct)
BANJO_RENUT_HOOK(sub_8202E8E8, SetRenderStateHook<55>);  // pgr3-nx gw: gw.xex's twin of sub_823CC3B0
BANJO_RENUT_HOOK(sub_823CC3F8, SetRenderStateHook<56>);  // D3DDevice_SetRenderState_ColorWriteEnable3  // rr6-nx: the game's state table; Katamari 824DC950  // pgr3-nx: RR6 sub_82255F80 (struct)
BANJO_RENUT_HOOK(sub_8202E930, SetRenderStateHook<56>);  // pgr3-nx gw: gw.xex's twin of sub_823CC3F8
BANJO_RENUT_HOOK(sub_823CCF38, SetRenderStateHook<57>);  // D3DDevice_SetRenderState_TessellationMode  // rr6-nx: the game's state table; Katamari 824DD190  // pgr3-nx: RR6 sub_82256820 (struct)
BANJO_RENUT_HOOK(sub_8202F470, SetRenderStateHook<57>);  // pgr3-nx gw: gw.xex's twin of sub_823CCF38
BANJO_RENUT_HOOK(sub_823CCED8, SetRenderStateHook<58>);  // D3DDevice_SetRenderState_MinTessellationLevel  // rr6-nx: the game's state table; Katamari 824DD120  // pgr3-nx: RR6 sub_822567C0 (struct)
BANJO_RENUT_HOOK(sub_8202F410, SetRenderStateHook<58>);  // pgr3-nx gw: gw.xex's twin of sub_823CCED8
BANJO_RENUT_HOOK(sub_823CCF08, SetRenderStateHook<59>);  // D3DDevice_SetRenderState_MaxTessellationLevel  // rr6-nx: the game's state table; Katamari 824DD158  // pgr3-nx: RR6 sub_822567F0 (struct)
BANJO_RENUT_HOOK(sub_8202F440, SetRenderStateHook<59>);  // pgr3-nx gw: gw.xex's twin of sub_823CCF08
BANJO_RENUT_HOOK(sub_823CC548, SetRenderStateHook<60>);  // D3DDevice_SetRenderState_Wrap0  // rr6-nx: the game's state table; Katamari 824DCAB0  // pgr3-nx: RR6 sub_822560D0 (struct)
BANJO_RENUT_HOOK(sub_8202EA80, SetRenderStateHook<60>);  // pgr3-nx gw: gw.xex's twin of sub_823CC548
BANJO_RENUT_HOOK(sub_823CC578, SetRenderStateHook<61>);  // D3DDevice_SetRenderState_Wrap1  // rr6-nx: the game's state table; Katamari 824DCAD0  // pgr3-nx: RR6 sub_82256100 (struct)
BANJO_RENUT_HOOK(sub_8202EAB0, SetRenderStateHook<61>);  // pgr3-nx gw: gw.xex's twin of sub_823CC578
BANJO_RENUT_HOOK(sub_823CC5A8, SetRenderStateHook<62>);  // D3DDevice_SetRenderState_Wrap2  // rr6-nx: the game's state table; Katamari 824DCAF8  // pgr3-nx: RR6 sub_82256130 (struct)
BANJO_RENUT_HOOK(sub_8202EAE0, SetRenderStateHook<62>);  // pgr3-nx gw: gw.xex's twin of sub_823CC5A8
BANJO_RENUT_HOOK(sub_823CC5D8, SetRenderStateHook<63>);  // D3DDevice_SetRenderState_Wrap3  // rr6-nx: the game's state table; Katamari 824DCB20  // pgr3-nx: RR6 sub_82256160 (struct)
BANJO_RENUT_HOOK(sub_8202EB10, SetRenderStateHook<63>);  // pgr3-nx gw: gw.xex's twin of sub_823CC5D8
BANJO_RENUT_HOOK(sub_823CC608, SetRenderStateHook<64>);  // D3DDevice_SetRenderState_Wrap4  // rr6-nx: the game's state table; Katamari 824DCB48  // pgr3-nx: RR6 sub_82256190 (struct)
BANJO_RENUT_HOOK(sub_8202EB40, SetRenderStateHook<64>);  // pgr3-nx gw: gw.xex's twin of sub_823CC608
BANJO_RENUT_HOOK(sub_823CC638, SetRenderStateHook<65>);  // D3DDevice_SetRenderState_Wrap5  // rr6-nx: the game's state table; Katamari 824DCB70  // pgr3-nx: RR6 sub_822561C0 (struct)
BANJO_RENUT_HOOK(sub_8202EB70, SetRenderStateHook<65>);  // pgr3-nx gw: gw.xex's twin of sub_823CC638
BANJO_RENUT_HOOK(sub_823CC668, SetRenderStateHook<66>);  // D3DDevice_SetRenderState_Wrap6  // rr6-nx: the game's state table; Katamari 824DCB98  // pgr3-nx: RR6 sub_822561F0 (struct)
BANJO_RENUT_HOOK(sub_8202EBA0, SetRenderStateHook<66>);  // pgr3-nx gw: gw.xex's twin of sub_823CC668
BANJO_RENUT_HOOK(sub_823CC698, SetRenderStateHook<67>);  // D3DDevice_SetRenderState_Wrap7  // rr6-nx: the game's state table; Katamari 824DCBC0  // pgr3-nx: RR6 sub_82256220 (struct)
BANJO_RENUT_HOOK(sub_8202EBD0, SetRenderStateHook<67>);  // pgr3-nx gw: gw.xex's twin of sub_823CC698
BANJO_RENUT_HOOK(sub_823CC6C0, SetRenderStateHook<68>);  // D3DDevice_SetRenderState_Wrap8  // rr6-nx: the game's state table; Katamari 824DCBE0  // pgr3-nx: RR6 sub_82256248 (struct)
BANJO_RENUT_HOOK(sub_8202EBF8, SetRenderStateHook<68>);  // pgr3-nx gw: gw.xex's twin of sub_823CC6C0
BANJO_RENUT_HOOK(sub_823CC6F0, SetRenderStateHook<69>);  // D3DDevice_SetRenderState_Wrap9  // rr6-nx: the game's state table; Katamari 824DCC00  // pgr3-nx: RR6 sub_82256278 (struct)
BANJO_RENUT_HOOK(sub_8202EC28, SetRenderStateHook<69>);  // pgr3-nx gw: gw.xex's twin of sub_823CC6F0
BANJO_RENUT_HOOK(sub_823CC720, SetRenderStateHook<70>);  // D3DDevice_SetRenderState_Wrap10  // rr6-nx: the game's state table; Katamari 824DCC28  // pgr3-nx: RR6 sub_822562A8 (struct)
BANJO_RENUT_HOOK(sub_8202EC58, SetRenderStateHook<70>);  // pgr3-nx gw: gw.xex's twin of sub_823CC720
BANJO_RENUT_HOOK(sub_823CC750, SetRenderStateHook<71>);  // D3DDevice_SetRenderState_Wrap11  // rr6-nx: the game's state table; Katamari 824DCC50  // pgr3-nx: RR6 sub_822562D8 (struct)
BANJO_RENUT_HOOK(sub_8202EC88, SetRenderStateHook<71>);  // pgr3-nx gw: gw.xex's twin of sub_823CC750
BANJO_RENUT_HOOK(sub_823CC780, SetRenderStateHook<72>);  // D3DDevice_SetRenderState_Wrap12  // rr6-nx: the game's state table; Katamari 824DCC78  // pgr3-nx: RR6 sub_82256308 (struct)
BANJO_RENUT_HOOK(sub_8202ECB8, SetRenderStateHook<72>);  // pgr3-nx gw: gw.xex's twin of sub_823CC780
BANJO_RENUT_HOOK(sub_823CC7B0, SetRenderStateHook<73>);  // D3DDevice_SetRenderState_Wrap13  // rr6-nx: the game's state table; Katamari 824DCCA0  // pgr3-nx: RR6 sub_82256338 (struct)
BANJO_RENUT_HOOK(sub_8202ECE8, SetRenderStateHook<73>);  // pgr3-nx gw: gw.xex's twin of sub_823CC7B0
BANJO_RENUT_HOOK(sub_823CC7E0, SetRenderStateHook<74>);  // D3DDevice_SetRenderState_Wrap14  // rr6-nx: the game's state table; Katamari 824DCCC8  // pgr3-nx: RR6 sub_82256368 (struct)
BANJO_RENUT_HOOK(sub_8202ED18, SetRenderStateHook<74>);  // pgr3-nx gw: gw.xex's twin of sub_823CC7E0
BANJO_RENUT_HOOK(sub_823CC810, SetRenderStateHook<75>);  // D3DDevice_SetRenderState_Wrap15  // rr6-nx: the game's state table; Katamari 824DCCF0  // pgr3-nx: RR6 sub_82256398 (struct)
BANJO_RENUT_HOOK(sub_8202ED48, SetRenderStateHook<75>);  // pgr3-nx gw: gw.xex's twin of sub_823CC810
BANJO_RENUT_HOOK(sub_823CC8F8, SetRenderStateHook<76>);  // D3DDevice_SetRenderState_ViewportEnable  // rr6-nx: the game's state table; Katamari 824DCE10  // pgr3-nx: RR6 sub_82256480 (addrmask)
BANJO_RENUT_HOOK(sub_8202EE30, SetRenderStateHook<76>);  // pgr3-nx gw: gw.xex's twin of sub_823CC8F8
BANJO_RENUT_HOOK(sub_823CC958, SetRenderStateHook<77>);  // D3DDevice_SetRenderState_HighPrecisionBlendEnable  // rr6-nx: the game's state table; Katamari 824DCE60  // pgr3-nx: RR6 sub_822564E0 (state table row)
BANJO_RENUT_HOOK(sub_8202EE90, SetRenderStateHook<77>);  // pgr3-nx gw: gw.xex's twin of sub_823CC958
BANJO_RENUT_HOOK(sub_823CCAB8, SetRenderStateHook<78>);  // D3DDevice_SetRenderState_HighPrecisionBlendEnable1  // rr6-nx: the game's state table; Katamari 824DCF10  // pgr3-nx: RR6 sub_82256598 (state table row)
BANJO_RENUT_HOOK(sub_8202EFF0, SetRenderStateHook<78>);  // pgr3-nx gw: gw.xex's twin of sub_823CCAB8
BANJO_RENUT_HOOK(sub_823CCC18, SetRenderStateHook<79>);  // D3DDevice_SetRenderState_HighPrecisionBlendEnable2  // rr6-nx: the game's state table; Katamari 824DCFC0  // pgr3-nx: RR6 sub_82256650 (state table row)
BANJO_RENUT_HOOK(sub_8202F150, SetRenderStateHook<79>);  // pgr3-nx gw: gw.xex's twin of sub_823CCC18
BANJO_RENUT_HOOK(sub_823CCD78, SetRenderStateHook<80>);  // D3DDevice_SetRenderState_HighPrecisionBlendEnable3  // rr6-nx: the game's state table; Katamari 824DD070  // pgr3-nx: RR6 sub_82256708 (state table row)
BANJO_RENUT_HOOK(sub_8202F2B0, SetRenderStateHook<80>);  // pgr3-nx gw: gw.xex's twin of sub_823CCD78
BANJO_RENUT_HOOK(sub_823CCF68, SetRenderStateHook<81>);  // D3DDevice_SetRenderState_HalfPixelOffset  // rr6-nx: the game's state table; Katamari 824DD1C8  // pgr3-nx: RR6 sub_82256850 (struct)
BANJO_RENUT_HOOK(sub_8202F4A0, SetRenderStateHook<81>);  // pgr3-nx gw: gw.xex's twin of sub_823CCF68
BANJO_RENUT_HOOK(sub_823CCFA0, SetRenderStateHook<82>);  // D3DDevice_SetRenderState_PrimitiveResetEnable  // rr6-nx: the game's state table; Katamari 824DD200  // pgr3-nx: RR6 sub_82256888 (struct)
BANJO_RENUT_HOOK(sub_8202F4D8, SetRenderStateHook<82>);  // pgr3-nx gw: gw.xex's twin of sub_823CCFA0
BANJO_RENUT_HOOK(sub_823CCFD8, SetRenderStateHook<83>);  // D3DDevice_SetRenderState_PrimitiveResetIndex  // rr6-nx: the game's state table; Katamari 824DD230  // pgr3-nx: RR6 sub_822568C0 (struct)
BANJO_RENUT_HOOK(sub_8202F510, SetRenderStateHook<83>);  // pgr3-nx gw: gw.xex's twin of sub_823CCFD8
BANJO_RENUT_HOOK(sub_823CD000, SetRenderStateHook<84>);  // D3DDevice_SetRenderState_AlphaToMaskEnable  // rr6-nx: the game's state table; Katamari 824DD258  // pgr3-nx: RR6 sub_822568E8 (struct)
BANJO_RENUT_HOOK(sub_8202F538, SetRenderStateHook<84>);  // pgr3-nx gw: gw.xex's twin of sub_823CD000
BANJO_RENUT_HOOK(sub_823CD038, SetRenderStateHook<85>);  // D3DDevice_SetRenderState_AlphaToMaskOffsets  // rr6-nx: the game's state table; Katamari 824DD288  // pgr3-nx: RR6 sub_82256920 (struct)
BANJO_RENUT_HOOK(sub_8202F570, SetRenderStateHook<85>);  // pgr3-nx gw: gw.xex's twin of sub_823CD038
BANJO_RENUT_HOOK(sub_823CD078, SetRenderStateHook<86>);  // D3DDevice_SetRenderState_GuardBand_X  // rr6-nx: the game's state table; Katamari 824DD2C0  // pgr3-nx: RR6 sub_82256960 (struct)
BANJO_RENUT_HOOK(sub_8202F5B0, SetRenderStateHook<86>);  // pgr3-nx gw: gw.xex's twin of sub_823CD078
BANJO_RENUT_HOOK(sub_823CD0A8, SetRenderStateHook<87>);  // D3DDevice_SetRenderState_GuardBand_Y  // rr6-nx: the game's state table; Katamari 824DD2F0  // pgr3-nx: RR6 sub_82256990 (struct)
BANJO_RENUT_HOOK(sub_8202F5E0, SetRenderStateHook<87>);  // pgr3-nx gw: gw.xex's twin of sub_823CD0A8
BANJO_RENUT_HOOK(sub_823CD0D8, SetRenderStateHook<88>);  // D3DDevice_SetRenderState_DiscardBand_X  // rr6-nx: the game's state table; Katamari 824DD320  // pgr3-nx: RR6 sub_822569C0 (struct)
BANJO_RENUT_HOOK(sub_8202F610, SetRenderStateHook<88>);  // pgr3-nx gw: gw.xex's twin of sub_823CD0D8
BANJO_RENUT_HOOK(sub_823CD108, SetRenderStateHook<89>);  // D3DDevice_SetRenderState_DiscardBand_Y  // rr6-nx: the game's state table; Katamari 824DD348  // pgr3-nx: RR6 sub_822569F0 (struct)
BANJO_RENUT_HOOK(sub_8202F640, SetRenderStateHook<89>);  // pgr3-nx gw: gw.xex's twin of sub_823CD108
BANJO_RENUT_HOOK(sub_823CD138, SetRenderStateHook<90>);  // D3DDevice_SetRenderState_HiStencilEnable  // rr6-nx: the game's state table; Katamari 824DD410  // pgr3-nx: RR6 sub_82256A20 (struct)
BANJO_RENUT_HOOK(sub_8202F670, SetRenderStateHook<90>);  // pgr3-nx gw: gw.xex's twin of sub_823CD138
BANJO_RENUT_HOOK(sub_823CD170, SetRenderStateHook<91>);  // D3DDevice_SetRenderState_HiStencilWriteEnable  // rr6-nx: the game's state table; Katamari 824DD440  // pgr3-nx: RR6 sub_82256A58 (struct)
BANJO_RENUT_HOOK(sub_8202F6A8, SetRenderStateHook<91>);  // pgr3-nx gw: gw.xex's twin of sub_823CD170
BANJO_RENUT_HOOK(sub_823CD1A8, SetRenderStateHook<92>);  // D3DDevice_SetRenderState_HiStencilFunc  // rr6-nx: the game's state table; Katamari 824DD470  // pgr3-nx: RR6 sub_82256A90 (struct)
BANJO_RENUT_HOOK(sub_8202F6E0, SetRenderStateHook<92>);  // pgr3-nx gw: gw.xex's twin of sub_823CD1A8
BANJO_RENUT_HOOK(sub_823CD1E0, SetRenderStateHook<93>);  // D3DDevice_SetRenderState_HiStencilRef  // rr6-nx: the game's state table; Katamari 824DD4A0  // pgr3-nx: RR6 sub_82256AC8 (struct)
BANJO_RENUT_HOOK(sub_8202F718, SetRenderStateHook<93>);  // pgr3-nx gw: gw.xex's twin of sub_823CD1E0
BANJO_RENUT_HOOK(sub_823CD208, SetRenderStateHook<94>);  // D3DDevice_SetRenderState_PresentInterval  // rr6-nx: the game's state table; Katamari 824DD4C0  // pgr3-nx: RR6 sub_82256AF0 (state table row)
BANJO_RENUT_HOOK(sub_8202F740, SetRenderStateHook<94>);  // pgr3-nx gw: gw.xex's twin of sub_823CD208
BANJO_RENUT_HOOK(sub_823CD218, SetRenderStateHook<95>);  // D3DDevice_SetRenderState_PresentImmediateThreshold  // rr6-nx: the game's state table; Katamari 824DD4D0  // pgr3-nx: RR6 sub_82256B00 (struct)
BANJO_RENUT_HOOK(sub_8202F750, SetRenderStateHook<95>);  // pgr3-nx gw: gw.xex's twin of sub_823CD218
BANJO_RENUT_UNHOOKED_HOOK(unlinked_824DD378, SetRenderStateHook<96>);  // D3DDevice_SetRenderState_HiZEnable  // rr6-nx: not hooked in this XDK; Katamari 824DD378
BANJO_RENUT_UNHOOKED_HOOK(unlinked_824DD3A8, SetRenderStateHook<97>);  // D3DDevice_SetRenderState_HiZWriteEnable  // rr6-nx: not hooked in this XDK; Katamari 824DD3A8
BANJO_RENUT_UNHOOKED_HOOK(unlinked_824DC220, SetRenderStateHook<98>);  // D3DDevice_SetRenderState_LastPixel  // rr6-nx: not hooked in this XDK; Katamari 824DC220
BANJO_RENUT_UNHOOKED_HOOK(unlinked_824DC258, SetRenderStateHook<99>);  // D3DDevice_SetRenderState_LineWidth  // rr6-nx: not hooked in this XDK; Katamari 824DC258
BANJO_RENUT_UNHOOKED_HOOK(unlinked_824DC2C8, SetRenderStateHook<100>);  // D3DDevice_SetRenderState_Buffer2Frames  // rr6-nx: not hooked in this XDK; Katamari 824DC2C8

// Sampler states, by their index in N&B's table (off_82E50BD0).
BANJO_RENUT_HOOK(sub_823CD828, SetSamplerStateHook<0>);  // D3DDevice_SetSamplerState_AddressU  // rr6-nx: the game's state table; Katamari 824DDC30  // pgr3-nx: RR6 sub_82257110 (struct)
BANJO_RENUT_HOOK(sub_8202FD60, SetSamplerStateHook<0>);  // pgr3-nx gw: gw.xex's twin of sub_823CD828
BANJO_RENUT_HOOK(sub_823CD878, SetSamplerStateHook<1>);  // D3DDevice_SetSamplerState_AddressV  // rr6-nx: the game's state table; Katamari 824DDC80  // pgr3-nx: RR6 sub_82257160 (struct)
BANJO_RENUT_HOOK(sub_8202FDB0, SetSamplerStateHook<1>);  // pgr3-nx gw: gw.xex's twin of sub_823CD878
BANJO_RENUT_HOOK(sub_823CD8C8, SetSamplerStateHook<2>);  // D3DDevice_SetSamplerState_AddressW  // rr6-nx: the game's state table; Katamari 824DDCD0  // pgr3-nx: RR6 sub_822571B0 (struct)
BANJO_RENUT_HOOK(sub_8202FE00, SetSamplerStateHook<2>);  // pgr3-nx gw: gw.xex's twin of sub_823CD8C8
BANJO_RENUT_HOOK(sub_823CD7B8, SetSamplerStateHook<3>);  // D3DDevice_SetSamplerState_BorderColor  // rr6-nx: the game's state table; Katamari 824DDBC0  // pgr3-nx: RR6 sub_822570A0 (struct)
BANJO_RENUT_HOOK(sub_8202FCF0, SetSamplerStateHook<3>);  // pgr3-nx gw: gw.xex's twin of sub_823CD7B8
BANJO_RENUT_HOOK(sub_823CD348, SetSamplerStateHook<4>);  // D3DDevice_SetSamplerState_MagFilter  // rr6-nx: the game's state table; Katamari 824DD680  // pgr3-nx: RR6 sub_82256C30 (struct)
BANJO_RENUT_HOOK(sub_8202F880, SetSamplerStateHook<4>);  // pgr3-nx gw: gw.xex's twin of sub_823CD348
BANJO_RENUT_HOOK(sub_823CD238, SetSamplerStateHook<5>);  // D3DDevice_SetSamplerState_MinFilter  // rr6-nx: the game's state table; Katamari 824DD4F0  // pgr3-nx: RR6 sub_82256B20 (struct)
BANJO_RENUT_HOOK(sub_8202F770, SetSamplerStateHook<5>);  // pgr3-nx gw: gw.xex's twin of sub_823CD238
BANJO_RENUT_HOOK(sub_823CD450, SetSamplerStateHook<6>);  // D3DDevice_SetSamplerState_MipFilter  // rr6-nx: the game's state table; Katamari 824DD810  // pgr3-nx: RR6 sub_82256D38 (struct)
BANJO_RENUT_HOOK(sub_8202F988, SetSamplerStateHook<6>);  // pgr3-nx gw: gw.xex's twin of sub_823CD450
BANJO_RENUT_HOOK(sub_823CD618, SetSamplerStateHook<7>);  // D3DDevice_SetSamplerState_MipMapLodBias  // rr6-nx: the game's state table; Katamari 824DDA20  // pgr3-nx: RR6 sub_82256F00 (struct)
BANJO_RENUT_HOOK(sub_8202FB50, SetSamplerStateHook<7>);  // pgr3-nx gw: gw.xex's twin of sub_823CD618
BANJO_RENUT_HOOK(sub_823CD6B8, SetSamplerStateHook<8>);  // D3DDevice_SetSamplerState_MaxMipLevel  // rr6-nx: the game's state table; Katamari 824DDAC0  // pgr3-nx: RR6 sub_82256FA0 (struct)
BANJO_RENUT_HOOK(sub_8202FBF0, SetSamplerStateHook<8>);  // pgr3-nx gw: gw.xex's twin of sub_823CD6B8
BANJO_RENUT_HOOK(sub_823CD4F8, SetSamplerStateHook<9>);  // D3DDevice_SetSamplerState_MaxAnisotropy  // rr6-nx: the game's state table; Katamari 824DD900  // pgr3-nx: RR6 sub_82256DE0 (struct)
BANJO_RENUT_HOOK(sub_8202FA30, SetSamplerStateHook<9>);  // pgr3-nx gw: gw.xex's twin of sub_823CD4F8
BANJO_RENUT_HOOK(sub_823CD408, SetSamplerStateHook<10>);  // D3DDevice_SetSamplerState_MagFilterZ  // rr6-nx: the game's state table; Katamari 824DD778  // pgr3-nx: RR6 sub_82256CF0 (struct)
BANJO_RENUT_HOOK(sub_8202F940, SetSamplerStateHook<10>);  // pgr3-nx gw: gw.xex's twin of sub_823CD408
BANJO_RENUT_HOOK(sub_823CD2F8, SetSamplerStateHook<11>);  // D3DDevice_SetSamplerState_MinFilterZ  // rr6-nx: the game's state table; Katamari 824DD5E8  // pgr3-nx: RR6 sub_82256BE0 (struct)
BANJO_RENUT_HOOK(sub_8202F830, SetSamplerStateHook<11>);  // pgr3-nx gw: gw.xex's twin of sub_823CD2F8
BANJO_RENUT_HOOK(sub_823CD4A8, SetSamplerStateHook<12>);  // D3DDevice_SetSamplerState_SeparateZFilterEnable  // rr6-nx: the game's state table; Katamari 824DD868  // pgr3-nx: RR6 sub_82256D90 (struct)
BANJO_RENUT_HOOK(sub_8202F9E0, SetSamplerStateHook<12>);  // pgr3-nx gw: gw.xex's twin of sub_823CD4A8
BANJO_RENUT_HOOK(sub_823CD738, SetSamplerStateHook<13>);  // D3DDevice_SetSamplerState_MinMipLevel  // rr6-nx: the game's state table; Katamari 824DDB40  // pgr3-nx: RR6 sub_82257020 (struct)
BANJO_RENUT_HOOK(sub_8202FC70, SetSamplerStateHook<13>);  // pgr3-nx gw: gw.xex's twin of sub_823CD738
BANJO_RENUT_HOOK(sub_823CD918, SetSamplerStateHook<14>);  // D3DDevice_SetSamplerState_TrilinearThreshold  // rr6-nx: the game's state table; Katamari 824DDD20  // pgr3-nx: RR6 sub_82257200 (struct)
BANJO_RENUT_HOOK(sub_8202FE50, SetSamplerStateHook<14>);  // pgr3-nx gw: gw.xex's twin of sub_823CD918
BANJO_RENUT_HOOK(sub_823CD570, SetSamplerStateHook<15>);  // D3DDevice_SetSamplerState_AnisotropyBias  // rr6-nx: the game's state table; Katamari 824DD978  // pgr3-nx: RR6 sub_82256E58 (struct)
BANJO_RENUT_HOOK(sub_8202FAA8, SetSamplerStateHook<15>);  // pgr3-nx gw: gw.xex's twin of sub_823CD570
BANJO_RENUT_HOOK(sub_823CD970, SetSamplerStateHook<16>);  // D3DDevice_SetSamplerState_HGradientExpBias  // rr6-nx: the game's state table; Katamari 824DDD78  // pgr3-nx: RR6 sub_82257258 (struct)
BANJO_RENUT_HOOK(sub_8202FEA8, SetSamplerStateHook<16>);  // pgr3-nx gw: gw.xex's twin of sub_823CD970
BANJO_RENUT_HOOK(sub_823CD9C8, SetSamplerStateHook<17>);  // D3DDevice_SetSamplerState_VGradientExpBias  // rr6-nx: the game's state table; Katamari 824DDDD0  // pgr3-nx: RR6 sub_822572B0 (struct)
BANJO_RENUT_HOOK(sub_8202FF00, SetSamplerStateHook<17>);  // pgr3-nx gw: gw.xex's twin of sub_823CD9C8
BANJO_RENUT_HOOK(sub_823CDA20, SetSamplerStateHook<18>);  // D3DDevice_SetSamplerState_WhiteBorderColorW  // rr6-nx: the game's state table; Katamari 824DDE28  // pgr3-nx: RR6 sub_82257308 (struct)
BANJO_RENUT_HOOK(sub_8202FF58, SetSamplerStateHook<18>);  // pgr3-nx gw: gw.xex's twin of sub_823CDA20
BANJO_RENUT_HOOK(sub_823CDA78, SetSamplerStateHook<19>);  // D3DDevice_SetSamplerState_PointBorderEnable  // rr6-nx: the game's state table; Katamari 824DDE80  // pgr3-nx: RR6 sub_82257360 (struct)
BANJO_RENUT_HOOK(sub_8202FFB0, SetSamplerStateHook<19>);  // pgr3-nx gw: gw.xex's twin of sub_823CDA78

BANJO_RENUT_HOOK(sub_823D3890, Rr6SetTexture);  // D3DDevice_SetTexture  // rr6-nx: Zuma pair of sub_8212A900; 51 sites; the game's texture, on its shadow; Katamari 824D2640  // pgr3-nx: RR6 sub_822530A8 (struct)
BANJO_RENUT_HOOK(sub_82035C80, Rr6SetTexture);  // pgr3-nx gw: gw.xex's twin of sub_823D3890
BANJO_RENUT_UNHOOKED_HOOK(unlinked_824A3D40, D3DDevice_SetTexture_hook);  // D3DDevice_SetTexture_Inline  // rr6-nx: not hooked in this XDK; Katamari 824A3D40
BANJO_RENUT_HOOK(sub_823CDD90, Rr6SetStreamSource);  // D3DDevice_SetStreamSource  // rr6-nx: Zuma pair; 11 sites; keeps a reference, as this XDK does; Katamari 824DDFE0  // pgr3-nx: RR6 sub_822576F8 (struct)
BANJO_RENUT_HOOK(sub_820302C8, Rr6SetStreamSource);  // pgr3-nx gw: gw.xex's twin of sub_823CDD90
BANJO_RENUT_HOOK(sub_823CDE30, Rr6SetIndices);  // D3DDevice_SetIndices  // rr6-nx: stored at +12532, the old released; 7 sites; Katamari 824DE188  // pgr3-nx: RR6 sub_82257798 (struct)
BANJO_RENUT_HOOK(sub_823CA9D8, Rr6SetVertexDeclaration);  // D3DDevice_SetVertexDeclaration  // rr6-nx: Zuma pair; 47 sites; keeps a reference; Katamari 824D4B48  // pgr3-nx: RR6 sub_8224F018 (struct)
BANJO_RENUT_HOOK(sub_82033C40, Rr6SetVertexDeclaration);  // pgr3-nx gw: gw.xex's twin of sub_823CA9D8
BANJO_RENUT_HOOK(sub_823CDBA0, D3DDevice_SetViewport_hook);  // D3DDevice_SetViewport  // rr6-nx: writes the 6 words at +12808 and the viewport floats; 3 sites; Katamari 824DE730  // pgr3-nx: RR6 sub_82257488 (D3DDevice_SetViewport by token alignment 0.874)
BANJO_RENUT_HOOK(sub_820300D8, D3DDevice_SetViewport_hook);  // pgr3-nx gw: gw.xex's twin of sub_823CDBA0
BANJO_RENUT_UNHOOKED_HOOK(unlinked_824DE4B8, D3D_SetViewport_hook);  // D3D_SetViewport  // rr6-nx: not hooked in this XDK; Katamari 824DE4B8
BANJO_RENUT_UNHOOKED_HOOK(unlinked_824DDEE0, D3DDevice_SetScissorRect_hook);  // D3DDevice_SetScissorRect  // rr6-nx: not hooked in this XDK; Katamari 824DDEE0
BANJO_RENUT_UNHOOKED_HOOK(unlinked_824DB8C8, D3D_SetSurfaceClip_hook);  // D3D_SetSurfaceClip  // rr6-nx: not hooked in this XDK; Katamari 824DB8C8
BANJO_RENUT_HOOK(sub_823CE288, Rr6SetRenderTarget);  // D3DDevice_SetRenderTarget  // rr6-nx: (dev, index, surface); 7 sites; the bind count in Common, on the surface's shadow; Katamari 824DE868  // pgr3-nx: RR6 sub_82257C78 (D3DDevice_SetRenderTarget by token alignment 0.862)
// pgr3-nx (2026-12-01, diagnostic for Geometry Wars' 16x64 target): gw.xex's twin of sub_823CE288, raw, so the first
// binds of an object Renut did not record also log their caller.
BANJO_RENUT_HOOK_RAW(sub_820307E8) {
  const u32 surface = ctx.r5.u32;
  static std::atomic<int> logged{0};
  if (surface && surface < 0xA0000000u && logged.fetch_add(1) < 8)  // the game's own headers (Renut's records: 0xBB...)
    RGPU_INFO("[pgr3 gw] SetRenderTarget({}, {:08X}) from lr {:08X}", ctx.r4.u32, surface, u32(ctx.lr));
  Rr6SetRenderTarget(ctx.r3.u32, ctx.r4.u32, surface);
}
BANJO_RENUT_HOOK(sub_823CE620, Rr6SetDepthStencil);  // D3DDevice_SetDepthStencilSurface  // rr6-nx: (dev, surface); 11 sites; Katamari 824DEBD0  // pgr3-nx: RR6 sub_82257FE0 (D3DDevice_SetDepthStencilSurface by token alignment 0.867)
BANJO_RENUT_HOOK(sub_82030B80, Rr6SetDepthStencil);  // pgr3-nx gw: gw.xex's twin of sub_823CE620
BANJO_RENUT_UNHOOKED_HOOK(unlinked_824DE7D0, D3D_SetSurfaceInfo_hook);  // D3D_SetSurfaceInfo  // rr6-nx: not hooked in this XDK; Katamari 824DE7D0
// pgr3-nx (2026-12-01): XDK 2.0.2099's SetPredication sub_823D84D8(device, mask) (Katamari's sub_824EFA58 by shape,
// 0.56: the mask stored, the predication packet 0xC0015000 written to the ring); the game calls it between its tiles.
BANJO_RENUT_HOOK(sub_823D84D8, D3DDevice_SetPredication_hook);  // D3DDevice_SetPredication  // pgr3-nx
// pgr3-nx (2026-12-01): XDK 2099 setters the game calls that write the 2099 device's layout (found by the 3D front
// end's zero-width scissor and stray window offset): SetScissorRect (Katamari's 824DDEE0 by shape; it wrote +0x3220
// and +0x2D04), the boolean constants (above), the ring's float constants (above).
BANJO_RENUT_HOOK(sub_823CDAD8, D3DDevice_SetScissorRect_hook);  // D3DDevice_SetScissorRect  // pgr3-nx
BANJO_RENUT_HOOK(sub_82030010, D3DDevice_SetScissorRect_hook);  // pgr3-nx gw: gw.xex's twin of sub_823CDAD8
BANJO_RENUT_HOOK(sub_823CA040, D3DDevice_SetPixelShaderConstantB_hook);  // D3DDevice_SetPixelShaderConstantB (2099)  // pgr3-nx
BANJO_RENUT_HOOK(sub_823D8E08, Pgr3BeginShaderConstantF4_hook);  // the ring's SET_CONSTANT (2099)  // pgr3-nx
BANJO_RENUT_HOOK(sub_820305A0, Pgr3SetBlendState_hook);  // D3DDevice_SetBlendState  // pgr3-nx gw: gw.xex only
// pgr3-nx (2026-12-01): gw.xex's D3DDevice_GetRenderTarget(device, index) (2 sites; default.xex links none): it reads
// the 2099 device's render targets at +0x30F8 (2099's SetRenderTarget stores there: `addi r11,r28,3134`; Renut keeps
// its texture slots there). First taken for GetTexture: the game saves render target 0, draws its glow passes and puts
// it back, so a 16x64 texture became its render target and every frame went there.
BANJO_RENUT_HOOK(sub_82030368, Rr6GetRenderTarget);  // D3DDevice_GetRenderTarget  // pgr3-nx gw: gw.xex only
BANJO_RENUT_UNHOOKED_HOOK(unlinked_824EFA58, D3DDevice_SetPredication_hook);  // D3DDevice_SetPredication  // rr6-nx: not hooked in this XDK; Katamari 824EFA58
BANJO_RENUT_UNHOOKED_HOOK_SHARED(unlinked_826411C0, D3DDevice_SetCommandBufferPredication_hook);  // D3DDevice_SetCommandBufferPredication  // rr6-nx: not hooked in this XDK; Katamari 826411C0
BANJO_RENUT_HOOK(sub_823CA760, Pgr3SetShaderGPRAllocation_hook);  // pgr3-nx: flags 0 (above);  // D3DDevice_SetShaderGPRAllocation  // rr6-nx: Feeding Frenzy pair of sub_820B6258, register 0x0D00 (imm 3328); 3 sites; Katamari 824D4CD8  // pgr3-nx: RR6 sub_8224EDA0 (struct)
BANJO_RENUT_HOOK(sub_820339C8, Pgr3SetShaderGPRAllocation_hook);  // pgr3-nx gw: gw.xex's twin of sub_823CA760
BANJO_RENUT_UNHOOKED_HOOK(unlinked_824D3FE0, D3D_CleanupGprAllocationSetup_hook);  // D3D_CleanupGprAllocationSetup  // rr6-nx: not hooked in this XDK; Katamari 824D3FE0
BANJO_RENUT_UNHOOKED_HOOK(unlinked_824E67C8, D3DDevice_SetScreenExtentQueryMode_hook);  // D3DDevice_SetScreenExtentQueryMode  // rr6-nx: not hooked in this XDK; Katamari 824E67C8
BANJO_RENUT_UNHOOKED_HOOK(unlinked_824D0488, D3DDevice_UnsetAll_hook);  // D3DDevice_UnsetAll  // rr6-nx: not hooked in this XDK; Katamari 824D0488
BANJO_RENUT_UNHOOKED_HOOK(unlinked_824DE3C0, D3D_ResetAllState_hook);  // D3D_ResetAllState  // rr6-nx: not hooked in this XDK; Katamari 824DE3C0
BANJO_RENUT_UNHOOKED_HOOK_SHARED(unlinked_82634B90, D3D_InvalidateConstants_hook);  // D3D_InvalidateConstants  // rr6-nx: not hooked in this XDK; Katamari 82634B90
// rr6-nx (2026-11-02): paired by hand. The game's own spun on device+0x28FC with no yield, a render state on Renut's device.
BANJO_RENUT_HOOK(sub_823D1420, D3DDevice_BlockUntilIdle_hook);  // D3DDevice_BlockUntilIdle  // pgr3-nx: RR6 sub_8225B828 (struct)
BANJO_RENUT_HOOK(sub_82038848, D3DDevice_BlockUntilIdle_hook);  // pgr3-nx gw: gw.xex's twin of sub_823D1420
// Through a thunk (j_D3DDevice_SetRenderTarget 0x82636EC8).
BANJO_RENUT_UNHOOKED_HOOK(unlinked_82636EC8, D3DDevice_SetRenderTarget_hook);  // D3DDevice_SetRenderTarget_Thunk  // rr6-nx: not hooked in this XDK; Katamari 82636EC8
BANJO_RENUT_UNHOOKED_HOOK(unlinked_82257818, Rr6GetRenderTarget);  // D3DDevice_GetRenderTarget  // rr6-nx: 18 instructions, AddRef; the game's surface back from its shadow; Katamari 82636ED0  // pgr3-nx: not linked in this game (RR6 sub_82257818)
BANJO_RENUT_UNHOOKED_HOOK(unlinked_82257860, Rr6GetDepthStencil);  // D3DDevice_GetDepthStencilSurface  // rr6-nx: +12552, AddRef; Katamari 82636F10  // pgr3-nx: not linked in this game (RR6 sub_82257860)
BANJO_RENUT_UNHOOKED_HOOK(unlinked_82636E40, D3DDevice_GetStreamSource_hook);  // D3DDevice_GetStreamSource  // rr6-nx: not hooked in this XDK; Katamari 82636E40
BANJO_RENUT_UNHOOKED_HOOK(unlinked_822576D0, D3DDevice_GetViewport_hook);  // D3DDevice_GetViewport  // rr6-nx: copies 6 words from +12808; 6 sites; Katamari 82244B18  // pgr3-nx: not linked in this game (RR6 sub_822576D0)
BANJO_RENUT_HOOK(sub_823CDFD0, D3DDevice_SetClipPlane_hook);  // D3DDevice_SetClipPlane  // rr6-nx: four floats at register 1480; 1 site; Katamari 826370E8  // pgr3-nx: RR6 sub_822579C0 (struct)
BANJO_RENUT_HOOK(sub_820304D0, D3DDevice_SetClipPlane_hook);  // pgr3-nx gw: gw.xex's twin of sub_823CDFD0
BANJO_RENUT_UNHOOKED_HOOK(unlinked_82637138, D3DDevice_SetVertexFetchConstant_hook);  // D3DDevice_SetVertexFetchConstant  // rr6-nx: not hooked in this XDK; Katamari 82637138
BANJO_RENUT_UNHOOKED_HOOK(unlinked_824D4470, D3DDevice_SetVertexShaderConstantB_hook);  // D3DDevice_SetVertexShaderConstantB  // rr6-nx: not hooked in this XDK; Katamari 824D4470
BANJO_RENUT_UNHOOKED_HOOK(unlinked_824D44D0, D3DDevice_SetPixelShaderConstantB_hook);  // D3DDevice_SetPixelShaderConstantB  // rr6-nx: not hooked in this XDK; Katamari 824D44D0
BANJO_RENUT_UNHOOKED_HOOK(unlinked_826374B0, D3DDevice_SetVertexShaderConstantI_hook);  // D3DDevice_SetVertexShaderConstantI  // rr6-nx: not hooked in this XDK; Katamari 826374B0
BANJO_RENUT_UNHOOKED_HOOK(unlinked_82637500, D3DDevice_SetPixelShaderConstantI_hook);  // D3DDevice_SetPixelShaderConstantI  // rr6-nx: not hooked in this XDK; Katamari 82637500
BANJO_RENUT_UNHOOKED_HOOK(unlinked_8263ED90, D3DDevice_EndIndexedVertices_hook);  // D3DDevice_EndIndexedVertices  // rr6-nx: not hooked in this XDK; Katamari 8263ED90

// Render state getters, by their index in N&B's table (off_82E506F0, field 0).
BANJO_RENUT_HOOK(sub_823CBCF8, GetRenderStateHook<10>);  // D3DDevice_GetRenderState_ZEnable  // rr6-nx: the game's state table; Katamari 824DC330  // pgr3-nx: RR6 sub_82255880 (struct)
BANJO_RENUT_HOOK(sub_8202E230, GetRenderStateHook<10>);  // pgr3-nx gw: gw.xex's twin of sub_823CBCF8
BANJO_RENUT_HOOK(sub_823CBD70, GetRenderStateHook<11>);  // D3DDevice_GetRenderState_ZFunc  // rr6-nx: the game's state table; Katamari 824DC390  // pgr3-nx: RR6 sub_822558F8 (struct)
BANJO_RENUT_HOOK(sub_8202E2A8, GetRenderStateHook<11>);  // pgr3-nx gw: gw.xex's twin of sub_823CBD70
BANJO_RENUT_HOOK(sub_823CBD28, GetRenderStateHook<12>);  // D3DDevice_GetRenderState_ZWriteEnable  // rr6-nx: the game's state table; Katamari 824DC358  // pgr3-nx: RR6 sub_822558B0 (struct)
BANJO_RENUT_HOOK(sub_8202E260, GetRenderStateHook<12>);  // pgr3-nx gw: gw.xex's twin of sub_823CBD28
BANJO_RENUT_HOOK(sub_823CB620, GetRenderStateHook<13>);  // D3DDevice_GetRenderState_FillMode  // rr6-nx: the game's state table; Katamari 824DBBF8  // pgr3-nx: RR6 sub_822551A8 (struct)
BANJO_RENUT_HOOK(sub_8202DB58, GetRenderStateHook<13>);  // pgr3-nx gw: gw.xex's twin of sub_823CB620
BANJO_RENUT_HOOK(sub_823CB5E8, GetRenderStateHook<14>);  // D3DDevice_GetRenderState_CullMode  // rr6-nx: the game's state table; Katamari 824DBBC8  // pgr3-nx: RR6 sub_82255170 (struct)
BANJO_RENUT_HOOK(sub_8202DB20, GetRenderStateHook<14>);  // pgr3-nx gw: gw.xex's twin of sub_823CB5E8
BANJO_RENUT_HOOK(sub_823CB708, GetRenderStateHook<15>);  // D3DDevice_GetRenderState_AlphaBlendEnable  // rr6-nx: the game's state table; Katamari 824DBCC0  // pgr3-nx: RR6 sub_82255290 (struct)
BANJO_RENUT_HOOK(sub_8202DC40, GetRenderStateHook<15>);  // pgr3-nx gw: gw.xex's twin of sub_823CB708
BANJO_RENUT_HOOK(sub_823CBAD8, GetRenderStateHook<16>);  // D3DDevice_GetRenderState_SeparateAlphaBlendEnable  // rr6-nx: the game's state table; Katamari 824DC058  // pgr3-nx: RR6 sub_82255660 (struct)
BANJO_RENUT_HOOK(sub_8202E010, GetRenderStateHook<16>);  // pgr3-nx gw: gw.xex's twin of sub_823CBAD8
BANJO_RENUT_HOOK(sub_823CBC30, GetRenderStateHook<17>);  // D3DDevice_GetRenderState_BlendFactor  // rr6-nx: the game's state table; Katamari 824DC1A0  // pgr3-nx: RR6 sub_822557B8 (struct)
BANJO_RENUT_HOOK(sub_8202E168, GetRenderStateHook<17>);  // pgr3-nx gw: gw.xex's twin of sub_823CBC30
BANJO_RENUT_HOOK(sub_823CB838, GetRenderStateHook<18>);  // D3DDevice_GetRenderState_SrcBlend  // rr6-nx: the game's state table; Katamari 824DBDE0  // pgr3-nx: RR6 sub_822553C0 (struct)
BANJO_RENUT_HOOK(sub_8202DD70, GetRenderStateHook<18>);  // pgr3-nx gw: gw.xex's twin of sub_823CB838
BANJO_RENUT_HOOK(sub_823CB8D0, GetRenderStateHook<19>);  // D3DDevice_GetRenderState_DestBlend  // rr6-nx: the game's state table; Katamari 824DBE70  // pgr3-nx: RR6 sub_82255458 (struct)
BANJO_RENUT_HOOK(sub_8202DE08, GetRenderStateHook<19>);  // pgr3-nx gw: gw.xex's twin of sub_823CB8D0
BANJO_RENUT_HOOK(sub_823CB7A0, GetRenderStateHook<20>);  // D3DDevice_GetRenderState_BlendOp  // rr6-nx: the game's state table; Katamari 824DBD50  // pgr3-nx: RR6 sub_82255328 (struct)
BANJO_RENUT_HOOK(sub_8202DCD8, GetRenderStateHook<20>);  // pgr3-nx gw: gw.xex's twin of sub_823CB7A0
BANJO_RENUT_HOOK(sub_823CB9C0, GetRenderStateHook<21>);  // D3DDevice_GetRenderState_SrcBlendAlpha  // rr6-nx: the game's state table; Katamari 824DBF50  // pgr3-nx: RR6 sub_82255548 (struct)
BANJO_RENUT_HOOK(sub_8202DEF8, GetRenderStateHook<21>);  // pgr3-nx gw: gw.xex's twin of sub_823CB9C0
BANJO_RENUT_HOOK(sub_823CBA38, GetRenderStateHook<22>);  // D3DDevice_GetRenderState_DestBlendAlpha  // rr6-nx: the game's state table; Katamari 824DBFC0  // pgr3-nx: RR6 sub_822555C0 (struct)
BANJO_RENUT_HOOK(sub_8202DF70, GetRenderStateHook<22>);  // pgr3-nx gw: gw.xex's twin of sub_823CBA38
BANJO_RENUT_HOOK(sub_823CB948, GetRenderStateHook<23>);  // D3DDevice_GetRenderState_BlendOpAlpha  // rr6-nx: the game's state table; Katamari 824DBEE0  // pgr3-nx: RR6 sub_822554D0 (struct)
BANJO_RENUT_HOOK(sub_8202DE80, GetRenderStateHook<23>);  // pgr3-nx gw: gw.xex's twin of sub_823CB948
BANJO_RENUT_HOOK(sub_823CB668, GetRenderStateHook<24>);  // D3DDevice_GetRenderState_AlphaTestEnable  // rr6-nx: the game's state table; Katamari 824DBC30  // pgr3-nx: RR6 sub_822551F0 (struct)
BANJO_RENUT_HOOK(sub_8202DBA0, GetRenderStateHook<24>);  // pgr3-nx gw: gw.xex's twin of sub_823CB668
BANJO_RENUT_HOOK(sub_823CBB28, GetRenderStateHook<25>);  // D3DDevice_GetRenderState_AlphaRef  // rr6-nx: the game's state table; Katamari 824DC0A0  // pgr3-nx: RR6 sub_822556B0 (struct)
BANJO_RENUT_HOOK(sub_8202E060, GetRenderStateHook<25>);  // pgr3-nx gw: gw.xex's twin of sub_823CBB28
BANJO_RENUT_HOOK(sub_823CBB80, GetRenderStateHook<26>);  // D3DDevice_GetRenderState_AlphaFunc  // rr6-nx: the game's state table; Katamari 824DC0F0  // pgr3-nx: RR6 sub_82255708 (struct)
BANJO_RENUT_HOOK(sub_8202E0B8, GetRenderStateHook<26>);  // pgr3-nx gw: gw.xex's twin of sub_823CBB80
BANJO_RENUT_HOOK(sub_823CBDC8, GetRenderStateHook<27>);  // D3DDevice_GetRenderState_StencilEnable  // rr6-nx: the game's state table; Katamari 824DC3D8  // pgr3-nx: RR6 sub_82255950 (struct)
BANJO_RENUT_HOOK(sub_8202E300, GetRenderStateHook<27>);  // pgr3-nx gw: gw.xex's twin of sub_823CBDC8
BANJO_RENUT_HOOK(sub_823CBE08, GetRenderStateHook<28>);  // D3DDevice_GetRenderState_TwoSidedStencilMode  // rr6-nx: the game's state table; Katamari 824DC408  // pgr3-nx: RR6 sub_82255990 (struct)
BANJO_RENUT_HOOK(sub_8202E340, GetRenderStateHook<28>);  // pgr3-nx gw: gw.xex's twin of sub_823CBE08
BANJO_RENUT_HOOK(sub_823CBE88, GetRenderStateHook<29>);  // D3DDevice_GetRenderState_StencilFail  // rr6-nx: the game's state table; Katamari 824DC470  // pgr3-nx: RR6 sub_82255A10 (struct)
BANJO_RENUT_HOOK(sub_8202E3C0, GetRenderStateHook<29>);  // pgr3-nx gw: gw.xex's twin of sub_823CBE88
BANJO_RENUT_HOOK(sub_823CBED0, GetRenderStateHook<30>);  // D3DDevice_GetRenderState_StencilZFail  // rr6-nx: the game's state table; Katamari 824DC4A8  // pgr3-nx: RR6 sub_82255A58 (struct)
BANJO_RENUT_HOOK(sub_8202E408, GetRenderStateHook<30>);  // pgr3-nx gw: gw.xex's twin of sub_823CBED0
BANJO_RENUT_HOOK(sub_823CBF08, GetRenderStateHook<31>);  // D3DDevice_GetRenderState_StencilPass  // rr6-nx: the game's state table; Katamari 824DC4D8  // pgr3-nx: RR6 sub_82255A90 (struct)
BANJO_RENUT_HOOK(sub_8202E440, GetRenderStateHook<31>);  // pgr3-nx gw: gw.xex's twin of sub_823CBF08
BANJO_RENUT_HOOK(sub_823CBE40, GetRenderStateHook<32>);  // D3DDevice_GetRenderState_StencilFunc  // rr6-nx: the game's state table; Katamari 824DC438  // pgr3-nx: RR6 sub_822559C8 (struct)
BANJO_RENUT_HOOK(sub_8202E378, GetRenderStateHook<32>);  // pgr3-nx gw: gw.xex's twin of sub_823CBE40
BANJO_RENUT_HOOK(sub_823CC038, GetRenderStateHook<33>);  // D3DDevice_GetRenderState_StencilRef  // rr6-nx: the game's state table; Katamari 824DC5D0  // pgr3-nx: RR6 sub_82255BC0 (struct)
BANJO_RENUT_HOOK(sub_8202E570, GetRenderStateHook<33>);  // pgr3-nx gw: gw.xex's twin of sub_823CC038
BANJO_RENUT_HOOK(sub_823CC060, GetRenderStateHook<34>);  // D3DDevice_GetRenderState_StencilMask  // rr6-nx: the game's state table; Katamari 824DC5F0  // pgr3-nx: RR6 sub_82255BE8 (struct)
BANJO_RENUT_HOOK(sub_8202E598, GetRenderStateHook<34>);  // pgr3-nx gw: gw.xex's twin of sub_823CC060
BANJO_RENUT_HOOK(sub_823CC088, GetRenderStateHook<35>);  // D3DDevice_GetRenderState_StencilWriteMask  // rr6-nx: the game's state table; Katamari 824DC610  // pgr3-nx: RR6 sub_82255C10 (struct)
BANJO_RENUT_HOOK(sub_8202E5C0, GetRenderStateHook<35>);  // pgr3-nx gw: gw.xex's twin of sub_823CC088
BANJO_RENUT_HOOK(sub_823CBF88, GetRenderStateHook<36>);  // D3DDevice_GetRenderState_CCWStencilFail  // rr6-nx: the game's state table; Katamari 824DC540  // pgr3-nx: RR6 sub_82255B10 (struct)
BANJO_RENUT_HOOK(sub_8202E4C0, GetRenderStateHook<36>);  // pgr3-nx gw: gw.xex's twin of sub_823CBF88
BANJO_RENUT_HOOK(sub_823CBFD0, GetRenderStateHook<37>);  // D3DDevice_GetRenderState_CCWStencilZFail  // rr6-nx: the game's state table; Katamari 824DC578  // pgr3-nx: RR6 sub_82255B58 (struct)
BANJO_RENUT_HOOK(sub_8202E508, GetRenderStateHook<37>);  // pgr3-nx gw: gw.xex's twin of sub_823CBFD0
BANJO_RENUT_HOOK(sub_823CC008, GetRenderStateHook<38>);  // D3DDevice_GetRenderState_CCWStencilPass  // rr6-nx: the game's state table; Katamari 824DC5A8  // pgr3-nx: RR6 sub_82255B90 (struct)
BANJO_RENUT_HOOK(sub_8202E540, GetRenderStateHook<38>);  // pgr3-nx gw: gw.xex's twin of sub_823CC008
BANJO_RENUT_HOOK(sub_823CBF40, GetRenderStateHook<39>);  // D3DDevice_GetRenderState_CCWStencilFunc  // rr6-nx: the game's state table; Katamari 824DC508  // pgr3-nx: RR6 sub_82255AC8 (struct)
BANJO_RENUT_HOOK(sub_8202E478, GetRenderStateHook<39>);  // pgr3-nx gw: gw.xex's twin of sub_823CBF40
BANJO_RENUT_HOOK(sub_823CC0B0, GetRenderStateHook<40>);  // D3DDevice_GetRenderState_CCWStencilRef  // rr6-nx: the game's state table; Katamari 824DC630  // pgr3-nx: RR6 sub_82255C38 (struct)
BANJO_RENUT_HOOK(sub_8202E5E8, GetRenderStateHook<40>);  // pgr3-nx gw: gw.xex's twin of sub_823CC0B0
BANJO_RENUT_HOOK(sub_823CC0D8, GetRenderStateHook<41>);  // D3DDevice_GetRenderState_CCWStencilMask  // rr6-nx: the game's state table; Katamari 824DC650  // pgr3-nx: RR6 sub_82255C60 (struct)
BANJO_RENUT_HOOK(sub_8202E610, GetRenderStateHook<41>);  // pgr3-nx gw: gw.xex's twin of sub_823CC0D8
BANJO_RENUT_HOOK(sub_823CC100, GetRenderStateHook<42>);  // D3DDevice_GetRenderState_CCWStencilWriteMask  // rr6-nx: the game's state table; Katamari 824DC670  // pgr3-nx: RR6 sub_82255C88 (struct)
BANJO_RENUT_HOOK(sub_8202E638, GetRenderStateHook<42>);  // pgr3-nx gw: gw.xex's twin of sub_823CC100
BANJO_RENUT_HOOK(sub_823CC138, GetRenderStateHook<43>);  // D3DDevice_GetRenderState_ClipPlaneEnable  // rr6-nx: the game's state table; Katamari 824DC6B8  // pgr3-nx: RR6 sub_82255CC0 (struct)
BANJO_RENUT_HOOK(sub_8202E670, GetRenderStateHook<43>);  // pgr3-nx gw: gw.xex's twin of sub_823CC138
BANJO_RENUT_HOOK(sub_823CC498, GetRenderStateHook<44>);  // D3DDevice_GetRenderState_PointSize  // rr6-nx: the game's state table; Katamari 824DC9F0  // pgr3-nx: RR6 sub_82256020 (struct)
BANJO_RENUT_HOOK(sub_8202E9D0, GetRenderStateHook<44>);  // pgr3-nx gw: gw.xex's twin of sub_823CC498
BANJO_RENUT_HOOK(sub_823CC4E8, GetRenderStateHook<45>);  // D3DDevice_GetRenderState_PointSizeMin  // rr6-nx: the game's state table; Katamari 824DCA48  // pgr3-nx: RR6 sub_82256070 (struct)
BANJO_RENUT_HOOK(sub_8202EA20, GetRenderStateHook<45>);  // pgr3-nx gw: gw.xex's twin of sub_823CC4E8
BANJO_RENUT_HOOK(sub_823CC448, GetRenderStateHook<46>);  // D3DDevice_GetRenderState_PointSpriteEnable  // rr6-nx: the game's state table; Katamari 824DC998  // pgr3-nx: RR6 sub_82255FD0 (struct)
BANJO_RENUT_HOOK(sub_8202E980, GetRenderStateHook<46>);  // pgr3-nx gw: gw.xex's twin of sub_823CC448
BANJO_RENUT_HOOK(sub_823CC538, GetRenderStateHook<47>);  // D3DDevice_GetRenderState_PointSizeMax  // rr6-nx: the game's state table; Katamari 824DCAA0  // pgr3-nx: RR6 sub_822560C0 (struct)
BANJO_RENUT_HOOK(sub_8202EA70, GetRenderStateHook<47>);  // pgr3-nx gw: gw.xex's twin of sub_823CC538
BANJO_RENUT_HOOK(sub_823CC2E0, GetRenderStateHook<48>);  // D3DDevice_GetRenderState_MultiSampleAntiAlias  // rr6-nx: the game's state table; Katamari 824DC860  // pgr3-nx: RR6 sub_82255E68 (struct)
BANJO_RENUT_HOOK(sub_8202E818, GetRenderStateHook<48>);  // pgr3-nx gw: gw.xex's twin of sub_823CC2E0
BANJO_RENUT_HOOK(sub_823CC318, GetRenderStateHook<49>);  // D3DDevice_GetRenderState_MultiSampleMask  // rr6-nx: the game's state table; Katamari 824DC888  // pgr3-nx: RR6 sub_82255EA0 (struct)
BANJO_RENUT_HOOK(sub_8202E850, GetRenderStateHook<49>);  // pgr3-nx gw: gw.xex's twin of sub_823CC318
BANJO_RENUT_HOOK(sub_823CC148, GetRenderStateHook<50>);  // D3DDevice_GetRenderState_ScissorTestEnable  // rr6-nx: the game's state table; Katamari 824DC6C8  // pgr3-nx: RR6 sub_82255CD0 (struct)
BANJO_RENUT_HOOK(sub_8202E680, GetRenderStateHook<50>);  // pgr3-nx gw: gw.xex's twin of sub_823CC148
BANJO_RENUT_HOOK(sub_823CC1F0, GetRenderStateHook<51>);  // D3DDevice_GetRenderState_SlopeScaleDepthBias  // rr6-nx: the game's state table; Katamari 824DC778  // pgr3-nx: RR6 sub_82255D78 (struct)
BANJO_RENUT_HOOK(sub_8202E728, GetRenderStateHook<51>);  // pgr3-nx gw: gw.xex's twin of sub_823CC1F0
BANJO_RENUT_HOOK(sub_823CC2A8, GetRenderStateHook<52>);  // D3DDevice_GetRenderState_DepthBias  // rr6-nx: the game's state table; Katamari 824DC830  // pgr3-nx: RR6 sub_82255E30 (struct)
BANJO_RENUT_HOOK(sub_8202E7E0, GetRenderStateHook<52>);  // pgr3-nx gw: gw.xex's twin of sub_823CC2A8
BANJO_RENUT_HOOK(sub_823CC360, GetRenderStateHook<53>);  // D3DDevice_GetRenderState_ColorWriteEnable  // rr6-nx: the game's state table; Katamari 824DC8C8  // pgr3-nx: RR6 sub_82255EE8 (struct)
BANJO_RENUT_HOOK(sub_8202E898, GetRenderStateHook<53>);  // pgr3-nx gw: gw.xex's twin of sub_823CC360
BANJO_RENUT_HOOK(sub_823CC3A8, GetRenderStateHook<54>);  // D3DDevice_GetRenderState_ColorWriteEnable1  // rr6-nx: the game's state table; Katamari 824DC908  // pgr3-nx: RR6 sub_82255F30 (struct)
BANJO_RENUT_HOOK(sub_8202E8E0, GetRenderStateHook<54>);  // pgr3-nx gw: gw.xex's twin of sub_823CC3A8
BANJO_RENUT_HOOK(sub_823CC3F0, GetRenderStateHook<55>);  // D3DDevice_GetRenderState_ColorWriteEnable2  // rr6-nx: the game's state table; Katamari 824DC948  // pgr3-nx: RR6 sub_82255F78 (struct)
BANJO_RENUT_HOOK(sub_8202E928, GetRenderStateHook<55>);  // pgr3-nx gw: gw.xex's twin of sub_823CC3F0
BANJO_RENUT_HOOK(sub_823CC438, GetRenderStateHook<56>);  // D3DDevice_GetRenderState_ColorWriteEnable3  // rr6-nx: the game's state table; Katamari 824DC988  // pgr3-nx: RR6 sub_82255FC0 (struct)
BANJO_RENUT_HOOK(sub_8202E970, GetRenderStateHook<56>);  // pgr3-nx gw: gw.xex's twin of sub_823CC438
BANJO_RENUT_HOOK(sub_823CCF58, GetRenderStateHook<57>);  // D3DDevice_GetRenderState_TessellationMode  // rr6-nx: the game's state table; Katamari 824DD1B8  // pgr3-nx: RR6 sub_82256840 (struct)
BANJO_RENUT_HOOK(sub_8202F490, GetRenderStateHook<57>);  // pgr3-nx gw: gw.xex's twin of sub_823CCF58
BANJO_RENUT_HOOK(sub_823CCEF8, GetRenderStateHook<58>);  // D3DDevice_GetRenderState_MinTessellationLevel  // rr6-nx: the game's state table; Katamari 824DD148  // pgr3-nx: RR6 sub_822567E0 (struct)
BANJO_RENUT_HOOK(sub_8202F430, GetRenderStateHook<58>);  // pgr3-nx gw: gw.xex's twin of sub_823CCEF8
BANJO_RENUT_HOOK(sub_823CCF28, GetRenderStateHook<59>);  // D3DDevice_GetRenderState_MaxTessellationLevel  // rr6-nx: the game's state table; Katamari 824DD180  // pgr3-nx: RR6 sub_82256810 (struct)
BANJO_RENUT_HOOK(sub_8202F460, GetRenderStateHook<59>);  // pgr3-nx gw: gw.xex's twin of sub_823CCF28
BANJO_RENUT_HOOK(sub_823CC838, GetRenderStateHook<60>);  // D3DDevice_GetRenderState_Wrap0  // rr6-nx: the game's state table; Katamari 824DCD10  // pgr3-nx: RR6 sub_822563C0 (struct)
BANJO_RENUT_HOOK(sub_8202ED70, GetRenderStateHook<60>);  // pgr3-nx gw: gw.xex's twin of sub_823CC838
BANJO_RENUT_HOOK(sub_823CC848, GetRenderStateHook<61>);  // D3DDevice_GetRenderState_Wrap1  // rr6-nx: the game's state table; Katamari 824DCD20  // pgr3-nx: RR6 sub_822563D0 (struct)
BANJO_RENUT_HOOK(sub_8202ED80, GetRenderStateHook<61>);  // pgr3-nx gw: gw.xex's twin of sub_823CC848
BANJO_RENUT_HOOK(sub_823CC858, GetRenderStateHook<62>);  // D3DDevice_GetRenderState_Wrap2  // rr6-nx: the game's state table; Katamari 824DCD30  // pgr3-nx: RR6 sub_822563E0 (struct)
BANJO_RENUT_HOOK(sub_8202ED90, GetRenderStateHook<62>);  // pgr3-nx gw: gw.xex's twin of sub_823CC858
BANJO_RENUT_HOOK(sub_823CC868, GetRenderStateHook<63>);  // D3DDevice_GetRenderState_Wrap3  // rr6-nx: the game's state table; Katamari 824DCD40  // pgr3-nx: RR6 sub_822563F0 (struct)
BANJO_RENUT_HOOK(sub_8202EDA0, GetRenderStateHook<63>);  // pgr3-nx gw: gw.xex's twin of sub_823CC868
BANJO_RENUT_HOOK(sub_823CC878, GetRenderStateHook<64>);  // D3DDevice_GetRenderState_Wrap4  // rr6-nx: the game's state table; Katamari 824DCD50  // pgr3-nx: RR6 sub_82256400 (struct)
BANJO_RENUT_HOOK(sub_8202EDB0, GetRenderStateHook<64>);  // pgr3-nx gw: gw.xex's twin of sub_823CC878
BANJO_RENUT_HOOK(sub_823CC888, GetRenderStateHook<65>);  // D3DDevice_GetRenderState_Wrap5  // rr6-nx: the game's state table; Katamari 824DCD60  // pgr3-nx: RR6 sub_82256410 (struct)
BANJO_RENUT_HOOK(sub_8202EDC0, GetRenderStateHook<65>);  // pgr3-nx gw: gw.xex's twin of sub_823CC888
BANJO_RENUT_HOOK(sub_823CC898, GetRenderStateHook<66>);  // D3DDevice_GetRenderState_Wrap6  // rr6-nx: the game's state table; Katamari 824DCD70  // pgr3-nx: RR6 sub_82256420 (struct)
BANJO_RENUT_HOOK(sub_8202EDD0, GetRenderStateHook<66>);  // pgr3-nx gw: gw.xex's twin of sub_823CC898
BANJO_RENUT_HOOK(sub_823CC8A8, GetRenderStateHook<67>);  // D3DDevice_GetRenderState_Wrap7  // rr6-nx: the game's state table; Katamari 824DCD80  // pgr3-nx: RR6 sub_82256430 (struct)
BANJO_RENUT_HOOK(sub_8202EDE0, GetRenderStateHook<67>);  // pgr3-nx gw: gw.xex's twin of sub_823CC8A8
BANJO_RENUT_HOOK(sub_823CC8B8, GetRenderStateHook<68>);  // D3DDevice_GetRenderState_Wrap8  // rr6-nx: the game's state table; Katamari 824DCD90  // pgr3-nx: RR6 sub_82256440 (struct)
BANJO_RENUT_HOOK(sub_8202EDF0, GetRenderStateHook<68>);  // pgr3-nx gw: gw.xex's twin of sub_823CC8B8
BANJO_RENUT_HOOK(sub_823CC8C8, GetRenderStateHook<69>);  // D3DDevice_GetRenderState_Wrap9  // rr6-nx: the game's state table; Katamari 824DCDA0  // pgr3-nx: RR6 sub_82256450 (struct)
BANJO_RENUT_HOOK(sub_8202EE00, GetRenderStateHook<69>);  // pgr3-nx gw: gw.xex's twin of sub_823CC8C8
BANJO_RENUT_UNHOOKED_HOOK(unlinked_824DCDB0, GetRenderStateHook<70>);  // D3DDevice_GetRenderState_Wrap10  // rr6-nx: not hooked in this XDK; Katamari 824DCDB0
BANJO_RENUT_UNHOOKED_HOOK(unlinked_824DCDC0, GetRenderStateHook<71>);  // D3DDevice_GetRenderState_Wrap11  // rr6-nx: not hooked in this XDK; Katamari 824DCDC0
BANJO_RENUT_UNHOOKED_HOOK(unlinked_824DCDD0, GetRenderStateHook<72>);  // D3DDevice_GetRenderState_Wrap12  // rr6-nx: not hooked in this XDK; Katamari 824DCDD0
BANJO_RENUT_UNHOOKED_HOOK(unlinked_824DCDE0, GetRenderStateHook<73>);  // D3DDevice_GetRenderState_Wrap13  // rr6-nx: not hooked in this XDK; Katamari 824DCDE0
BANJO_RENUT_UNHOOKED_HOOK(unlinked_824DCDF0, GetRenderStateHook<74>);  // D3DDevice_GetRenderState_Wrap14  // rr6-nx: not hooked in this XDK; Katamari 824DCDF0
BANJO_RENUT_UNHOOKED_HOOK(unlinked_824DCE00, GetRenderStateHook<75>);  // D3DDevice_GetRenderState_Wrap15  // rr6-nx: not hooked in this XDK; Katamari 824DCE00
BANJO_RENUT_HOOK(sub_823CC948, GetRenderStateHook<76>);  // D3DDevice_GetRenderState_ViewportEnable  // rr6-nx: the game's state table; Katamari 824DCE50  // pgr3-nx: RR6 sub_822564D0 (struct)
BANJO_RENUT_HOOK(sub_8202EE80, GetRenderStateHook<76>);  // pgr3-nx gw: gw.xex's twin of sub_823CC948
BANJO_RENUT_HOOK(sub_823CCAB0, GetRenderStateHook<77>);  // D3DDevice_GetRenderState_HighPrecisionBlendEnable  // rr6-nx: the game's state table; Katamari 824DCF08  // pgr3-nx: RR6 sub_82256590 (struct)
BANJO_RENUT_HOOK(sub_8202EFE8, GetRenderStateHook<77>);  // pgr3-nx gw: gw.xex's twin of sub_823CCAB0
BANJO_RENUT_HOOK(sub_823CCC10, GetRenderStateHook<78>);  // D3DDevice_GetRenderState_HighPrecisionBlendEnable1  // rr6-nx: the game's state table; Katamari 824DCFB8  // pgr3-nx: RR6 sub_82256648 (struct)
BANJO_RENUT_HOOK(sub_8202F148, GetRenderStateHook<78>);  // pgr3-nx gw: gw.xex's twin of sub_823CCC10
BANJO_RENUT_HOOK(sub_823CCD70, GetRenderStateHook<79>);  // D3DDevice_GetRenderState_HighPrecisionBlendEnable2  // rr6-nx: the game's state table; Katamari 824DD068  // pgr3-nx: RR6 sub_82256700 (struct)
BANJO_RENUT_HOOK(sub_8202F2A8, GetRenderStateHook<79>);  // pgr3-nx gw: gw.xex's twin of sub_823CCD70
BANJO_RENUT_HOOK(sub_823CCED0, GetRenderStateHook<80>);  // D3DDevice_GetRenderState_HighPrecisionBlendEnable3  // rr6-nx: the game's state table; Katamari 824DD118  // pgr3-nx: RR6 sub_822567B8 (struct)
BANJO_RENUT_HOOK(sub_8202F408, GetRenderStateHook<80>);  // pgr3-nx gw: gw.xex's twin of sub_823CCED0
BANJO_RENUT_HOOK(sub_823CCF90, GetRenderStateHook<81>);  // D3DDevice_GetRenderState_HalfPixelOffset  // rr6-nx: the game's state table; Katamari 824DD1F0  // pgr3-nx: RR6 sub_82256878 (struct)
BANJO_RENUT_HOOK(sub_8202F4C8, GetRenderStateHook<81>);  // pgr3-nx gw: gw.xex's twin of sub_823CCF90
BANJO_RENUT_HOOK(sub_823CCFC8, GetRenderStateHook<82>);  // D3DDevice_GetRenderState_PrimitiveResetEnable  // rr6-nx: the game's state table; Katamari 824DD220  // pgr3-nx: RR6 sub_822568B0 (struct)
BANJO_RENUT_HOOK(sub_8202F500, GetRenderStateHook<82>);  // pgr3-nx gw: gw.xex's twin of sub_823CCFC8
BANJO_RENUT_HOOK(sub_823CCFF8, GetRenderStateHook<83>);  // D3DDevice_GetRenderState_PrimitiveResetIndex  // rr6-nx: the game's state table; Katamari 824DD250  // pgr3-nx: RR6 sub_822568E0 (struct)
BANJO_RENUT_HOOK(sub_8202F530, GetRenderStateHook<83>);  // pgr3-nx gw: gw.xex's twin of sub_823CCFF8
BANJO_RENUT_HOOK(sub_823CD028, GetRenderStateHook<84>);  // D3DDevice_GetRenderState_AlphaToMaskEnable  // rr6-nx: the game's state table; Katamari 824DD278  // pgr3-nx: RR6 sub_82256910 (struct)
BANJO_RENUT_HOOK(sub_8202F560, GetRenderStateHook<84>);  // pgr3-nx gw: gw.xex's twin of sub_823CD028
BANJO_RENUT_HOOK(sub_823CD060, GetRenderStateHook<85>);  // D3DDevice_GetRenderState_AlphaToMaskOffsets  // rr6-nx: the game's state table; Katamari 824DD2A8  // pgr3-nx: RR6 sub_82256948 (struct)
BANJO_RENUT_HOOK(sub_8202F598, GetRenderStateHook<85>);  // pgr3-nx gw: gw.xex's twin of sub_823CD060
BANJO_RENUT_HOOK(sub_823CD0A0, GetRenderStateHook<86>);  // D3DDevice_GetRenderState_GuardBand_X  // rr6-nx: the game's state table; Katamari 824DD2E8  // pgr3-nx: RR6 sub_82256988 (struct)
BANJO_RENUT_HOOK(sub_8202F5D8, GetRenderStateHook<86>);  // pgr3-nx gw: gw.xex's twin of sub_823CD0A0
BANJO_RENUT_HOOK(sub_823CD0D0, GetRenderStateHook<87>);  // D3DDevice_GetRenderState_GuardBand_Y  // rr6-nx: the game's state table; Katamari 824DD318  // pgr3-nx: RR6 sub_822569B8 (struct)
BANJO_RENUT_HOOK(sub_8202F608, GetRenderStateHook<87>);  // pgr3-nx gw: gw.xex's twin of sub_823CD0D0
BANJO_RENUT_HOOK(sub_823CD100, GetRenderStateHook<88>);  // D3DDevice_GetRenderState_DiscardBand_X  // rr6-nx: the game's state table; Katamari 824DD340  // pgr3-nx: RR6 sub_822569E8 (struct)
BANJO_RENUT_HOOK(sub_8202F638, GetRenderStateHook<88>);  // pgr3-nx gw: gw.xex's twin of sub_823CD100
BANJO_RENUT_HOOK(sub_823CD130, GetRenderStateHook<89>);  // D3DDevice_GetRenderState_DiscardBand_Y  // rr6-nx: the game's state table; Katamari 824DD370  // pgr3-nx: RR6 sub_82256A18 (struct)
BANJO_RENUT_HOOK(sub_8202F668, GetRenderStateHook<89>);  // pgr3-nx gw: gw.xex's twin of sub_823CD130
BANJO_RENUT_HOOK(sub_823CD160, GetRenderStateHook<90>);  // D3DDevice_GetRenderState_HiStencilEnable  // rr6-nx: the game's state table; Katamari 824DD430  // pgr3-nx: RR6 sub_82256A48 (struct)
BANJO_RENUT_HOOK(sub_8202F698, GetRenderStateHook<90>);  // pgr3-nx gw: gw.xex's twin of sub_823CD160
BANJO_RENUT_HOOK(sub_823CD198, GetRenderStateHook<91>);  // D3DDevice_GetRenderState_HiStencilWriteEnable  // rr6-nx: the game's state table; Katamari 824DD460  // pgr3-nx: RR6 sub_82256A80 (struct)
BANJO_RENUT_HOOK(sub_8202F6D0, GetRenderStateHook<91>);  // pgr3-nx gw: gw.xex's twin of sub_823CD198
BANJO_RENUT_HOOK(sub_823CD1D0, GetRenderStateHook<92>);  // D3DDevice_GetRenderState_HiStencilFunc  // rr6-nx: the game's state table; Katamari 824DD490  // pgr3-nx: RR6 sub_82256AB8 (struct)
BANJO_RENUT_HOOK(sub_8202F708, GetRenderStateHook<92>);  // pgr3-nx gw: gw.xex's twin of sub_823CD1D0
BANJO_RENUT_HOOK(sub_823CD200, GetRenderStateHook<93>);  // D3DDevice_GetRenderState_HiStencilRef  // rr6-nx: the game's state table; Katamari 824DD4B8  // pgr3-nx: RR6 sub_82256AE8 (struct)
BANJO_RENUT_HOOK(sub_8202F738, GetRenderStateHook<93>);  // pgr3-nx gw: gw.xex's twin of sub_823CD200
BANJO_RENUT_HOOK(sub_823CD210, GetRenderStateHook<94>);  // D3DDevice_GetRenderState_PresentInterval  // rr6-nx: the game's state table; Katamari 824DD4C8  // pgr3-nx: RR6 sub_82256AF8 (state table row)
BANJO_RENUT_HOOK(sub_8202F748, GetRenderStateHook<94>);  // pgr3-nx gw: gw.xex's twin of sub_823CD210
BANJO_RENUT_HOOK(sub_823CD228, GetRenderStateHook<95>);  // D3DDevice_GetRenderState_PresentImmediateThreshold  // rr6-nx: the game's state table; Katamari 824DD4E0  // pgr3-nx: RR6 sub_82256B10 (struct)
BANJO_RENUT_HOOK(sub_8202F760, GetRenderStateHook<95>);  // pgr3-nx gw: gw.xex's twin of sub_823CD228
BANJO_RENUT_UNHOOKED_HOOK(unlinked_824DD398, GetRenderStateHook<96>);  // D3DDevice_GetRenderState_HiZEnable  // rr6-nx: not hooked in this XDK; Katamari 824DD398
BANJO_RENUT_UNHOOKED_HOOK(unlinked_824DD400, GetRenderStateHook<97>);  // D3DDevice_GetRenderState_HiZWriteEnable  // rr6-nx: not hooked in this XDK; Katamari 824DD400
BANJO_RENUT_UNHOOKED_HOOK(unlinked_824DC248, GetRenderStateHook<98>);  // D3DDevice_GetRenderState_LastPixel  // rr6-nx: not hooked in this XDK; Katamari 824DC248
BANJO_RENUT_UNHOOKED_HOOK(unlinked_824DC298, GetRenderStateHook<99>);  // D3DDevice_GetRenderState_LineWidth  // rr6-nx: not hooked in this XDK; Katamari 824DC298
BANJO_RENUT_UNHOOKED_HOOK(unlinked_824DC2E8, GetRenderStateHook<100>);  // D3DDevice_GetRenderState_Buffer2Frames  // rr6-nx: not hooked in this XDK; Katamari 824DC2E8

// Sampler state getters (off_82E50BD0, field 0).
BANJO_RENUT_HOOK(sub_823CD860, GetSamplerStateHook<0>);  // D3DDevice_GetSamplerState_AddressU  // rr6-nx: the game's state table; Katamari 824DDC68  // pgr3-nx: RR6 sub_82257148 (struct)
BANJO_RENUT_HOOK(sub_8202FD98, GetSamplerStateHook<0>);  // pgr3-nx gw: gw.xex's twin of sub_823CD860
BANJO_RENUT_HOOK(sub_823CD8B0, GetSamplerStateHook<1>);  // D3DDevice_GetSamplerState_AddressV  // rr6-nx: the game's state table; Katamari 824DDCB8  // pgr3-nx: RR6 sub_82257198 (struct)
BANJO_RENUT_HOOK(sub_8202FDE8, GetSamplerStateHook<1>);  // pgr3-nx gw: gw.xex's twin of sub_823CD8B0
BANJO_RENUT_HOOK(sub_823CD900, GetSamplerStateHook<2>);  // D3DDevice_GetSamplerState_AddressW  // rr6-nx: the game's state table; Katamari 824DDD08  // pgr3-nx: RR6 sub_822571E8 (struct)
BANJO_RENUT_HOOK(sub_8202FE38, GetSamplerStateHook<2>);  // pgr3-nx gw: gw.xex's twin of sub_823CD900
BANJO_RENUT_HOOK(sub_823CD808, GetSamplerStateHook<3>);  // D3DDevice_GetSamplerState_BorderColor  // rr6-nx: the game's state table; Katamari 824DDC10  // pgr3-nx: RR6 sub_822570F0 (struct)
BANJO_RENUT_HOOK(sub_8202FD40, GetSamplerStateHook<3>);  // pgr3-nx gw: gw.xex's twin of sub_823CD808
BANJO_RENUT_HOOK(sub_823CD3D0, GetSamplerStateHook<4>);  // D3DDevice_GetSamplerState_MagFilter  // rr6-nx: the game's state table; Katamari 824DD740  // pgr3-nx: RR6 sub_82256CB8 (struct)
BANJO_RENUT_HOOK(sub_8202F908, GetSamplerStateHook<4>);  // pgr3-nx gw: gw.xex's twin of sub_823CD3D0
BANJO_RENUT_HOOK(sub_823CD2C0, GetSamplerStateHook<5>);  // D3DDevice_GetSamplerState_MinFilter  // rr6-nx: the game's state table; Katamari 824DD5B0  // pgr3-nx: RR6 sub_82256BA8 (struct)
BANJO_RENUT_HOOK(sub_8202F7F8, GetSamplerStateHook<5>);  // pgr3-nx gw: gw.xex's twin of sub_823CD2C0
BANJO_RENUT_HOOK(sub_823CD490, GetSamplerStateHook<6>);  // D3DDevice_GetSamplerState_MipFilter  // rr6-nx: the game's state table; Katamari 824DD850  // pgr3-nx: RR6 sub_82256D78 (struct)
BANJO_RENUT_HOOK(sub_8202F9C8, GetSamplerStateHook<6>);  // pgr3-nx gw: gw.xex's twin of sub_823CD490
BANJO_RENUT_HOOK(sub_823CD678, GetSamplerStateHook<7>);  // D3DDevice_GetSamplerState_MipMapLodBias  // rr6-nx: the game's state table; Katamari 824DDA80  // pgr3-nx: RR6 sub_82256F60 (struct)
BANJO_RENUT_HOOK(sub_8202FBB0, GetSamplerStateHook<7>);  // pgr3-nx gw: gw.xex's twin of sub_823CD678
BANJO_RENUT_HOOK(sub_823CD728, GetSamplerStateHook<8>);  // D3DDevice_GetSamplerState_MaxMipLevel  // rr6-nx: the game's state table; Katamari 824DDB30  // pgr3-nx: RR6 sub_82257010 (struct)
BANJO_RENUT_HOOK(sub_8202FC60, GetSamplerStateHook<8>);  // pgr3-nx gw: gw.xex's twin of sub_823CD728
BANJO_RENUT_HOOK(sub_823CD560, GetSamplerStateHook<9>);  // D3DDevice_GetSamplerState_MaxAnisotropy  // rr6-nx: the game's state table; Katamari 824DD968  // pgr3-nx: RR6 sub_82256E48 (struct)
BANJO_RENUT_HOOK(sub_8202FA98, GetSamplerStateHook<9>);  // pgr3-nx gw: gw.xex's twin of sub_823CD560
BANJO_RENUT_HOOK(sub_823CD440, GetSamplerStateHook<10>);  // D3DDevice_GetSamplerState_MagFilterZ  // rr6-nx: the game's state table; Katamari 824DD800  // pgr3-nx: RR6 sub_82256D28 (struct)
BANJO_RENUT_HOOK(sub_8202F978, GetSamplerStateHook<10>);  // pgr3-nx gw: gw.xex's twin of sub_823CD440
BANJO_RENUT_HOOK(sub_823CD338, GetSamplerStateHook<11>);  // D3DDevice_GetSamplerState_MinFilterZ  // rr6-nx: the game's state table; Katamari 824DD670  // pgr3-nx: RR6 sub_82256C20 (struct)
BANJO_RENUT_HOOK(sub_8202F870, GetSamplerStateHook<11>);  // pgr3-nx gw: gw.xex's twin of sub_823CD338
BANJO_RENUT_HOOK(sub_823CD4E8, GetSamplerStateHook<12>);  // D3DDevice_GetSamplerState_SeparateZFilterEnable  // rr6-nx: the game's state table; Katamari 824DD8F0  // pgr3-nx: RR6 sub_82256DD0 (struct)
BANJO_RENUT_HOOK(sub_8202FA20, GetSamplerStateHook<12>);  // pgr3-nx gw: gw.xex's twin of sub_823CD4E8
BANJO_RENUT_HOOK(sub_823CD7A8, GetSamplerStateHook<13>);  // D3DDevice_GetSamplerState_MinMipLevel  // rr6-nx: the game's state table; Katamari 824DDBB0  // pgr3-nx: RR6 sub_82257090 (struct)
BANJO_RENUT_HOOK(sub_8202FCE0, GetSamplerStateHook<13>);  // pgr3-nx gw: gw.xex's twin of sub_823CD7A8
BANJO_RENUT_HOOK(sub_823CD958, GetSamplerStateHook<14>);  // D3DDevice_GetSamplerState_TrilinearThreshold  // rr6-nx: the game's state table; Katamari 824DDD60  // pgr3-nx: RR6 sub_82257240 (struct)
BANJO_RENUT_HOOK(sub_8202FE90, GetSamplerStateHook<14>);  // pgr3-nx gw: gw.xex's twin of sub_823CD958
BANJO_RENUT_HOOK(sub_823CD5D0, GetSamplerStateHook<15>);  // D3DDevice_GetSamplerState_AnisotropyBias  // rr6-nx: the game's state table; Katamari 824DD9D8  // pgr3-nx: RR6 sub_82256EB8 (struct)
BANJO_RENUT_HOOK(sub_8202FB08, GetSamplerStateHook<15>);  // pgr3-nx gw: gw.xex's twin of sub_823CD5D0
BANJO_RENUT_HOOK(sub_823CD9B0, GetSamplerStateHook<16>);  // D3DDevice_GetSamplerState_HGradientExpBias  // rr6-nx: the game's state table; Katamari 824DDDB8  // pgr3-nx: RR6 sub_82257298 (struct)
BANJO_RENUT_HOOK(sub_8202FEE8, GetSamplerStateHook<16>);  // pgr3-nx gw: gw.xex's twin of sub_823CD9B0
BANJO_RENUT_HOOK(sub_823CDA08, GetSamplerStateHook<17>);  // D3DDevice_GetSamplerState_VGradientExpBias  // rr6-nx: the game's state table; Katamari 824DDE10  // pgr3-nx: RR6 sub_822572F0 (struct)
BANJO_RENUT_HOOK(sub_8202FF40, GetSamplerStateHook<17>);  // pgr3-nx gw: gw.xex's twin of sub_823CDA08
BANJO_RENUT_HOOK(sub_823CDA60, GetSamplerStateHook<18>);  // D3DDevice_GetSamplerState_WhiteBorderColorW  // rr6-nx: the game's state table; Katamari 824DDE68  // pgr3-nx: RR6 sub_82257348 (struct)
BANJO_RENUT_HOOK(sub_8202FF98, GetSamplerStateHook<18>);  // pgr3-nx gw: gw.xex's twin of sub_823CDA60
BANJO_RENUT_HOOK(sub_823CDAC0, GetSamplerStateHook<19>);  // D3DDevice_GetSamplerState_PointBorderEnable  // rr6-nx: the game's state table; Katamari 824DDEC8  // pgr3-nx: RR6 sub_822573A8 (struct)
BANJO_RENUT_HOOK(sub_8202FFF8, GetSamplerStateHook<19>);  // pgr3-nx gw: gw.xex's twin of sub_823CDAC0
BANJO_RENUT_HOOK(sub_823CC8D8, Rr6SetRenderState57);  // rr6-nx: the state table, row 57  // pgr3-nx: RR6 sub_82256460 (struct)
BANJO_RENUT_HOOK(sub_8202EE10, Rr6SetRenderState57);  // pgr3-nx gw: gw.xex's twin of sub_823CC8D8
BANJO_RENUT_HOOK(sub_823CC8F0, Rr6GetRenderState57);  // rr6-nx: the state table, row 57  // pgr3-nx: RR6 sub_82256478 (struct)
BANJO_RENUT_HOOK(sub_8202EE28, Rr6GetRenderState57);  // pgr3-nx gw: gw.xex's twin of sub_823CC8F0
