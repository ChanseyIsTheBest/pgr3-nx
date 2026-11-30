#!/usr/bin/env python3
"""pgr3-nx (2026-12-01): Renut's Direct3D hooks a second time, at Geometry Wars' (gw.xex's) functions.

gw.xex links the same Direct3D (D3D9 2.0.2099 QFE 6) as default.xex: tools/xdk_sigmatch.py's `struct` table of this
port's bound hooks (out/xdk_2.0.2099_pgr3_sigs.json, made from app/generated) finds 247 of the 255 in gw.xex once
each (out/pgr3_gw_hookmap.json); the 8 others (DrawIndexedVertices, DrawVerticesUP, Begin/EndVertices, SetIndices,
the index buffer's Lock / Unlock, ArrayTexture UnlockRect) are not linked there. Both executables' generated functions
are in the program under their own names (sub_82... of two ranges that do not meet), so each hook line gets a twin
for gw's address; only the running executable's functions are ever called.

What the hooks read from the game's image differs per executable: the state tables, the caps and format tables, the
VdGlobalDevice import slot, the build qword, and the XDK functions the hooks call (GetCurrentThreadId, XMemFree,
D3DResource AddRef / Release / GetType / destroy, CreateSurface, the surface's GetDesc). Each becomes a choice on
pgr3::title::IsGeometryWars() (src/pgr3_title.h); every gw address was found the same way (identical bytes or a
single `struct` hit).

Idempotent (lines already given their twin say "pgr3-nx gw").

  python -I tools/gw_renut_hooks.py
"""
import json
import os
import re

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
D3D = os.path.join(ROOT, 'app', 'src', 'renut_engine', 'gpu', 'd3d')
HOOKS = [os.path.join(D3D, 'hooks', f) for f in ('device.cpp', 'draw.cpp', 'resource.cpp', 'shader.cpp', 'state.cpp')]
GWMAP = json.load(open(os.path.join(ROOT, 'out', 'pgr3_gw_hookmap.json')))

# PGR3 address -> gw address of the data and the imported XDK functions (out/ scans of 2026-12-01).
DATA = {
    'kRenderStateTable': ('0x825271F0', '0x820E02A8'),
    'kSamplerStateTable': ('0x82527680', '0x820E0738'),
    'kFormatTable': ('0x820E81C8', '0x82001460'),
    'kDeviceCapsVa': ('0x820E83E0', '0x820016D8'),
    'kVdGlobalDeviceImportSlot': ('0x820005A0', '0x82000514'),
    'kGlobalQwordVa': ('0x82527778', '0x820E0880'),
}
IMPORTS = {  # PGR3 sub -> gw sub
    '823C1FD0': '82094AB0', '823C5350': '82094A90', '823D4220': '82030F38', '823D47A0': '820314B8',
    '823D4288': '82030FA0', '823D4338': '82031050', '823D34A0': '82035890', '823D37A8': '82035B98',
}


def load(path):
    raw = open(path, 'rb').read()
    return raw.decode('utf-8').replace('\r\n', '\n'), b'\r\n' in raw


def save(path, s, crlf):
    if crlf:
        s = s.replace('\n', '\r\n')
    open(path, 'wb').write(s.encode('utf-8'))


def ensure_include(s):
    if '#include "pgr3_title.h"' in s:
        return s
    m = re.search(r'^#include [^\n]*\n', s, re.M)
    return s[:m.start()] + '#include "pgr3_title.h"  // pgr3-nx gw: the running executable\n' + s[m.start():]


def main():
    files = HOOKS + [os.path.join(D3D, 'd3d_native_state.cpp')]
    twins = imports = data = 0
    for path in files:
        s, crlf = load(path)
        o = s
        # The data: `constexpr u32 kName = 0xP...;` -> both values and a choice.
        for name, (p, g) in DATA.items():
            pat = re.compile(r'^(constexpr u32 )' + name + r'( = )' + p + r'(?=[;,])', re.M)
            if pat.search(s) and name + 'Pgr3' not in s:
                s = pat.sub(r'\g<1>' + name + 'Pgr3' + r'\g<2>' + p, s, count=1)
                # the declaration line may carry a second constant (kRr6RenderStates): keep it as it was
                line_end = s.index('\n', s.index(name + 'Pgr3'))
                s = s[:line_end + 1] + (
                    f'constexpr u32 {name}Gw = {g};  // pgr3-nx gw: gw.xex\'s (tools/gw_renut_hooks.py)\n'
                    f'#define {name} (::pgr3::title::IsGeometryWars() ? {name}Gw : {name}Pgr3)\n') + s[line_end + 1:]
                data += 1
        # The imported XDK functions: both, and the original name chooses.
        def imp(m):
            nonlocal imports
            sub, callable_, sig = m.group(1), m.group(2), m.group(3)
            if sub not in IMPORTS:
                return m.group(0)
            imports += 1
            gw = IMPORTS[sub]
            args = re.match(r'(\w+)\((.*)\)', sig)
            ret, params = args.group(1), [x.strip() for x in args.group(2).split(',') if x.strip()]
            plist = ', '.join(f'{t} a{i}' for i, t in enumerate(params))
            alist = ', '.join(f'a{i}' for i in range(len(params)))
            body = (f'REX_IMPORT(__imp__sub_{sub}, {callable_}Pgr3, {sig});{m.group(4)}\n'
                    f'REX_IMPORT(__imp__sub_{gw}, {callable_}Gw, {sig});  // pgr3-nx gw: gw.xex\'s\n'
                    f'static inline {ret} {callable_}({plist}) {{\n'
                    f'  return ::pgr3::title::IsGeometryWars() ? {callable_}Gw({alist}) : {callable_}Pgr3({alist});\n'
                    f'}}')
            return body
        s = re.sub(r'^REX_IMPORT\(__imp__sub_([0-9A-F]{8}), (\w+), (\w+\([^)]*\))\);([^\n]*)$', imp, s, flags=re.M)
        # The hook lines' twins.
        out = []
        done = set(re.findall(r"twin of sub_([0-9A-F]{8})", s))
        for line in s.split('\n'):
            out.append(line)
            m = re.match(r'^(\s*)BANJO_RENUT_HOOK(_SHARED)?\(sub_([0-9A-F]{8}), ([^;]+)\);', line)
            if m and 'pgr3-nx gw' not in line and m.group(3) not in done:
                g = GWMAP.get(m.group(3))
                if g:
                    out.append(f'{m.group(1)}BANJO_RENUT_HOOK{m.group(2) or ""}(sub_{g}, {m.group(4)});  '
                               f'// pgr3-nx gw: gw.xex\'s twin of sub_{m.group(3)}')
                    twins += 1
        s = '\n'.join(out)
        if s != o:
            s = ensure_include(s)
            save(path, s, crlf)
    print(f'gw_renut_hooks: {twins} hook twins, {imports} imports, {data} data addresses')


if __name__ == '__main__':
    main()
