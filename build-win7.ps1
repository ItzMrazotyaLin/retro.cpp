<#
.SYNOPSIS
    Builds (and optionally packages) retro.cpp for clean Windows 7 SP1 x64 (0x0601, MSVCRT runtime).

.DESCRIPTION
    Performs preflight checks on the MinGW-w64 MSVCRT toolchain, CMake, Ninja,
    and optional Vulkan build dependencies (with automatic portable download &
    caching into .vulkan-deps\), then configures and compiles retro.exe,
    retro-server.exe, and (when enabled) ggml-vulkan.dll.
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
    Write-Host "  -Clean, --clean                Wipe build directory before configuring" -ForegroundColor Gray
    Write-Host "  -Jobs, --jobs <n>              Parallel compile jobs (default: auto-detect CPU threads)" -ForegroundColor Gray
    Write-Host "  -CpuOnly, --cpu-only           Skip Vulkan checks/download and build CPU-only" -ForegroundColor Gray
    Write-Host "  -Vulkan, --vulkan              Enable Vulkan build non-interactively (auto-downloads .vulkan-deps if missing)" -ForegroundColor Gray
    Write-Host "  -Package, --package            Create portable ZIP archive in dist\ after build" -ForegroundColor Gray
    Write-Host ""
    Write-Host "Examples:" -ForegroundColor Gray
    Write-Host "  .\build-win7.ps1" -ForegroundColor DarkGray
    Write-Host "  .\build-win7.ps1 --vulkan --package" -ForegroundColor DarkGray
    Write-Host "  .\build-win7.ps1 --cpu-only --clean --package" -ForegroundColor DarkGray
    Write-Host "  .\build-win7.ps1 --toolchain-dir D:\Tools\mingw64-win7 -Jobs 8" -ForegroundColor DarkGray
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

function Read-YesNoDefaultYes([string]$PromptText) {
    Write-Host "$PromptText " -NoNewline -ForegroundColor Gray
    $ans = Read-Host
    if ([string]::IsNullOrWhiteSpace($ans)) {
        return $true
    }
    $trimmed = $ans.Trim().ToLowerInvariant()
    if ($trimmed -in @("y", "yes")) {
        return $true
    }
    if ($trimmed -in @("n", "no")) {
        return $false
    }
    return $false
}

function Test-VulkanPrefix([string]$PrefixDir, [switch]$SdkLayout) {
    if ([string]::IsNullOrWhiteSpace($PrefixDir) -or -not (Test-Path -LiteralPath $PrefixDir -PathType Container)) {
        return $null
    }
    if ($SdkLayout) {
        $vkHeader  = Join-Path $PrefixDir "Include\vulkan\vulkan_core.h"
        $glslcCand = Join-Path $PrefixDir "Bin\glslc.exe"
        if ((Test-Path -LiteralPath $vkHeader -PathType Leaf) -and
            (Test-Path -LiteralPath $glslcCand -PathType Leaf)) {
            return @{ Prefix = $PrefixDir; Glslc = $glslcCand }
        }
        return $null
    }
    $vkHeader  = Join-Path $PrefixDir "include\vulkan\vulkan_core.h"
    $spvHeader = Join-Path $PrefixDir "include\spirv\unified1\spirv.hpp"
    $glslcCand = Join-Path $PrefixDir "bin\glslc.exe"
    if ((Test-Path -LiteralPath $vkHeader -PathType Leaf) -and
        (Test-Path -LiteralPath $spvHeader -PathType Leaf) -and
        (Test-Path -LiteralPath $glslcCand -PathType Leaf)) {
        return @{ Prefix = $PrefixDir; Glslc = $glslcCand }
    }
    return $null
}

