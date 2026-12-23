$ErrorActionPreference = "Stop"
$root = Split-Path -Parent $MyInvocation.MyCommand.Path
$outDir = Join-Path $root "dist"
New-Item -ItemType Directory -Force -Path $outDir | Out-Null

# Locate LLVM-MinGW (winget installs under WinGet\Links or Packages)
$cc = (Get-Command "x86_64-w64-mingw32-clang" -ErrorAction SilentlyContinue).Source
$windres = (Get-Command "x86_64-w64-mingw32-windres" -ErrorAction SilentlyContinue).Source
if (-not $cc) {
    $pkgBin = Get-ChildItem "$env:LOCALAPPDATA\Microsoft\WinGet\Packages\MartinStorsjo.LLVM-MinGW*" -Recurse -Filter "x86_64-w64-mingw32-clang.exe" -ErrorAction SilentlyContinue | Select-Object -First 1
    if ($pkgBin) {
        $binDir = $pkgBin.DirectoryName
        $cc = Join-Path $binDir "x86_64-w64-mingw32-clang.exe"
        $windres = Join-Path $binDir "x86_64-w64-mingw32-windres.exe"
    }
}
if (-not $cc) { throw "Could not find x86_64-w64-mingw32-clang.exe" }

Write-Host "Packing sprites..."
python (Join-Path $root "tools\pack_sprites.py")
if ($LASTEXITCODE -ne 0) { throw "pack_sprites.py failed" }

$resObj = Join-Path $outDir "gato_res.o"
$exeOut = Join-Path $outDir "Gatito.exe"

Write-Host "Compiling resources..."
& $windres (Join-Path $root "src\gato.rc") -O coff -o $resObj
if ($LASTEXITCODE -ne 0) { throw "windres failed" }

Write-Host "Compiling Gatito.exe..."
& $cc `
    -std=c11 -Os -flto -fno-asynchronous-unwind-tables -fno-ident `
    -Wall -Wextra -Werror `
    -municode -mwindows `
    (Join-Path $root "src\main.c") $resObj `
    -o $exeOut `
    "-Wl,--gc-sections,-s,--strip-all" `
    -luser32 -lgdi32 -lshell32 -ladvapi32 -lkernel32 -lm
if ($LASTEXITCODE -ne 0) { throw "clang failed" }

Remove-Item $resObj -Force -ErrorAction SilentlyContinue
$info = Get-Item $exeOut
Write-Host ("Built successfully: {0} ({1:N1} KB)" -f $info.FullName, ($info.Length / 1KB))
