<#
.SYNOPSIS
    Builds (and optionally packages) retro.cpp for clean Windows 7 SP1 x64 (0x0601, MSVCRT runtime).

.DESCRIPTION
    Performs preflight checks on the MinGW-w64 MSVCRT toolchain, CMake, Ninja,
    and optional Vulkan build dependencies, then configures and compiles
    retro.exe, retro-server.exe, and (if available) ggml-vulkan.dll.
    Supports both single-dash PowerShell flags (-ToolchainDir) and GNU/POSIX
    double-dash flags (--toolchain-dir).
#>

$ErrorActionPreference = "Stop"
$stopwatch = [System.Diagnostics.Stopwatch]::StartNew()

function Write-Info([string]$msg) {
    Write-Host "[INFO] " -NoNewline -ForegroundColor DarkGray
    Write-Host $msg -ForegroundColor Gray
}

function Write-Ok([string]$msg, [switch]$Highlight) {
    Write-Host "[OK]   " -NoNewline -ForegroundColor Green
    if ($Highlight) {
        Write-Host $msg -ForegroundColor Green
    } else {
        Write-Host $msg -ForegroundColor Gray
    }
}

function Write-Warn([string]$msg) {
    Write-Host "[WARN] " -NoNewline -ForegroundColor Yellow
    Write-Host $msg -ForegroundColor Gray
}

function Fail-Build([string]$msg, [string]$hint = "", [int]$code = 1) {
    Write-Host "[ERR]  " -NoNewline -ForegroundColor Red
    Write-Host $msg -ForegroundColor White
    if ($hint) {
        Write-Host "       Hint: $hint" -ForegroundColor DarkGray
    }
    exit $code
}

function Show-Help {
    Write-Host ""
    Write-Host "retro.cpp Build Script" -ForegroundColor White
    Write-Host "Usage: .\build-win7.ps1 [options]" -ForegroundColor Gray
    Write-Host ""
    Write-Host "Options (both -Flag and --flag styles supported, case-insensitive):" -ForegroundColor Gray
    Write-Host "  -h, -help, --help              Show this help message and exit" -ForegroundColor Gray
    Write-Host "  -ToolchainDir, --toolchain-dir <path>" -ForegroundColor Gray
    Write-Host "      (alias: -MinGWDir, --mingw-dir) Portable MinGW-w64 MSVCRT path (default: C:\mingw64-win7)" -ForegroundColor DarkGray
    Write-Host "  -BuildDir, --build-dir <path>  CMake build directory (default: build-win7)" -ForegroundColor Gray
    Write-Host "  -Clean, --clean                Wipe build directory before configuring (keeps cached vulkan-deps)" -ForegroundColor Gray
    Write-Host "  -Jobs, --jobs <n>              Parallel compile jobs (default: auto-detect CPU threads)" -ForegroundColor Gray
    Write-Host "  -Package, --package            Create portable ZIP archive in dist\ after build" -ForegroundColor Gray
    Write-Host ""
    Write-Host "Examples:" -ForegroundColor Gray
    Write-Host "  .\build-win7.ps1" -ForegroundColor DarkGray
    Write-Host "  .\build-win7.ps1 --toolchain-dir D:\Tools\mingw64-win7 --clean --package" -ForegroundColor DarkGray
    Write-Host "  .\build-win7.ps1 -ToolchainDir D:\Tools\mingw64-win7 -Jobs 8 -Package" -ForegroundColor DarkGray
    Write-Host ""
}

function Invoke-NativeAllowStderr([scriptblock]$Action) {
    $prev = $ErrorActionPreference
    $ErrorActionPreference = "Continue"
    try {
        & $Action
    } finally {
        $ErrorActionPreference = $prev
    }
}

function To-CMakePath([string]$p) {
    return ($p -replace "\\", "/")
}