function Install-PortableVulkanDeps([string]$CacheRoot, [string]$CmakeExe) {
    $repoUrl = "https://repo.msys2.org/mingw/mingw64/"
    $packages = @(
        "mingw-w64-x86_64-vulkan-headers",
        "mingw-w64-x86_64-spirv-headers",
        "mingw-w64-x86_64-shaderc",
        "mingw-w64-x86_64-glslang",
        "mingw-w64-x86_64-spirv-tools"
    )

    if (Test-Path -LiteralPath $CacheRoot) {
        Remove-Item -LiteralPath $CacheRoot -Recurse -Force -ErrorAction SilentlyContinue
    }
    New-Item -ItemType Directory -Path $CacheRoot -Force | Out-Null

    try {
        [Net.ServicePointManager]::SecurityProtocol = [Net.ServicePointManager]::SecurityProtocol -bor [Net.SecurityProtocolType]::Tls12
        Write-Info "Fetching MSYS2 package index from $repoUrl..."
        $indexResp = Invoke-WebRequest -Uri $repoUrl -UseBasicParsing -TimeoutSec 30
        $html = $indexResp.Content

        $dlDir = Join-Path $CacheRoot "_downloads"
        New-Item -ItemType Directory -Path $dlDir -Force | Out-Null

        foreach ($pkg in $packages) {
            $pattern = 'href="(' + [regex]::Escape($pkg) + '-(?:\d+~)?\d[^"]*\.pkg\.tar\.zst)"'
            $matchesFound = [regex]::Matches($html, $pattern)
            if ($matchesFound.Count -eq 0) {
                throw "Package '$pkg' not found in MSYS2 repository listing."
            }
            $fileName = $matchesFound[$matchesFound.Count - 1].Groups[1].Value
            $pkgUrl   = "$repoUrl$fileName"
            $dstFile  = Join-Path $dlDir $fileName

            Write-Info "Downloading $fileName..."
            Invoke-WebRequest -Uri $pkgUrl -OutFile $dstFile -UseBasicParsing -TimeoutSec 120
            if (-not (Test-Path -LiteralPath $dstFile -PathType Leaf) -or (Get-Item -LiteralPath $dstFile).Length -le 0) {
                throw "Downloaded file '$fileName' is missing or empty."
            }

            Write-Info "Extracting $fileName..."
            Push-Location $CacheRoot
            try {
                Invoke-NativeAllowStderr { & $CmakeExe -E tar xf $dstFile } | Out-Null
                if ($LASTEXITCODE -ne 0) {
                    throw "Failed to extract '$fileName' (exit code $LASTEXITCODE)."
                }
            } finally {
                Pop-Location
            }
        }

        Remove-Item -LiteralPath $dlDir -Recurse -Force -ErrorAction SilentlyContinue

        $prefixDir = Join-Path $CacheRoot "mingw64"
        $verified = Test-VulkanPrefix $prefixDir
        if (-not $verified) {
            throw "Extracted Vulkan dependencies are incomplete (missing vulkan_core.h, spirv.hpp, or glslc.exe)."
        }
        return $verified
    } catch {
        Write-Warn "Vulkan dependency download/extraction error: $($_.Exception.Message)"
        if (Test-Path -LiteralPath $CacheRoot) {
            Remove-Item -LiteralPath $CacheRoot -Recurse -Force -ErrorAction SilentlyContinue
        }
        return $null
    }
}

# Defaults
$ToolchainDir = "C:\mingw64-win7"
$BuildDir     = "build-win7"
$Clean        = $false
$Jobs         = 0
$Package      = $false
$CpuOnly      = $false
$ForceVulkan  = $false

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
        "cpuonly" {
            $CpuOnly = $true
        }
        "vulkan" {
            $ForceVulkan = $true
        }
        "package" {
            $Package = $true
        }
        default {
            Fail-Build "Unknown option: '$tok'" "Run '.\build-win7.ps1 --help' to see supported options."
        }
    }
}

if ($CpuOnly -and $ForceVulkan) {
    Fail-Build "Cannot combine --cpu-only and --vulkan." "Specify only one backend mode, or omit both to choose interactively."
}

