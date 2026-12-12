# Building `retro.cpp` for Windows 7 SP1 x64

`retro.cpp` targets clean **Windows 7 SP1 x64 (`0x0601`)** systems out of the box — requiring no Universal C Runtime (UCRT / KB2999226), no external MinGW runtime DLLs, and no pre-installed Vulkan SDK on user machines.

## Prerequisites

See [Build Dependencies (`deps.md`)](deps.md) for download links and exact WinLibs toolchain details.

1. **MinGW-w64 (MSVCRT, x86_64, POSIX threads, SEH)** (WinLibs GCC 16.2.0 + MinGW-w64 14.0.0) installed at `C:\mingw64-win7\bin`:
   - `gcc.exe`, `g++.exe`, `windres.exe`
   - Must link against `msvcrt.dll` (not `ucrtbase.dll` / `api-ms-win-crt-*`).
2. **CMake** `>= 3.21` and **Ninja** (bundled inside the WinLibs archive or available in `PATH`).
3. **Portable Vulkan Build Dependencies** (optional, for `ggml-vulkan.dll` — no system Vulkan SDK installer required):
   - Cached automatically into `<repo_root>\.vulkan-deps\mingw64\` by `build-win7.ps1` (if not already found via `VULKAN_SDK` or `PATH`), surviving `-Clean` builds:
     - `include\vulkan\` (`Vulkan-Headers`)
     - `include\spirv\` (`SPIRV-Headers`)
     - `share\cmake\VulkanHeaders\` and `share\cmake\SPIRV-Headers\`
     - `bin\glslc.exe` (and supporting `shaderc` / `glslang` / `spirv-tools` DLLs)

---

## Key Windows 7 Compatibility Flags & Architecture

The preset [`win7-mingw64-release`](../CMakePresets.json) configures the entire toolchain with the following flags:

| Setting | Purpose |
| :--- | :--- |
| `-D_WIN32_WINNT=0x0601 -DWINVER=0x0601 -DNTDDI_VERSION=0x06010000` | Restricts Windows headers and Win32 API usage to Windows 7 SP1 (`0x0601`), disabling Windows 8+ APIs such as `PrefetchVirtualMemory` or `FileStorageInfo`. |
| `-static -static-libgcc -static-libstdc++` (plus `-Wl,--exclude-libs,...`) | Statically links `libgcc`, `libstdc++`, `libwinpthread`, and `libgomp` into each binary and DLL so PE imports only reference stock Windows 7 system DLLs (`KERNEL32.dll`, `msvcrt.dll`, `ADVAPI32.dll`, `WS2_32.dll`). |
| `GGML_CPU_ALL_VARIANTS=ON`, `GGML_NATIVE=OFF`, `GGML_BACKEND_DL=ON` | Builds all x86 CPU ISA backends (`ggml-cpu-x64.dll` through AVX2/AVX-512) and loads only the highest tier supported by both CPUID and OS `XSAVE`/`XCR0`. |
| `GGML_VULKAN=ON`, `GGML_VULKAN_DYNAMIC_LOAD=ON` | Compiles `ggml-vulkan.dll` with `VK_NO_PROTOTYPES` using header-only `Vulkan::Headers` + `SPIRV-Headers::SPIRV-Headers` and loads `vulkan-1.dll` dynamically at runtime via `SetErrorMode` + `LoadLibraryW`, ensuring zero hard PE import on `vulkan-1.dll`. |
| Vendored `cpp-httplib` & Win32 Manifest | Replaces `CreateFile2`, `CreateFileMappingFromApp`, and `MapViewOfFileFromApp` with Win7-safe `CreateFileW`, `CreateFileMappingW`, and `MapViewOfFile`, and embeds a Windows 7 compatibility manifest (`{35138b9a-5d96-4fbd-8e2d-a2440225f93a}`). |

---

## Build Steps

### Option 1: PowerShell Build Script (Recommended)

Run [`build-win7.ps1`](../build-win7.ps1) from the repository root. Both PowerShell single-dash (`-Flag`) and GNU/POSIX double-dash (`--flag`) parameter styles are supported case-insensitively:

```powershell
# Show script help and all supported flags
.\build-win7.ps1 --help

# Default build (C:\mingw64-win7 -> build-win7\)
.\build-win7.ps1

# Custom MinGW-w64 MSVCRT toolchain path and clean rebuild
.\build-win7.ps1 -ToolchainDir "D:\Tools\mingw64-win7" -Clean
.\build-win7.ps1 --toolchain-dir "D:\Tools\mingw64-win7" --clean