function Normalize-FlagName([string]$token) {
    if ($token -match "^--(.+)$") {
        return ($Matches[1].ToLowerInvariant() -replace "-", "")
    }
    if ($token -match "^-(.+)$") {
        return ($Matches[1].ToLowerInvariant() -replace "-", "")
    }
    return ""
}

# Defaults
$ToolchainDir = "C:\mingw64-win7"
$BuildDir     = "build-win7"
$Clean        = $false
$Jobs         = 0
$Package      = $false

# Parse $args directly so --help or unknown flags are never captured positionally
$rawArgs = @($args)
for ($idx = 0; $idx -lt $rawArgs.Count; $idx++) {
    $tok = [string]$rawArgs[$idx]
    if (-not $tok.StartsWith("-")) {
        Fail-Build "Unexpected positional argument: '$tok'" "Run '.\build-win7.ps1 --help' to see supported options."
    }

    $inlineVal = $null
    $flagPart  = $tok
    if ($tok -match "^(-{1,2}[A-Za-z0-9_-]+?)[:=](.*)$") {
        $flagPart  = $Matches[1]
        $inlineVal = $Matches[2]
    }

    $norm = Normalize-FlagName $flagPart
    switch ($norm) {
        { $_ -in @("h", "help") } {
            Show-Help
            exit 0
        }
        { $_ -in @("toolchaindir", "mingwdir") } {
            if ($null -ne $inlineVal) {
                $ToolchainDir = $inlineVal
            } else {
                if ($idx + 1 -ge $rawArgs.Count -or [string]$rawArgs[$idx + 1] -match "^-") {
                    Fail-Build "Missing value for '$flagPart'." "Pass a directory path, e.g. --toolchain-dir C:\mingw64-win7."
                }
                $idx++
                $ToolchainDir = [string]$rawArgs[$idx]
            }
        }
        "builddir" {
            if ($null -ne $inlineVal) {
                $BuildDir = $inlineVal
            } else {
                if ($idx + 1 -ge $rawArgs.Count -or [string]$rawArgs[$idx + 1] -match "^-") {
                    Fail-Build "Missing value for '$flagPart'." "Pass a directory path, e.g. --build-dir build-win7."
                }
                $idx++
                $BuildDir = [string]$rawArgs[$idx]
            }
        }
        "clean" {
            $Clean = $true
        }
        "jobs" {
            $valStr = $inlineVal
            if ($null -eq $valStr) {
                if ($idx + 1 -ge $rawArgs.Count -or [string]$rawArgs[$idx + 1] -match "^-") {
                    Fail-Build "Missing integer value for '$flagPart'." "Pass a positive integer, e.g. --jobs 8."
                }
                $idx++
                $valStr = [string]$rawArgs[$idx]
            }
            $parsedJobs = 0
            if (-not [int]::TryParse($valStr, [ref]$parsedJobs) -or $parsedJobs -le 0) {
                Fail-Build "Invalid value '$valStr' for '$flagPart' (expected integer > 0)."
            }
            $Jobs = $parsedJobs
        }
        "package" {
            $Package = $true
        }
        default {
            Fail-Build "Unknown option: '$tok'" "Run '.\build-win7.ps1 --help' to see supported options."
        }
    }
}