$RepoRoot       = $PSScriptRoot
$ToolchainPath  = $ToolchainDir.TrimEnd("\", "/")
$ToolchainBin   = Join-Path $ToolchainPath "bin"
$VulkanCacheDir = Join-Path $RepoRoot ".vulkan-deps"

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

# 4. Vulkan backend detection & optional portable download (.vulkan-deps)
$useVulkan    = $false
$vulkanPrefix = ""
$vulkanGlslc  = ""
$isInteractive = [Environment]::UserInteractive -and (-not [Console]::IsInputRedirected)

if ($CpuOnly) {
    Write-Info "Vulkan    : skipped (--cpu-only specified) -> building CPU-only (-DGGML_VULKAN=OFF)"
} else {
    $foundVk = Test-VulkanPrefix (Join-Path $VulkanCacheDir "mingw64")
    if (-not $foundVk -and $env:VULKAN_SDK) {
        $foundVk = Test-VulkanPrefix $env:VULKAN_SDK -SdkLayout
    }
    if (-not $foundVk) {
        $glslcCmd = Get-Command "glslc.exe" -ErrorAction SilentlyContinue
        if ($glslcCmd) {
            $glslcParent = Split-Path -Parent (Split-Path -Parent $glslcCmd.Source)
            $foundVk = Test-VulkanPrefix $glslcParent
            if (-not $foundVk) {
                $foundVk = Test-VulkanPrefix $ToolchainPath
                if ($foundVk) {
                    $foundVk.Glslc = $glslcCmd.Source
                }
            }
        }
    }

    if ($foundVk) {
        $wantVulkan = $true
        if (-not $ForceVulkan -and $isInteractive) {
            $wantVulkan = Read-YesNoDefaultYes "Build with Vulkan GPU support (ggml-vulkan.dll)? [Y/n]"
        }
        if ($wantVulkan) {
            $useVulkan    = $true
            $vulkanPrefix = $foundVk.Prefix
            $vulkanGlslc  = $foundVk.Glslc
        } else {
            Write-Info "Vulkan    : disabled by user -> building CPU-only (-DGGML_VULKAN=OFF)"
        }
    } else {
        $wantDownload = $false
        if ($ForceVulkan) {
            $wantDownload = $true
        } elseif ($isInteractive) {
            $wantDownload = Read-YesNoDefaultYes "Vulkan dependencies not found. Download portable Vulkan headers & glslc (~30 MB) to build ggml-vulkan.dll? [Y/n]"
        } else {
            Write-Warn "Vulkan dependencies not found (pass --vulkan to auto-download); building CPU-only (-DGGML_VULKAN=OFF)"
        }

        if ($wantDownload) {
            $dlVk = Install-PortableVulkanDeps -CacheRoot $VulkanCacheDir -CmakeExe $cmakeCmd.Source
            if ($dlVk) {
                $useVulkan    = $true
                $vulkanPrefix = $dlVk.Prefix
                $vulkanGlslc  = $dlVk.Glslc
            } else {
                Write-Warn "Failed to fetch Vulkan dependencies, falling back to CPU-only build"
            }
        } elseif ($isInteractive) {
            Write-Info "Vulkan    : skipped by user -> building CPU-only (-DGGML_VULKAN=OFF)"
        }
    }

    if ($useVulkan) {
        $glslcDir = Split-Path -Parent $vulkanGlslc
        $env:PATH = "$glslcDir;$env:PATH"
        Write-Ok "Vulkan    : glslc + headers found ($vulkanGlslc) -> building ggml-vulkan.dll"
    }
}

# 5. Optional -Clean before configuring (.vulkan-deps lives at repo root now, unaffected by -Clean)
if ($Clean -and (Test-Path -LiteralPath $BuildPath)) {
    Write-Info "Cleaning '$BuildPath'..."
    Remove-Item -LiteralPath $BuildPath -Recurse -Force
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
    $retroBuild = "15"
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

    Write-Info "Packaging portable release '$zipName' ($($runtimeFiles.Count) runtime binaries/DLLs + empty models/)..."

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
        # Explicit empty models/ directory entry (clean archive: binaries/DLLs + models/ only)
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
