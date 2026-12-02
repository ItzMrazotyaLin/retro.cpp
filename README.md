# retro.cpp

**Native local LLM inference (GGUF) for clean Windows 7 SP1 x64** - zero UCRT, no KB2999226 update required, and no external compiler runtime DLLs.

`retro.cpp` is a Windows 7-focused fork of [ggml-org/llama.cpp](https://github.com/ggml-org/llama.cpp), built on top of [ggml](https://github.com/ggml-org/ggml) and distributed under the original [MIT License](LICENSE).

---

## Features

- **Clean Windows 7 SP1 x64 compatibility (`0x0601`)**:
  - Compiled with MinGW-w64 (MSVCRT runtime) targeting `-D_WIN32_WINNT=0x0601 -DWINVER=0x0601 -DNTDDI_VERSION=0x06010000`.
  - Statically links `libgcc`, `libstdc++`, `libwinpthread`, and `libgomp` (`-static -static-libgcc -static-libstdc++`), importing only standard Windows 7 system DLLs (`KERNEL32.dll`, `msvcrt.dll`, `ADVAPI32.dll`, `WS2_32.dll`).
  - Replaces Windows 8+ WinAPI calls in vendored `cpp-httplib` (`CreateFile2`, `CreateFileMappingFromApp`, `MapViewOfFileFromApp`) with Windows 7-compatible equivalents (`CreateFileW`, `CreateFileMappingW`, `MapViewOfFile`).
  - Embeds a single clean application manifest declaring Windows 7 compatibility (`{35138b9a-5d96-4fbd-8e2d-a2440225f93a}`).
- **Dynamic CPU backend dispatch (`GGML_CPU_ALL_VARIANTS=ON`)**:
  - Automatically detects hardware CPUID capabilities **and** OS `XSAVE`/`XCR0` support at runtime, loading the fastest safe backend DLL (`x64`, `SSE4.2`, `AVX`, `AVX2`, etc.) while preventing `0xC000001D` illegal-instruction crashes on Windows 7 SP1.
- **Native Win32 Console TUI (`conhost.exe`)**:
  - Forces `CP_UTF8` console input/output (`SetConsoleOutputCP(CP_UTF8)`, `SetConsoleCP(CP_UTF8)`) and renders UTF-8 text via `WriteConsoleW` so Cyrillic and Unicode output work cleanly in classic `cmd.exe`.
  - Uses native Win32 Console APIs (`SetConsoleTextAttribute`, `FillConsoleOutputCharacterW`, `GetConsoleScreenBufferInfo`) instead of Windows 10 ANSI VT escape sequences.
- **Hardware telemetry & interactive GGUF launcher**:
  - Displays OS version (`RtlGetVersion`), free/total physical RAM, CPU brand, active SIMD tier and loaded `ggml-cpu-*.dll`, thread count, model parameters/size, and context/batch settings.
  - Launching `retro.exe` without `-m` (e.g. by double-clicking) opens an interactive `.gguf` model selector scanning `.` and `models\`.

---

## Building for Windows 7

### Prerequisites

- **MinGW-w64 (MSVCRT, x86_64, POSIX threads, SEH)** installed at `C:/mingw64-win7/bin` (`gcc.exe`, `g++.exe`, `windres.exe`)
- **CMake** >= 3.21
- **Ninja**

### Build Steps

Using the provided helper script:

```bat
build-win7.bat
```

Or manually via `CMakePresets.json`:

```bat
cmake --preset win7-mingw64-release
cmake --build build-win7 --target retro retro-server -j
```

Build outputs are placed in `build-win7\bin\`:
- `retro.exe` (CLI / TUI client)
- `retro-server.exe` (local HTTP server)
- Shared library and `ggml-cpu-*.dll` backend modules required for dynamic CPU dispatch

When deploying to a target Windows 7 SP1 x64 machine, copy the entire `build-win7\bin\` directory together.

---

## Usage

### Interactive Mode (Double-Click)

Place one or more `.gguf` models in the same directory as `retro.exe` or inside a `models\` subfolder, then launch `retro.exe` without arguments:

```bat
retro.exe
```

Use `Up`/`Down` (or `1`-`9`), `Enter` to load the selected model, `R` to rescan directories, and `Esc`/`Q` to exit.

### Command Line

```bat
:: Basic interactive chat with a local GGUF model
retro.exe -m models\gemma-4-e4b-it-Q4_K_M.gguf

:: Custom context size and CPU thread count
retro.exe -m models\model.gguf -c 4096 -t 4

:: Check version and CLI options
retro.exe --version
retro.exe --help
```

Inside the chat session, use `/exit` (or `Ctrl+C`), `/regen`, `/clear`, `/read <file>`, and `/glob <pattern>`.

---

## Roadmap

- [x] Native `retro.exe` build for Windows 7 SP1 x64 (MSVCRT, target `0x0601`).
- [x] Dynamic CPU backend loading and native Win32 TUI with hardware diagnostics.
- [ ] Testing and stabilization of `retro-server.exe` (OpenAI-compatible local REST API on Windows 7).
- [ ] GPU acceleration support on Windows 7 (legacy Vulkan / CUDA 10.2 backend).
- [ ] Single portable release packaging without unused DLLs or with automated cleanup.
- [ ] **retroLM** - lightweight native GUI client for Windows 7 built on top of `retro-server.exe` with a built-in Hugging Face model downloader (TLS 1.2).

---

## License & Acknowledgements

- Licensed under the [MIT License](LICENSE).
- Forked from [ggml-org/llama.cpp](https://github.com/ggml-org/llama.cpp) and powered by [ggml](https://github.com/ggml-org/ggml).
- Third-party single-header libraries: [yhirose/cpp-httplib](https://github.com/yhirose/cpp-httplib) (MIT), [nlohmann/json](https://github.com/nlohmann/json) (MIT), [nothings/stb](https://github.com/nothings/stb) (Public Domain), [mackron/miniaudio](https://github.com/mackron/miniaudio) (Public Domain), [sheredom/subprocess.h](https://github.com/sheredom/subprocess.h) (Public Domain).
