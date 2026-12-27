<#
.SYNOPSIS
    Builds AssemblyDisplay (pure x86-64 MASM, zero CRT, zero C/Rust runtime).
    Outputs bin\asusdisplay-gui.exe, bin\asusdisplay.exe, and bin\asm_bench.exe.
#>
$ErrorActionPreference = "Stop"

$vswhere = "${env:ProgramFiles(x86)}\Microsoft Visual Studio\Installer\vswhere.exe"
$vsRoot = if (Test-Path $vswhere) { & $vswhere -latest -products * -property installationPath } else { "C:\Program Files\Microsoft Visual Studio\18\Community" }
$msvcDir = (Get-ChildItem "$vsRoot\VC\Tools\MSVC" | Sort-Object Name -Descending | Select-Object -First 1).FullName
$sdkVer = (Get-ChildItem "${env:ProgramFiles(x86)}\Windows Kits\10\Lib" | Where-Object { Test-Path "$($_.FullName)\um\x64\kernel32.lib" } | Sort-Object Name -Descending | Select-Object -First 1).Name

$ml64   = "$msvcDir\bin\Hostx64\x64\ml64.exe"
$link   = "$msvcDir\bin\Hostx64\x64\link.exe"
$rc     = "${env:ProgramFiles(x86)}\Windows Kits\10\bin\$sdkVer\x64\rc.exe"
$sdkLib = "${env:ProgramFiles(x86)}\Windows Kits\10\Lib\$sdkVer\um\x64"

New-Item -ItemType Directory -Force -Path "build\obj", "bin" | Out-Null

$sw = [System.Diagnostics.Stopwatch]::StartNew()

# 1. Assemble all pure x86-64 MASM source files
$sources = @("mem", "theme", "automation", "protocol", "ddc", "system", "worker", "d2d", "ui", "gui_main", "cli_main", "bench_main")
foreach ($s in $sources) {
    & $ml64 /nologo /c /I"asm" /Fo"build\obj\$s.obj" "asm\$s.asm"
    if ($LASTEXITCODE -ne 0) { throw "ml64 failed on asm\$s.asm" }
}

# 2. Compile Windows application icon resource
& $rc /nologo /fo"build\obj\icon.res" "gui\assets\icon.rc"
if ($LASTEXITCODE -ne 0) { throw "rc failed on icon.rc" }

# 3. Link pure zero-CRT executables (/NODEFAULTLIB, /OPT:REF, /OPT:ICF)
$commonLibs = @(
    "$sdkLib\kernel32.lib",
    "$sdkLib\user32.lib",
    "$sdkLib\gdi32.lib",
    "$sdkLib\dxva2.lib",
    "$sdkLib\advapi32.lib",
    "$sdkLib\shell32.lib"
)
$guiLibs = $commonLibs + @(
    "$sdkLib\d2d1.lib",
    "$sdkLib\dwrite.lib",
    "$sdkLib\dwmapi.lib"
)

# 3a. GUI: bin\asusdisplay-gui.exe
& $link /nologo /NODEFAULTLIB /SUBSYSTEM:WINDOWS /ENTRY:WinMainCRTStartup /OPT:REF /OPT:ICF /MERGE:.rdata=.text `
    /OUT:"bin\asusdisplay-gui.exe" `
    build\obj\mem.obj build\obj\theme.obj build\obj\automation.obj build\obj\protocol.obj `
    build\obj\ddc.obj build\obj\system.obj build\obj\worker.obj build\obj\d2d.obj build\obj\ui.obj `
    build\obj\gui_main.obj build\obj\icon.res `
    @guiLibs
if ($LASTEXITCODE -ne 0) { throw "link failed for asusdisplay-gui.exe" }

# 3b. CLI: bin\asusdisplay.exe
& $link /nologo /NODEFAULTLIB /SUBSYSTEM:CONSOLE /ENTRY:mainCRTStartup /OPT:REF /OPT:ICF /MERGE:.rdata=.text `
    /OUT:"bin\asusdisplay.exe" `
    build\obj\mem.obj build\obj\protocol.obj build\obj\ddc.obj build\obj\cli_main.obj `
    @commonLibs
if ($LASTEXITCODE -ne 0) { throw "link failed for asusdisplay.exe" }

# 3c. Benchmark Suite: bin\asm_bench.exe
& $link /nologo /NODEFAULTLIB /SUBSYSTEM:CONSOLE /ENTRY:mainCRTStartup /OPT:REF /OPT:ICF `
    /OUT:"bin\asm_bench.exe" `
    build\obj\mem.obj build\obj\automation.obj build\obj\protocol.obj build\obj\bench_main.obj `
    "$sdkLib\kernel32.lib" "$sdkLib\user32.lib"
if ($LASTEXITCODE -ne 0) { throw "link failed for asm_bench.exe" }

$sw.Stop()
Write-Output ("ASM_BUILD_SECONDS={0:N3}" -f $sw.Elapsed.TotalSeconds)
Get-Item "bin\asusdisplay-gui.exe", "bin\asusdisplay.exe", "bin\asm_bench.exe" | Select-Object Name, Length | Format-Table -AutoSize
