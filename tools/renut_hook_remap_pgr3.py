#!/usr/bin/env python3
"""pgr3-nx (2026-11-30): moves Renut's hook table from Ridge Racer 6's addresses (rr6-nx base-sync, XDK 2.0.2135, merged
into this tree) to Project Gotham Racing 3's (XDK 2.0.2099 QFE 6, title update 5). docs/pgr3-notes.md, "Renut at XDK
2.0.2099", has the evidence. The map (out/rr6_pgr3_map.json) comes from:
  - tools/xdk_sigmatch.py's `struct` table of rr6-nx's bound hooks found in this game: 234 single hits (field offsets
    kept, so these functions read the same device fields as RR6's);
  - the same with the `address` mask for the 26 others: 10 single hits (their field offsets differ);
  - both games' render and sampler state tables ({getter, setter, default}: 97 rows at RR6 0x823763E0 / PGR3
    0x825271F0, 20 at 0x82376870 / 0x82527680, the same defaults row for row): 202 hooks agree with the signatures,
    none disagrees, 6 more by their row;
  - by hand (below): Resolve, SetRenderTarget, SetDepthStencilSurface, SetViewport by token alignment (0.96, 0.86,
    0.87, 0.87) in the window of their paired neighbours; Swap as the only VdSwap caller (PGR3 links no
    D3DDevice_Present: its frame end calls Resolve and Swap itself, sub_821507A0).
A hook with no counterpart becomes UNHOOKED (compiled, not registered). Idempotent: lines already moved say pgr3-nx.

  python -I tools/renut_hook_remap_pgr3.py [--dry-run]
"""
import json, os, re, sys
ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
D3D = os.path.join(ROOT, 'app', 'src', 'renut_engine', 'gpu', 'd3d')
FILES = [os.path.join(D3D, 'hooks', f) for f in ('device.cpp', 'draw.cpp', 'resource.cpp', 'shader.cpp', 'state.cpp')]
mp = json.load(open(os.path.join(ROOT, 'out', 'rr6_pgr3_map.json')))
R2P = {}
HOW = {}
for name, e in mp.items():
    if e['pgr3']:
        R2P[e['rr6']] = e['pgr3']; HOW[e['rr6']] = e['how']
HAND = {
    '82258980': ('823CEF68', 'D3DDevice_Resolve by token alignment 0.963 between its paired neighbours'),
    '82257C78': ('823CE288', 'D3DDevice_SetRenderTarget by token alignment 0.862'),
    '82257FE0': ('823CE620', 'D3DDevice_SetDepthStencilSurface by token alignment 0.867'),
    '82257488': ('823CDBA0', 'D3DDevice_SetViewport by token alignment 0.874'),
    # imports of XDK functions (REX_IMPORT), each a single struct-mask hit
    '8231CBB8': ('823C1FD0', 'GetCurrentThreadId, struct signature'),
    '8224DBB0': ('823C5350', 'XMemFree, struct signature'),
    '82254720': ('823D4338', 'D3DResource destroy, struct signature'),
}
for r, (p, how) in HAND.items():
    R2P[r] = p; HOW[r] = how
hook_re = re.compile(r'^(\s*)BANJO_RENUT_HOOK(_RAW)?(_SHARED)?\(sub_([0-9A-F]{8})')
dry = '--dry-run' in sys.argv
moved = unhooked = imports = 0
for path in FILES:
    raw = open(path, 'rb').read(); crlf = b'\r\n' in raw
    lines = raw.decode('utf-8').replace('\r\n', '\n').split('\n')
    for i, l in enumerate(lines):
        if 'pgr3-nx' in l:
            continue
        m = hook_re.match(l)
        if m:
            r = m.group(4)
            if r in R2P:
                p = R2P[r]
                l2 = l.replace('sub_' + r, 'sub_' + p, 1)
                lines[i] = l2 + f'  // pgr3-nx: RR6 sub_{r} ({HOW[r]})'
                moved += 1
            else:
                kind = 'BANJO_RENUT_HOOK' + (m.group(2) or '') + (m.group(3) or '')
                ukind = 'BANJO_RENUT_UNHOOKED_HOOK' + (m.group(2) or '') + (m.group(3) or '')
                lines[i] = l.replace(kind + '(sub_' + r, ukind + '(unlinked_' + r, 1) + \
                    f'  // pgr3-nx: not linked in this game (RR6 sub_{r})'
                unhooked += 1
            continue
        for r in re.findall(r'REX_IMPORT\(__imp__sub_([0-9A-F]{8})', l):
            if r in R2P:
                lines[i] = l.replace('__imp__sub_' + r, '__imp__sub_' + R2P[r]) + f'  // pgr3-nx: RR6 sub_{r} ({HOW[r]})'
                imports += 1
            else:
                print('import not mapped', r, path)
    s = '\n'.join(lines)
    if crlf:
        s = s.replace('\n', '\r\n')
    if not dry:
        open(path, 'wb').write(s.encode('utf-8'))
print(f'{moved} hooks moved, {unhooked} unhooked, {imports} imports moved')
