# Build Dependencies (`retro.cpp` for Windows 7 SP1 x64)

This guide lists everything required to compile `retro.cpp` for clean **Windows 7 SP1 x64 (`0x0601`)**.

---

## 1. Required Toolchain: MinGW-w64 (MSVCRT)

Download a prebuilt MinGW-w64 toolchain from the official **[WinLibs](https://winlibs.com/)** website.

### Exact Build Specification

Choose the archive matching all four parameters below:

| Parameter | Required Value |
| :--- | :--- |
| **Release** | **GCC 16.2.0 + MinGW-w64 14.0.0** (or latest release in the **MSVCRT** branch) |
| **C Runtime** | **MSVCRT runtime** |
| **Architecture** | **Win64 (`x86_64`)** |
| **Threads / Exceptions** | **POSIX threads**, **SEH** (`x86_64-msvcrt-posix-seh`) |

> [!CAUTION]
> Always download the **MSVCRT** archive — **never** the **UCRT** build.
> Clean Windows 7 SP1 installations do not include `ucrtbase.dll` (unless KB2999226 is installed manually). Binaries compiled against UCRT will fail to launch on clean Windows 7 machines. `build-win7.ps1` checks `<stdio.h>` for `_UCRT` during preflight validation and aborts immediately if a UCRT toolchain is detected.

### Installation Path & Bundled Tools

- Extract the WinLibs archive to **`C:\mingw64-win7`** (so `gcc.exe`, `g++.exe`, and `windres.exe` live under `C:\mingw64-win7\bin`).
- Alternatively, extract to any custom folder and pass it via `-ToolchainDir <path>` (or `--toolchain-dir <path>`) when running [`build-win7.ps1`](../build-win7.ps1).
- WinLibs archives already include **CMake** and **Ninja** inside `bin\`, so you do not need to install CMake or Ninja separately.

---

## 2. Optional Vulkan Dependencies (`ggml-vulkan.dll`)

No system Vulkan SDK installer is needed on either the build machine or target Windows 7 PCs:

- **With Vulkan GPU support (`--vulkan`, default interactive `[Y]`):** `build-win7.ps1` automatically downloads portable MSYS2 packages (`vulkan-headers`, `spirv-headers`, `shaderc` / `glslc.exe`, `glslang`, `spirv-tools`) and caches them in `<repo_root>\.vulkan-deps\`. Cached dependencies survive `--clean` rebuilds.
- **CPU-only mode (`--cpu-only`):** Vulkan headers and `glslc.exe` are completely unnecessary; `build-win7.ps1` skips Vulkan discovery/downloading and compiles CPU-only (`-DGGML_VULKAN=OFF`).
