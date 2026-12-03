# pgr3-nx (2026-12-01, from katamari-nx's): the Switch package (the request's step 7), as banjo-nx's builds/ folders:
#   builds/<date>_<time>_<name>/
#     COPY_TO_SD_switch_pgr3-nx/   katamari-nx.nro, katamari.toml (dist's renut.toml; named renut.toml in a
#                                      KATAMARI_BUILTIN_CONFIG=OFF build), configs/ (renut.toml, renut_play.toml,
#                                      renut_ab.toml and the rest), deko3d_shaders.bin (the prebuilt DKSH cache),
#                                      game_root/ (your game files)
#     COPY_TO_SD_ROOT/atmosphere/contents/05D6EA1333487100/exefs/main.npdm   (the four-core forwarder NPDM; only with
#                                      -FourCore since rc6: the user runs on three cores)
#     katamari-nx.elf                  the unstripped ELF of this NRO (profiles map to it)
#     katamari-nx-guard.elf            with -Guard: the guard NRO's ELF (the NRO itself is
#                                      COPY_TO_SD_switch_pgr3-nx/katamari-nx-guard.nro)
#     source_<commit>.tgz              the source snapshot (git archive of the commit; no game data, no generated code)
#     README.txt, PACKAGE_NOTES.txt
# Nothing of the game's data goes in by default (the NRO holds the recompiled code; the DKSH cache is compiled shader
# code). katamari-nx (2026-10-31, the user's request, for their own SD card): -GameRoot copies the extracted disc into
# game_root and -Dlc the DLC packages into dlc (installed at the first start). Never into git, never uploaded.
#   powershell -File tools/package_switch.ps1 -Name pgo_lto [-Build app\out\switch-pgo-use] [-Notes <file>]
#       [-GameRoot D:\beautifulkatamari\game] [-Dlc D:\beautifulkatamari\dlc] [-Guard app\out\switch-guard]
# -Guard (pokersmash-nx, 2026-11-25): the guard NRO of tools/build_switch_guard.bat beside the everyday one, for a
# console guard run of the copies (the console is the only place their own ARM code is checked on hardware).
param([string]$Name = "package", [string]$Build = "app\out\switch", [string]$Notes = "", [string]$GameRoot = "",
      [string]$Dlc = "", [switch]$FourCore, [string]$Guard = "")
$ErrorActionPreference = "Stop"
$root = Split-Path -Parent $PSScriptRoot
$free = (Get-PSDrive D).Free / 1GB
if ($free -lt 2) { throw ("D: has {0:N1} GB free: not packaging (the request: stop and say so)" -f $free) }
$b = Join-Path $root $Build
$nro = Join-Path $b "renut.nro"
$elf = Join-Path $b "renut"
if (-not (Test-Path $nro)) { throw "no NRO at $nro" }
$stamp = Get-Date -Format "yyyy-MM-dd_HHmm"
$out = Join-Path (Split-Path -Parent $root) "builds\${stamp}_$Name"
$sd = Join-Path $out "COPY_TO_SD_switch_pgr3-nx"
New-Item -ItemType Directory -Force $sd, (Join-Path $sd "configs"), (Join-Path $sd "game_root") | Out-Null
Copy-Item $nro (Join-Path $sd "pgr3-nx.nro")
$dist = Join-Path $root "dist\switch\pgr3-nx"
# The one toml the NRO reads (src/renut_app.h, OnConfigurePaths): under any other name it does nothing on the console.
$builtin = Select-String -Path (Join-Path $b "CMakeCache.txt") -Pattern "^KATAMARI_BUILTIN_CONFIG:BOOL=ON" -Quiet
# pgr3-nx (2026-12-03, the user, for the release: "make sure you turn off all logging but crash logs"): the play settings
# (no log, no profiler, no diagnostics) as the package's toml; the logging ones stay in configs/.
Copy-Item (Join-Path $dist "renut_play.toml") (Join-Path $sd $(if ($builtin) { "pgr3.toml" } else { "renut.toml" }))
Copy-Item (Join-Path $dist "renut.toml"), (Join-Path $dist "renut_play.toml"), (Join-Path $dist "renut_ab.toml") (Join-Path $sd "configs")
Copy-Item (Join-Path $dist "configs\*.toml") (Join-Path $sd "configs")
$cache = Join-Path $root "out\ryu_cache\deko3d_shaders.bin"  # pgr3-nx: the DKSH cache made from the Ryujinx runs
if (Test-Path $cache) { Copy-Item $cache $sd }
if ($Guard) {
    $g = Join-Path $root $Guard
    if (-not (Test-Path (Join-Path $g "renut.nro"))) { throw "no guard NRO at $g" }
    $gcache = Join-Path $g "CMakeCache.txt"
    if ((Test-Path $gcache) -and -not (Select-String -Path $gcache -Pattern '^SASRT_HOT_GUARD_FORMS:BOOL=(ON|1|TRUE|YES|Y)$' -Quiet)) {
        throw "$g was not built with the guard forms (SASRT_HOT_GUARD_FORMS): not a guard NRO"
    }
    Copy-Item (Join-Path $g "renut.nro") (Join-Path $sd "pgr3-nx-guard.nro")
    if (Test-Path (Join-Path $g "renut")) { Copy-Item (Join-Path $g "renut") (Join-Path $out "pgr3-nx-guard.elf") }
}
if ($GameRoot) {
    $need = ((Get-ChildItem $GameRoot -Recurse -File | Measure-Object -Sum Length).Sum + 1GB) / 1GB
    if ((Get-PSDrive D).Free / 1GB -lt $need) { throw ("D: has too little space for the game files ({0:N1} GB needed)" -f $need) }
    & robocopy $GameRoot (Join-Path $sd "game_root") /E /NFL /NDL /NJH /NJS /NP | Out-Null
    if ($LASTEXITCODE -ge 8) { throw "robocopy of the game files failed ($LASTEXITCODE)" }
} else {
    Set-Content -Path (Join-Path $sd "game_root\PUT_YOUR_GAME_FILES_HERE.txt") -Encoding ascii -Value `
        "Extract your own Project Gotham Racing 3 disc here (with title update 5's default.xexp and gw.xexp beside the .xex files): default.xex, gw.xex, Game/, UI/, GeometryWars/, Materials/ (README.txt)."
}
# pgr3-nx: no DLC folder (none was given for this port).
# pgr3-nx: no four-core forwarder (katamari-nx's NPDM carries its own title ID).
if (Test-Path $elf) { Copy-Item $elf (Join-Path $out "pgr3-nx.elf") }
Copy-Item (Join-Path $root "dist\switch\README.txt") $out
if ($Notes) { Copy-Item $Notes (Join-Path $out "PACKAGE_NOTES.txt") }
Push-Location $root
try {
    $sha = (& git rev-parse --short=12 HEAD).Trim()
    & git archive --format=tar.gz -o (Join-Path $out "source_$sha.tgz") HEAD
} finally { Pop-Location }
$md5 = (Get-FileHash -Algorithm MD5 (Join-Path $sd "pgr3-nx.nro")).Hash.ToLower()
Write-Output "package: $out"
Write-Output ("NRO {0:N1} MB, md5 {1}; commit {2}" -f ((Get-Item (Join-Path $sd "pgr3-nx.nro")).Length / 1MB), $md5, $sha)
Get-ChildItem -Recurse $out | Where-Object { -not $_.PSIsContainer } | Select-Object FullName, Length | Format-Table -AutoSize