$RepoRoot      = $PSScriptRoot
$ToolchainPath = $ToolchainDir.TrimEnd("\", "/")
$ToolchainBin  = Join-Path $ToolchainPath "bin"

if ([System.IO.Path]::IsPathRooted($BuildDir)) {
    $BuildPath = $BuildDir.TrimEnd("\", "/")
} else {
    $BuildPath = (Join-Path $RepoRoot $BuildDir).TrimEnd("\", "/")
}

if ($Jobs -le 0) {
    $cpuCount = [Environment]::ProcessorCount
    if ($cpuCount -le 0 -and $env:NUMBER_OF_PROCESSORS) {
        [int]::TryParse($env:NUMBER_OF_PROCESSORS, [ref]$cpuCount) | Out-Null
    }
    $Jobs = [Math]::Max(1, $cpuCount)
}

Write-Host ""
Write-Host "retro.cpp Build" -ForegroundColor White
Write-Info "Repository   : $RepoRoot"
Write-Info "ToolchainDir : $ToolchainPath"
Write-Info "BuildDir     : $BuildPath"
Write-Info "ParallelJobs : $Jobs"
Write-Host ""
Write-Info "Running preflight dependency checks..."

# 1. Toolchain verification (existence, target triple, MSVCRT vs UCRT)
if (-not (Test-Path -LiteralPath $ToolchainPath -PathType Container)) {
    Fail-Build "Toolchain directory not found: '$ToolchainPath'" `
        "Install MinGW-w64 x86_64 (MSVCRT, POSIX threads, SEH) or pass --toolchain-dir <path>."
}

$gccExe     = Join-Path $ToolchainBin "gcc.exe"
$gxxExe     = Join-Path $ToolchainBin "g++.exe"
$windresExe = Join-Path $ToolchainBin "windres.exe"

foreach ($tool in @($gccExe, $gxxExe, $windresExe)) {
    if (-not (Test-Path -LiteralPath $tool -PathType Leaf)) {
        Fail-Build "Required compiler binary missing: '$tool'" `
            "Ensure '$ToolchainPath' is a complete MinGW-w64 x86_64 toolchain containing bin\gcc.exe, g++.exe, and windres.exe."
    }
}

# Prepend ToolchainDir\bin to PATH so CMake, Ninja, and subtools use this compiler first
$env:PATH = "$ToolchainBin;$env:PATH"

$targetTriple = (& $gxxExe -dumpmachine 2>$null | Select-Object -First 1)
if ($LASTEXITCODE -ne 0 -or [string]::IsNullOrWhiteSpace($targetTriple)) {
    Fail-Build "Failed to query compiler target triple from '$gxxExe'."
}
$targetTriple = $targetTriple.Trim()
if ($targetTriple -ne "x86_64-w64-mingw32") {
    Fail-Build "Unsupported compiler target '$targetTriple' (expected 'x86_64-w64-mingw32')." `
        "Use a 64-bit MinGW-w64 toolchain targeting x86_64-w64-mingw32."
}

$gxxVerboseLines = Invoke-NativeAllowStderr { & $gxxExe -v 2>&1 } | ForEach-Object { $_.ToString() }
$gccVersionLine = ($gxxVerboseLines | Where-Object { $_ -match "gcc version" } | Select-Object -First 1)
$gccVersionText = if ($gccVersionLine) { $gccVersionLine.Trim() } else { "unknown gcc version" }

# Probe C runtime headers for _UCRT vs MSVCRT (UCRT breaks clean Windows 7 SP1 without KB2999226)
$crtProbeSrc = "#include <stdio.h>`n#ifdef _UCRT`nRETRO_CRT_UCRT`n#else`nRETRO_CRT_MSVCRT`n#endif`n"
$crtProbeOut = (Invoke-NativeAllowStderr { $crtProbeSrc | & $gxxExe -E -P -x c++ - 2>$null } | ForEach-Object { $_.ToString() }) -join "`n"
$isUcrt = ($crtProbeOut -match "RETRO_CRT_UCRT") -or (($gxxVerboseLines -join "`n") -match "--with-default-msvcrt=ucrt")
if ($isUcrt) {
    Fail-Build "Detected UCRT MinGW-w64 runtime ($gccVersionText)." `
        "Clean Windows 7 SP1 systems without KB2999226 cannot load UCRT DLLs. Use an MSVCRT MinGW-w64 build (e.g. WinLibs x86_64-msvcrt-posix-seh)."
}

Write-Ok "Toolchain : $targetTriple | Runtime: MSVCRT | $gccVersionText"

# 2. CMake check (>= 3.21 required for CMakePresets.json v3)
$cmakeCmd = Get-Command "cmake" -ErrorAction SilentlyContinue
if (-not $cmakeCmd) {
    Fail-Build "CMake was not found in PATH." `
        "Install CMake >= 3.21 and ensure cmake.exe is in PATH."
}
$cmakeVerOut = (& $cmakeCmd.Source --version 2>$null | Select-Object -First 1)
if ($cmakeVerOut -match "(\d+\.\d+(\.\d+)?)") {
    $cmakeVerStr = $Matches[1]
    $cmakeVer = [version]$cmakeVerStr
    if ($cmakeVer -lt [version]"3.21.0") {
        Fail-Build "CMake $cmakeVerStr is too old (CMake >= 3.21 required for CMakePresets.json)." `
            "Upgrade CMake to 3.21 or newer."
    }
    Write-Ok "CMake     : $cmakeVerStr ($($cmakeCmd.Source))"
} else {
    Fail-Build "Unable to parse CMake version output: '$cmakeVerOut'"
}

# 3. Ninja check
$ninjaCmd = Get-Command "ninja" -ErrorAction SilentlyContinue
if (-not $ninjaCmd) {
    Fail-Build "Ninja build tool was not found in PATH or '$ToolchainBin'." `
        "Install Ninja and ensure ninja.exe is available in PATH or '$ToolchainBin'."
}
$ninjaVerOut = (& $ninjaCmd.Source --version 2>$null | Select-Object -First 1)
if ($LASTEXITCODE -ne 0 -or [string]::IsNullOrWhiteSpace($ninjaVerOut)) {
    Fail-Build "Failed to query Ninja version from '$($ninjaCmd.Source)'."
}
Write-Ok "Ninja     : $($ninjaVerOut.Trim()) ($($ninjaCmd.Source))"

# 4. Optional Vulkan headers + glslc check (for ggml-vulkan.dll)
$useVulkan = $false
$vulkanPrefix = ""
$vulkanGlslc  = ""

$candidatePrefixes = @(
    (Join-Path $BuildPath "vulkan-deps\mingw64"),
    (Join-Path $RepoRoot "build-win7\vulkan-deps\mingw64"),
    (Join-Path $RepoRoot "vulkan-deps\mingw64")
)

foreach ($cand in $candidatePrefixes) {
    $vkHeader = Join-Path $cand "include\vulkan\vulkan_core.h"
    $spvHeader = Join-Path $cand "include\spirv\unified1\spirv.hpp"
    $glslcCand = Join-Path $cand "bin\glslc.exe"
    if ((Test-Path -LiteralPath $vkHeader -PathType Leaf) -and
        (Test-Path -LiteralPath $spvHeader -PathType Leaf) -and
        (Test-Path -LiteralPath $glslcCand -PathType Leaf)) {
        $useVulkan = $true
        $vulkanPrefix = $cand
        $vulkanGlslc  = $glslcCand
        break
    }
}

if (-not $useVulkan -and $env:VULKAN_SDK) {
    $vkHeader = Join-Path $env:VULKAN_SDK "Include\vulkan\vulkan_core.h"
    $glslcCand = Join-Path $env:VULKAN_SDK "Bin\glslc.exe"
    if ((Test-Path -LiteralPath $vkHeader -PathType Leaf) -and
        (Test-Path -LiteralPath $glslcCand -PathType Leaf)) {
        $useVulkan = $true
        $vulkanPrefix = $env:VULKAN_SDK
        $vulkanGlslc  = $glslcCand
    }
}

if (-not $useVulkan) {
    $glslcCmd = Get-Command "glslc.exe" -ErrorAction SilentlyContinue
    $tcVkHeader = Join-Path $ToolchainPath "include\vulkan\vulkan_core.h"
    if ($glslcCmd -and (Test-Path -LiteralPath $tcVkHeader -PathType Leaf)) {
        $useVulkan = $true
        $vulkanPrefix = $ToolchainPath
        $vulkanGlslc  = $glslcCmd.Source
    }
}

if ($useVulkan) {
    $glslcDir = Split-Path -Parent $vulkanGlslc
    $env:PATH = "$glslcDir;$env:PATH"
    Write-Ok "Vulkan    : glslc + headers found ($vulkanGlslc) -> building ggml-vulkan.dll"
} else {
    Write-Warn "Vulkan headers / glslc.exe not found -> building CPU-only (-DGGML_VULKAN=OFF)"
}

# 5. Optional -Clean before configuring
if ($Clean -and (Test-Path -LiteralPath $BuildPath)) {
    $cachedVkDeps = Join-Path $BuildPath "vulkan-deps"
    if (Test-Path -LiteralPath $cachedVkDeps) {
        Write-Info "Cleaning '$BuildPath' (preserving 'vulkan-deps')..."
        Get-ChildItem -LiteralPath $BuildPath -Force | Where-Object { $_.Name -ne "vulkan-deps" } | ForEach-Object {
            Remove-Item -LiteralPath $_.FullName -Recurse -Force
        }
    } else {
        Write-Info "Cleaning '$BuildPath'..."
        Remove-Item -LiteralPath $BuildPath -Recurse -Force
    }
}

Write-Host ""
Write-Info "Configuring CMake preset 'win7-mingw64-release'..."

$cmakeConfigureArgs = @(
    "--preset", "win7-mingw64-release",
    "-S", (To-CMakePath $RepoRoot),
    "-B", (To-CMakePath $BuildPath),
    "-DCMAKE_C_COMPILER=$(To-CMakePath $gccExe)",
    "-DCMAKE_CXX_COMPILER=$(To-CMakePath $gxxExe)",
    "-DCMAKE_RC_COMPILER=$(To-CMakePath $windresExe)"
)

if ($useVulkan) {
    $cmakeConfigureArgs += @(
        "-DGGML_VULKAN=ON",
        "-DGGML_VULKAN_DYNAMIC_LOAD=ON",
        "-DCMAKE_PREFIX_PATH=$(To-CMakePath $vulkanPrefix)",
        "-DVulkan_GLSLC_EXECUTABLE=$(To-CMakePath $vulkanGlslc)"
    )
} else {
    $cmakeConfigureArgs += @(
        "-DGGML_VULKAN=OFF",
        "-DGGML_VULKAN_DYNAMIC_LOAD=OFF"
    )
}

Invoke-NativeAllowStderr { & $cmakeCmd.Source @cmakeConfigureArgs }
if ($LASTEXITCODE -ne 0) {
    Fail-Build "CMake configuration failed with exit code $LASTEXITCODE." "" $LASTEXITCODE
}

$buildTargets = @("retro", "retro-server")
if ($useVulkan) {
    $buildTargets += "ggml-vulkan"
}

Write-Host ""
Write-Info "Building targets ($($buildTargets -join ', ')) with $Jobs parallel job(s)..."

$cmakeBuildArgs = @(
    "--build", (To-CMakePath $BuildPath),
    "--config", "Release",
    "--target"
) + $buildTargets + @("-j", "$Jobs")

Invoke-NativeAllowStderr { & $cmakeCmd.Source @cmakeBuildArgs }
if ($LASTEXITCODE -ne 0) {
    Fail-Build "Build failed with exit code $LASTEXITCODE." "" $LASTEXITCODE
}

$stopwatch.Stop()
$elapsed = $stopwatch.Elapsed.ToString("mm\:ss\.ff")

$binDir = Join-Path $BuildPath "bin"
Write-Host ""
Write-Ok "Build completed in $elapsed" -Highlight
if (Test-Path -LiteralPath $binDir -PathType Container) {
    Write-Info "Artifacts in '$binDir':"
    Get-ChildItem -LiteralPath $binDir -File | Sort-Object Name | ForEach-Object {
        $sizeMb = [Math]::Round($_.Length / 1MB, 2)
        Write-Host ("  {0,-30} {1,8:N2} MB" -f $_.Name, $sizeMb) -ForegroundColor Gray
    }
} else {
    Fail-Build "Expected output directory '$binDir' was not created."
}

# 6. Optional portable ZIP packaging (-Package / --package)
if ($Package) {
    Write-Host ""
    $cmakeListsPath = Join-Path $RepoRoot "CMakeLists.txt"
    $retroVer   = "0.1"
    $retroBuild = "14"
    if (Test-Path -LiteralPath $cmakeListsPath -PathType Leaf) {
        $cmakeTxt = Get-Content -LiteralPath $cmakeListsPath -Raw
        if ($cmakeTxt -match 'set\s*\(\s*RETRO_VERSION\s+"([^"]+)"\s*\)') {
            $retroVer = $Matches[1]
        }
        if ($cmakeTxt -match 'set\s*\(\s*RETRO_BUILD\s+"([^"]+)"\s*\)') {
            $retroBuild = $Matches[1]
        }
    }

    $distDir = Join-Path $RepoRoot "dist"
    if (-not (Test-Path -LiteralPath $distDir -PathType Container)) {
        New-Item -ItemType Directory -Path $distDir -Force | Out-Null
    }

    $zipName = "retro.cpp-v$retroVer-build$retroBuild-win7-x64.zip"
    $zipPath = Join-Path $distDir $zipName
    if (Test-Path -LiteralPath $zipPath) {
        Remove-Item -LiteralPath $zipPath -Force
    }

    foreach ($reqExe in @("retro.exe", "retro-server.exe")) {
        if (-not (Test-Path -LiteralPath (Join-Path $binDir $reqExe) -PathType Leaf)) {
            Fail-Build "Cannot package release: '$reqExe' missing in '$binDir'."
        }
    }

    $runtimeFiles = @(Get-ChildItem -LiteralPath $binDir -File | Where-Object {
        $_.Name -in @("retro.exe", "retro-server.exe") -or $_.Extension -ieq ".dll"
    } | Sort-Object Name)

    $docFiles = @()
    foreach ($rootFile in @("LICENSE", "README.md")) {
        $p = Join-Path $RepoRoot $rootFile
        if (Test-Path -LiteralPath $p -PathType Leaf) {
            $docFiles += Get-Item -LiteralPath $p
        } else {
            Write-Warn "Root file '$rootFile' not found; skipping from release archive."
        }
    }

    Write-Info "Packaging portable release '$zipName' ($($runtimeFiles.Count) runtime binaries/DLLs + docs + empty models/)..."

    Add-Type -AssemblyName System.IO.Compression
    Add-Type -AssemblyName System.IO.Compression.FileSystem

    $zipArchive = $null
    $entryCount = 0
    try {
        $zipArchive = [System.IO.Compression.ZipFile]::Open($zipPath, [System.IO.Compression.ZipArchiveMode]::Create)
        $compLevel  = [System.IO.Compression.CompressionLevel]::Optimal

        foreach ($f in $runtimeFiles) {
            [void][System.IO.Compression.ZipFileExtensions]::CreateEntryFromFile($zipArchive, $f.FullName, $f.Name, $compLevel)
            $entryCount++
        }
        foreach ($d in $docFiles) {
            [void][System.IO.Compression.ZipFileExtensions]::CreateEntryFromFile($zipArchive, $d.FullName, $d.Name, $compLevel)
            $entryCount++
        }
        # Explicit empty models/ directory entry
        [void]$zipArchive.CreateEntry("models/")
        $entryCount++
    } finally {
        if ($zipArchive) {
            $zipArchive.Dispose()
        }
    }

    $zipSizeMb = [Math]::Round((Get-Item -LiteralPath $zipPath).Length / 1MB, 2)
    Write-Ok "Package created: $zipPath ($zipSizeMb MB, $entryCount entries)" -Highlight
}
