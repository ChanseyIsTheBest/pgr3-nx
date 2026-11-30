#!/usr/bin/env python3
"""pgr3-nx (2026-12-01; katamari-nx's make_katamari_tomls.py, the base's): writes the package's tomls from the base's
shipped renut.toml (tools/pgr3/base_renut.toml: katamari-nx's dist renut.toml as the base carried it at 7455b9c9), with
Project Gotham Racing 3's settings:

  renut.toml       the shipped settings (the built-in ones of app/pgr3_switch_defaults.toml are applied first by the
                   NRO; this file adds the logs, profiler and diagnostics), Renut on deko3d, 720 lines handheld and
                   1080 docked, no MSAA (the base's), every exact enhancement as the base ships it, the items measured
                   SLOWER ON THE CONSOLE off;
  renut_play.toml  renut.toml with the diagnostics off and no log (for playing);
  renut_ab.toml    renut.toml with an in-run A/B list, 30 s halves, target 1 (a Vulkan-only key: does nothing on the
                   Switch) as the control;
  configs/*.toml   the verify and PGO settings and the picture-changing options, each one key away from renut.toml.

The NRO reads one toml: pgr3.toml beside it (KATAMARI_BUILTIN_CONFIG on, the default); tools/package_switch.ps1 names
the package's copy.

  python tools/make_pgr3_tomls.py [--base tools/pgr3/base_renut.toml] [--out dist/switch/pgr3-nx]
"""
import argparse
import os
import re
import tomllib

HEADER = """# pgr3-nx (Project Gotham Racing 3 on the Switch, Renut's renderer on deko3d): {what}
# Made by tools/make_pgr3_tomls.py from the base's shipped renut.toml. Copy it over pgr3.toml next to the NRO, the only
# toml it reads. Credits: reNut's renderer (masterspike52, reuse permitted), the ultimate base and the ports whose fixes
# it carries, renut-nx, sa2-nx, NetherSX2_nx (four-core layout), battd_nx (the GPU arena), bejeweled3-nx and the zuma
# ports (hot functions), rr6-nx (Renut at an XDK this old).
"""

# Keys set for PGR3 (the rest as the base ships them).
SHIPPED = {
    'banjo_renderer': '"renut"',
    'renut_gpu_backend': '"deko3d"',
    'banjo_renut_render_height_handheld': '720',
    'banjo_renut_render_height_docked': '1080',
    'banjo_renut_display_height_docked': '1080',
    'banjo_renut_dynamic_resolution': 'false',
    # The base's MSAA (off); the game's own count is the user's decision.
    'msaa_level': '1',
    'disable_msaa': 'false',
    'renut_shadow_resolution': '"1x"',
    'renut_ambient_occlusion': '"Half"',
    'renut_post_process_precision': '"Game"',
    'frame_cap': '"Off"',
    'target_refreshRate': '-1',
    'masseffect_renderer_native': 'false',
    'gpu_plugin': '""',
    # No forwarder of this port yet: three cores. A forwarder the user makes sets its own program id here.
    'banjo_forwarder_program_id': '""',
    'banjo_system_core_uam': 'false',
    'banjo_xma_frame_cache': 'false',
    'banjo_shader_misses': '"sdmc:/switch/pgr3-nx/shader_misses"',
}
PLAY = {'banjo_renut_diag_resolve_trace': 'false', 'banjo_renut_diag_gpu_shaders': 'false',
        'banjo_renut_diag_terrain': 'false', 'log_level': '"off"', 'banjo_show_profiler': 'false',
        'banjo_show_fps': 'false', 'switch_profile_stacks': 'false', 'banjo_cpu_profiler': 'false',
        'renut_gpu_profile': '0.0', 'switch_perf_count_calls': 'false'}
# The in-run A/B: the fast draw (25), pipelines by content (28), whole-buffer copies (22), the setters' touch compare
# (26), merged draws (33), mesh objects (42), the machine copies (70); 1 (a Vulkan-only key) is the do-nothing control.
AB = {'banjo_renut_ab_targets': '"25,28,22,26,33,42,70,1"', 'banjo_renut_ab_s': '30',
      'banjo_renut_dynamic_resolution': 'false'}
VERIFY = {k: 'true' for k in (
    'banjo_renut_fast_draw_verify', 'banjo_renut_resource_objects_verify', 'banjo_renut_fetch_cache_verify',
    'banjo_renut_whole_buffers_verify', 'banjo_renut_persistent_shared_verify', 'banjo_renut_chain_reuse_verify',
    'banjo_renut_snapshot_deltas_verify', 'banjo_renut_store_cards_verify', 'banjo_renut_record_extents_verify')}