# Build non-interactively with Vulkan (auto-downloads .vulkan-deps if missing) and package ZIP
.\build-win7.ps1 --vulkan --package

# Force CPU-only build (skip Vulkan checks and downloads)
.\build-win7.ps1 --cpu-only --clean
```

Supported flags:
- `-h`, `-help`, `--help` — Print build script usage and exit.
- `-ToolchainDir`, `--toolchain-dir <path>` (alias `-MinGWDir`, `--mingw-dir`) — Path to MinGW-w64 MSVCRT root (default: `C:\mingw64-win7`).
- `-BuildDir`, `--build-dir <path>` — Output CMake build directory (default: `build-win7`).
- `-Clean`, `--clean` — Clean `BuildDir` before configuring (`.vulkan-deps\` at repository root is preserved).
- `-Jobs`, `--jobs <n>` — Parallel compile jobs (default: logical CPU core count).
- `-CpuOnly`, `--cpu-only` — Skip Vulkan discovery/downloading and build CPU-only (`-DGGML_VULKAN=OFF`).
- `-Vulkan`, `--vulkan` — Enable Vulkan non-interactively, automatically downloading portable `vulkan-headers`, `spirv-headers`, `shaderc` (`glslc.exe`), `glslang`, and `spirv-tools` into `.vulkan-deps\` if absent.
- `-Package`, `--package` — Package `dist\retro.cpp-v<ver>-build<build>-win7-x64.zip` containing strictly `retro.exe`, `retro-server.exe`, all compiled runtime `.dll` modules (`ggml-*.dll`, `libllama*.dll`, `libmtmd.dll`), and an empty `models\` folder.

`build-win7.ps1` performs preflight checks before compiling:
- Verifies that `gcc.exe`, `g++.exe`, and `windres.exe` exist inside `<ToolchainDir>\bin`, target `x86_64-w64-mingw32`, and use the **MSVCRT** runtime (fails immediately with a clear error if a UCRT toolchain is detected).
- Verifies **CMake** (`>= 3.21`) and **Ninja** availability.
- Checks for Vulkan headers / `glslc.exe` in `.vulkan-deps\`, `VULKAN_SDK`, or `PATH` (unless `--cpu-only` is set). If missing, prompts `[Y/n]` to download them into `.vulkan-deps\` (or auto-downloads when `--vulkan` is passed); if download/extraction fails, `.vulkan-deps\` is deleted cleanly and the build falls back to CPU-only (`-DGGML_VULKAN=OFF`).

### Option 2: Manual CMake Commands

```bat
set PATH=C:\mingw64-win7\bin;%CD%\.vulkan-deps\mingw64\bin;%PATH%
cmake --preset win7-mingw64-release -DGGML_VULKAN=ON -DGGML_VULKAN_DYNAMIC_LOAD=ON -DCMAKE_PREFIX_PATH=%CD%\.vulkan-deps\mingw64
cmake --build build-win7 --target retro retro-server ggml-vulkan -j
```

---

## Build Outputs

All runtime artifacts are placed in `build-win7\bin\`:

- `retro.exe` — CLI / TUI client
- `retro-server.exe` — Local OpenAI-compatible HTTP API server
- Core shared libraries (`ggml.dll`, `ggml-base.dll`, `libllama.dll`, `libmtmd.dll`, `libllama-common.dll`, `libllama-cli-impl.dll`, `libllama-server-impl.dll`)
- Dynamic CPU backend modules (`ggml-cpu-*.dll`)
- Dynamic Vulkan GPU backend module (`ggml-vulkan.dll`)

When deploying to a target Windows 7 SP1 x64 PC, copy the entire `build-win7\bin\` directory together.

---

## Verifying Clean Windows 7 PE Imports

You can confirm with `objdump` that none of the binaries depend on UCRT, compiler runtime DLLs, or `vulkan-1.dll`:

```bat
C:\mingw64-win7\bin\objdump.exe -p build-win7\bin\retro.exe | findstr "DLL Name:"
C:\mingw64-win7\bin\objdump.exe -p build-win7\bin\retro-server.exe | findstr "DLL Name:"
C:\mingw64-win7\bin\objdump.exe -p build-win7\bin\ggml-vulkan.dll | findstr "DLL Name:"
```

Expected imports for `ggml-vulkan.dll` are strictly `KERNEL32.dll`, `msvcrt.dll`, and `ggml-base.dll`.
