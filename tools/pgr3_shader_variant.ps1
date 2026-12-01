# pgr3-nx (2026-12-02): one shader variant for a console A/B without an NRO build: tools/switch_shaders.ps1 with the
# translator's switches set, then its GLSL package and a DKSH cache made from the pipeline lists, both copied to
# out/variants/NAME (deko3d_glsl.bin goes beside the NRO on the card: the runtime reads it before the built-in one).
#   powershell -File tools/pgr3_shader_variant.ps1 -Name v0_old -Acyclic 0 -Cube 0
param([string]$Name, [string]$Acyclic = "1", [string]$Cube = "1")
# "Continue": the translator's census lines on stderr would end the script under "Stop" (switch_shaders.ps1's note);
# every native call checks $LASTEXITCODE.
$ErrorActionPreference = "Continue"
$root = Split-Path -Parent $PSScriptRoot
$out = Join-Path $root "out\variants\$Name"
New-Item -ItemType Directory -Force $out | Out-Null
$env:RENUT_RECOMP_ACYCLIC_REORDER = $Acyclic
$env:RENUT_CUBE_REGISTERS = $Cube
try {
    powershell -NoProfile -ExecutionPolicy Bypass -File (Join-Path $root "tools\switch_shaders.ps1") *> (Join-Path $out "switch_shaders.log")
    if ($LASTEXITCODE -ne 0) { throw "switch_shaders.ps1 failed" }
} finally {
    Remove-Item Env:\RENUT_RECOMP_ACYCLIC_REORDER -ErrorAction SilentlyContinue
    Remove-Item Env:\RENUT_CUBE_REGISTERS -ErrorAction SilentlyContinue
}
Copy-Item (Join-Path $root "app\out\renut_switch\deko3d_glsl.bin") $out -Force
$lists = @("out\ryu_cache\pipeline_list_ryu1.bin", "out\ryu_cache\pipeline_list_ryuglare3.bin", "out\ryu_cache\pipeline_list_ryuglare6.bin",
           "out\ryu_cache\pipeline_list_ryugw1.bin", "out\console_runs\con1\pipeline_list.bin", "out\console_runs\con2\pipeline_list.bin")
$args = @("tools\deko3d_variant_cache.py", "--generic")
foreach ($l in $lists) { $args += @("--list", (Join-Path $root $l)) }
$args += @("--runtime-log", (Join-Path $root "out\console_runs\con1\renut_001.log"), "--runtime-log", (Join-Path $root "out\console_runs\con2\renut_003.log"))
$args += @("--out", (Join-Path $out "deko3d_shaders.bin"))
Push-Location $root
try { & C:\Python314\python.exe @args *> (Join-Path $out "cache.log") } finally { Pop-Location }
if ($LASTEXITCODE -ne 0) { throw "deko3d_variant_cache.py failed" }
Get-ChildItem $out | Select-Object Name, Length | Out-String