VERIFY.update({'banjo_hot_guard_calls': '4000', 'banjo_hot_guard_period': '64'})
PGO = {'log_level': '"off"', 'switch_profile_stacks': 'false', 'banjo_cpu_profiler': 'false',
       'banjo_show_profiler': 'false', 'banjo_show_fps': 'false', 'banjo_stall_watch_seconds': '0',
       'renut_gpu_profile': '0.0', 'banjo_renut_diag_resolve_trace': 'false', 'banjo_renut_diag_gpu_shaders': 'false',
       'banjo_renut_diag_terrain': 'false', 'banjo_hot_guard_calls': '0', 'banjo_hot_guard_period': '0'}
CONFIGS = {
    'renut_verify.toml': (VERIFY, 'every Renut verify mode on (emulator / test runs: slow; the log\'s verify lines '
                                  'must count 0 differences)'),
    'renut_pgo.toml': (PGO, 'the shipped settings with only the crash logs (a PGO build\'s toml)'),
    'renut_720_docked.toml': ({'banjo_renut_render_height_docked': '720', 'banjo_renut_display_height_docked': '720'},
                              '720 lines docked too, the Xbox 360\'s own'),
    'renut_dynamic.toml': ({'banjo_renut_dynamic_resolution': 'true'},
                           'dynamic resolution, 540-720 handheld / 720-1080 docked (not pixel-identical)'),
    'renut_msaa2.toml': ({'msaa_level': '2'}, '2x MSAA (changes the picture; the user\'s decision)'),
}
# Lines of the base file that are another game's (Katamari's natives, N&B's natives' keys): left out.
DROP = re.compile(r'^(katamari_\w+|banjo_cpu_native_sub_[0-9A-F]{8})\s*=.*$', re.M)


def apply(text, keys):
    """Sets each key: in place where the base has it at the top level, else before the first [section] (the
    [input_p*] tables stay last: a key after a table header belongs to that table)."""
    first_section = re.search(r'^\[', text, re.M)
    top_end = first_section.start() if first_section else len(text)
    for k, v in keys.items():
        pat = re.compile(r'^(\s*)' + re.escape(k) + r'\s*=.*$', re.M)
        m = pat.search(text, 0, top_end)
        if m:
            text = text[:m.start()] + f'{m.group(1)}{k} = {v}' + text[m.end():]
        else:
            text = text[:top_end].rstrip('\n') + f'\n{k} = {v}\n\n' + text[top_end:]
        first_section = re.search(r'^\[', text, re.M)
        top_end = first_section.start() if first_section else len(text)
    return text


def main():
    here = os.path.dirname(os.path.abspath(__file__))
    ap = argparse.ArgumentParser()
    ap.add_argument('--base', default=os.path.join(here, 'pgr3', 'base_renut.toml'))
    ap.add_argument('--out', default=os.path.join(os.path.dirname(here), 'dist', 'switch', 'pgr3-nx'))
    a = ap.parse_args()
    base = open(a.base, encoding='utf-8').read().replace('sdmc:/switch/katamari-nx/', 'sdmc:/switch/pgr3-nx/')
    base = re.sub(r'\A(#[^\n]*\n)+', '', base)  # the base file's own header
    base = DROP.sub('', base)
    shipped = apply(base, SHIPPED)
    os.makedirs(os.path.join(a.out, 'configs'), exist_ok=True)
    outs = {
        'renut.toml': (shipped, 'the shipped settings with logs, profiler and diagnostics on'),
        'renut_play.toml': (apply(shipped, PLAY), 'renut.toml with the diagnostics and the log off, for playing'),
        'renut_ab.toml': (apply(shipped, AB), 'renut.toml with an in-run A/B list, 30 s halves, target 1 as the '
                                              'control (a Vulkan-only key: nothing on the Switch)'),
    }
    for name, (cfg, what) in CONFIGS.items():
        outs[os.path.join('configs', name)] = (apply(shipped, cfg), what)
    for name, (text, what) in outs.items():
        body = HEADER.format(what=what) + text
        tomllib.loads(body)  # a key set twice makes the NRO ignore the whole file
        with open(os.path.join(a.out, name), 'w', encoding='utf-8', newline='\n') as f:
            f.write(body)
        print(name)


if __name__ == '__main__':
    main()
