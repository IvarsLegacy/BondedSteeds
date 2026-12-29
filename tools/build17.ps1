# Builds the Skyrim 1.7 beta DLL of Bonded Steeds (same sources, alandtse's CommonLibSSE-NG 22.x) in build17\,
# so the normal SE/AE build stays untouched. Pattern from Legende's tools/build17.ps1.
#   COMMONLIB17_PATH   CommonLibSSE-NG checkout (default C:/SkyrimMods/lib/commonlibsse-ng-alandtse)
$ErrorActionPreference = 'Stop'
$proj = (Resolve-Path "$PSScriptRoot\..").Path
$lib = if ($env:COMMONLIB17_PATH) { $env:COMMONLIB17_PATH } else { 'C:/SkyrimMods/lib/commonlibsse-ng-alandtse' }
if (-not (Test-Path "$lib\xmake.lua")) { throw "CommonLibSSE-NG for 1.7 not found: $lib" }
$work = if ($env:BS_BUILD17_DIR) { $env:BS_BUILD17_DIR } else { "$proj\build17" }   # e.g. a build drive outside the source tree
New-Item -ItemType Directory -Force $work | Out-Null
Copy-Item "$proj\tools\build17\xmake.lua" "$work\xmake.lua" -Force
$env:PATH = "C:\SkyrimMods\tools\xmake;$env:PATH"
if (-not $env:CURL_CA_BUNDLE -and (Test-Path 'G:\HeartboundVoice\ca-bundle.pem')) { $env:CURL_CA_BUNDLE = 'G:\HeartboundVoice\ca-bundle.pem' }
$env:COMMONLIB_PATH = $lib
$env:BS_ROOT = $proj -replace '\\', '/'
$env:XSE_TES5_MODS_PATH = "$work\install"   # keep the library's install step out of the game folder
Push-Location $work
try {
    xmake f -P . -p windows -a x64 -m release --skyrim_vr=n -y *> "$work\build.log"
    xmake -P . -y *>> "$work\build.log"
    if ($LASTEXITCODE -ne 0) { Get-Content "$work\build.log" | Where-Object { $_ -match 'error' } | Select-Object -First 30; throw 'BUILD FAILED' }
} finally { Pop-Location }
Get-Item "$work\build\windows\x64\release\BondedSteeds.dll" | Select-Object FullName, Length, LastWriteTime
