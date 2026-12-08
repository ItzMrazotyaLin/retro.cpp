![retro.cpp](assets/retrocpp.png)

<div align="center">

[![License: MIT](https://img.shields.io/badge/License-MIT-blue?labelColor=%232e34b0&color=%23565cd1)](LICENSE)
![Static Badge](https://img.shields.io/badge/version-v0.1_build_11-blue?logo=github&labelColor=%232e34b0&color=%23565cd1)
![GitHub last commit](https://img.shields.io/github/last-commit/ItzMrazotyaLin/retro.cpp?display_timestamp=committer&label=Last%20commit&labelColor=2e34b0&color=565cd1)

<!-- #### LLM inference for Windows 7, based on llama.cpp -->
</div>

**Native local LLM inference (GGUF) for clean Windows 7 SP1 x64** - zero UCRT, no KB2999226 update required, and no external compiler runtime DLLs.

`retro.cpp` is a Windows 7-focused fork of [ggml-org/llama.cpp](https://github.com/ggml-org/llama.cpp), built on top of [ggml](https://github.com/ggml-org/ggml) and distributed under the original [MIT License](LICENSE).

---

## Features

- **Clean Windows 7 SP1 x64 compatibility (`0x0601`)**:
  - Compiled with MinGW-w64 (MSVCRT runtime) targeting `-D_WIN32_WINNT=0x0601 -DWINVER=0x0601 -DNTDDI_VERSION=0x06010000`.
  - Statically links `libgcc`, `libstdc++`, `libwinpthread`, and `libgomp` (`-static -static-libgcc -static-libstdc++`), importing only standard Windows 7 system DLLs (`KERNEL32.dll`, `msvcrt.dll`, `ADVAPI32.dll`, `WS2_32.dll`).
  - Replaces Windows 8+ WinAPI calls in vendored `cpp-httplib` (`CreateFile2`, `CreateFileMappingFromApp`, `MapViewOfFileFromApp`) with Windows 7-compatible equivalents (`CreateFileW`, `CreateFileMappingW`, `MapViewOfFile`).
  - Embeds a single clean Windows resource & application manifest declaring Windows 7 compatibility (`{35138b9a-5d96-4fbd-8e2d-a2440225f93a}`).
- **Dynamic CPU backend dispatch (`GGML_CPU_ALL_VARIANTS=ON`)**:
  - Automatically detects hardware CPUID capabilities **and** OS `XSAVE`/`XCR0` support at runtime, loading the fastest safe backend DLL (`x64`, `SSE4.2`, `AVX`, `AVX2`, etc.) while preventing `0xC000001D` illegal-instruction crashes on Windows 7 SP1.
- **Automatic Vulkan GPU acceleration (`GGML_VULKAN=ON`) with CPU fallback**:
  - Builds `ggml-vulkan.dll` with runtime dynamic loading of `vulkan-1.dll` (no hard PE import dependency).
  - Automatically detects Vulkan GPUs at startup and offloads all model layers by default, or silently falls back to CPU mode (`-ngl 0`) when Vulkan is absent or VRAM is insufficient (OOM).
  - Use `--cpu` (alias for `-ngl 0`) to force CPU-only inference, `-ngl <n>` to cap GPU layers, and `--list-devices` to inspect detected CPU / Vulkan devices.
- **Native Win32 Console TUI (`conhost.exe`)**:
  - Forces `CP_UTF8` console input/output (`SetConsoleOutputCP(CP_UTF8)`, `SetConsoleCP(CP_UTF8)`) and renders UTF-8 text via `WriteConsoleW` so Cyrillic and Unicode output work cleanly in classic `cmd.exe`.
  - Uses native Win32 Console APIs (`SetConsoleTextAttribute`, `FillConsoleOutputCharacterW`, `GetConsoleScreenBufferInfo`) instead of Windows 10 ANSI VT escape sequences.
- **Hardware telemetry TUI**:
  - Displays version, OS version (`RtlGetVersion`), free/total physical RAM, CPU brand, active SIMD tier and loaded `ggml-cpu-*.dll`, thread count, model parameters/size, and context/batch settings.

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
cmake --build build-win7 --target retro retro-server ggml-vulkan -j
```

Build outputs are placed in `build-win7\bin\`:
- `retro.exe` (CLI / TUI client)
- `retro-server.exe` (local HTTP server)
- Shared libraries, `ggml-cpu-*.dll`, and `ggml-vulkan.dll` backend modules required for dynamic CPU/GPU dispatch

When deploying to a target Windows 7 SP1 x64 machine, copy the entire `build-win7\bin\` directory together.

---

## Usage

`retro.exe` is a command-line utility and requires specifying a local GGUF model path via `-m <path>` or `--model <path>`.

```bat
:: Basic interactive chat (auto-offloads all layers on Vulkan GPU if available, otherwise CPU)
retro.exe -m models\model.gguf

:: Force CPU-only inference, cap reply length (-n), enable Flash Attention (-fa), or disable mmap (--no-mmap)
retro.exe --model models\model.gguf -c 4096 -t 4 -n 512 -fa on --cpu
retro.exe --model models\model.gguf -sys "Отвечай кратко на русском" --no-mmap

:: Save RAM/VRAM on long contexts with KV cache quantization (q8_0 / q4_0) and tuned batching
:: Note: quantized V cache (-ctv) automatically enables Flash Attention (-fa on)
retro.exe --model models\model.gguf -c 8192 -ctk q8_0 -ctv q8_0 -fa on -b 1024 -ub 256

:: Tune sampling, disable thinking block (--reasoning-budget 0), or lock weights in RAM (--mlock)
retro.exe --model models\model.gguf --top-p 0.9 --min-p 0.05 --repeat-penalty 1.1 --reasoning-budget 0 --mlock

:: Check version, available compute devices, and CLI options
retro.exe --list-devices
retro.exe --version
retro.exe --help
```

Inside the chat session, use `/exit` (or `Ctrl+C`), `/regen`, `/clear`, `/read <file>`, and `/glob <pattern>`.

### HTTP API Server (`retro-server.exe`)

`retro-server.exe` exposes an OpenAI-compatible local REST API on default port **`9931`** (`http://127.0.0.1:9931`, no API key required):

- **Managed multi-model mode (default when launched without `-m`):** recursively scans `-md, --models-dir` (or `models\` next to `retro-server.exe` by default) to build the model catalog **without** preloading weights into RAM (`0 MB` weight memory at startup). Models are loaded/unloaded dynamically via the management API and never autoloaded on inference requests.
- **Single-model mode (when `-m / --model-file` is passed):** immediately loads the specified `.gguf` file into memory at startup.

```bat
:: Start managed API server on 127.0.0.1:9931 (0 models preloaded in RAM)
retro-server.exe
retro-server.exe -md "D:\My Models"

:: Preload a single GGUF model immediately at startup (-np 1 saves RAM on low-memory Win7 PCs vs auto/4 slots)
retro-server.exe -m "models\gemma-4-e4b-it-Q4_K_M.gguf" -c 8192 -t 4 -np 1 -n 1024 -fa on -ctk q8_0 -ctv q8_0
retro-server.exe -m "models\gemma-4-e4b-it-Q4_K_M.gguf" --cpu --reasoning-budget 0 --mlock --no-mmap

:: Check version, available devices, and server CLI options
retro-server.exe --list-devices
retro-server.exe --version
retro-server.exe --help
```

Available endpoints:
- `GET /` - HTML/JSON status page listing discovered models (`loaded` / `unloaded`) and endpoints
- `GET /health` - health check
- `GET /v1/models` - lists discovered `.gguf` models with `loaded` (`true`/`false`) and current `ctx_size`
- `POST /api/models/load` - loads a model into VRAM/RAM (`{"model": "...", "ctx_size": 4096, "threads": 4}`, optional `"parallel": 1`, `"gpu_layers": 0` or `"cpu": true`, `"flash_attn": "on"`, `"cache_type_k": "q8_0"`, `"cache_type_v": "q8_0"`, `"batch_size": 2048`, `"ubatch_size": 512`, `"no_mmap": true`)
- `POST /api/models/unload` - unloads a model from RAM (`{"model": "..."}`)
- `POST /v1/chat/completions` - OpenAI-compatible inference (returns HTTP `400` `model_not_loaded` if the requested model is not loaded)

---

## Roadmap

- [x] Native `retro.exe` build for Windows 7 SP1 x64 (MSVCRT, target `0x0601`).
- [x] Dynamic CPU backend loading and native Win32 TUI with hardware diagnostics.
- [x] Testing and stabilization of `retro-server.exe` (OpenAI-compatible local REST API on Windows 7).
- [x] GPU acceleration support on Windows 7 (Vulkan dynamic backend with automatic CPU fallback).
- [x] Restoration of the functionality of most primary llama.cpp flags
- [ ] Single portable release packaging without unused DLLs or with automated cleanup.
- [ ] **retroLM** - lightweight native GUI client for Windows 7 built on top of `retro-server.exe` with a built-in Hugging Face model downloader (TLS 1.2).

---

## License & Acknowledgements

- Licensed under the [MIT License](LICENSE).
- Forked from [ggml-org/llama.cpp](https://github.com/ggml-org/llama.cpp) and powered by [ggml](https://github.com/ggml-org/ggml).
- Third-party single-header libraries: [yhirose/cpp-httplib](https://github.com/yhirose/cpp-httplib) (MIT), [nlohmann/json](https://github.com/nlohmann/json) (MIT), [nothings/stb](https://github.com/nothings/stb) (Public Domain), [mackron/miniaudio](https://github.com/mackron/miniaudio) (Public Domain), [sheredom/subprocess.h](https://github.com/sheredom/subprocess.h) (Public Domain).
