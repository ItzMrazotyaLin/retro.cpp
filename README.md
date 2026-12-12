![retro.cpp](assets/retrocpp.png)

<div align="center">

[![License: MIT](https://img.shields.io/badge/License-MIT-blue?labelColor=%232e34b0&color=%23565cd1)](LICENSE)
![Static Badge](https://img.shields.io/badge/version-v0.1_build_16-blue?logo=github&labelColor=%232e34b0&color=%23565cd1)
![GitHub last commit](https://img.shields.io/github/last-commit/ItzMrazotyaLin/retro.cpp?display_timestamp=committer&label=Last%20commit&labelColor=2e34b0&color=565cd1)

</div>

**Native local LLM inference (GGUF) for clean Windows 7 SP1 x64** — zero UCRT, no KB2999226 update required, and no external compiler runtime DLLs.

`retro.cpp` is a Windows 7-focused fork of [ggml-org/llama.cpp](https://github.com/ggml-org/llama.cpp), built on top of [ggml](https://github.com/ggml-org/ggml) and distributed under the original [MIT License](LICENSE).

---

## Key Features

- **Clean Windows 7 SP1 x64 Compatibility (`0x0601`)**: Built with MinGW-w64 (`MSVCRT`) and statically linked compiler runtimes; imports only stock Windows 7 system DLLs and replaces Windows 8+ WinAPI calls in vendored `cpp-httplib`.
- **Dynamic CPU & Vulkan GPU Dispatch**:
  - Selects the fastest safe `ggml-cpu-*.dll` tier (`x64` through AVX2/AVX-512) using CPUID + OS `XSAVE`/`XCR0` detection.
  - Dynamically loads `vulkan-1.dll` via `ggml-vulkan.dll` (zero hard import dependency), offloading all layers by default when a Vulkan GPU is present and automatically falling back to CPU (`-ngl 0`) if Vulkan is unavailable or VRAM runs out.
- **Native Win32 Console TUI (`conhost.exe`)**: Full UTF-8 / Cyrillic I/O via `GetCommandLineW`, `ReadConsoleW`, and `WriteConsoleW` with Win32 console colors and live hardware telemetry.
- **Multi-Model REST API (`retro-server.exe`)**: OpenAI-compatible HTTP server (`http://127.0.0.1:9931`) with lazy model discovery (`0 MB` preloaded RAM by default) and dynamic load/unload endpoints for GUI clients such as **retroLM**.

---

## Quick Start

### CLI (`retro.exe`)

```bat
:: Run a specific model, or force CPU-only inference
retro.exe -m models\model.gguf
retro.exe -m models\model.gguf --cpu -c 4096 -t 4
```

### API Server (`retro-server.exe`)

```bat
:: Start managed multi-model server on http://127.0.0.1:9931 (0 MB weights preloaded)
retro-server.exe -md models

:: Or preload a single model with 1 slot to save RAM
retro-server.exe -m models\model.gguf -np 1 -c 4096 -t 4
```

---

## Documentation

- [CLI Guide (`docs/cli.md`)](docs/cli.md) — `retro.exe` TUI features, complete `[CORE]` / `[EXTRA]` flags table, interactive chat commands, and examples.
- [Server & API Guide (`docs/server.md`)](docs/server.md) — `retro-server.exe` operating modes, server flags, and full REST API reference (`GET /`, `/health`, `/v1/models`, `POST /api/models/load`, `POST /api/models/unload`, `POST /v1/chat/completions`).
- [Build Dependencies (`docs/deps.md`)](docs/deps.md) — WinLibs MinGW-w64 MSVCRT toolchain requirements, CMake/Ninja, and optional Vulkan dependencies.
- [Windows 7 Build Guide (`docs/build.md`)](docs/build.md) — `.\build-win7.ps1` script options (`--vulkan`, `--cpu-only`, `--package`), auto-cached `.vulkan-deps`, and PE import verification.

---

## Roadmap

- [x] Native `retro.exe` build for Windows 7 SP1 x64 (MSVCRT, target `0x0601`).
- [x] Dynamic CPU backend loading and native Win32 TUI with hardware diagnostics.
- [x] Testing and stabilization of `retro-server.exe` (OpenAI-compatible local REST API on Windows 7).
- [x] GPU acceleration support on Windows 7 (Vulkan dynamic backend with automatic CPU fallback).
- [x] Restoration of the functionality of most primary and additional llama.cpp flags.
- [x] Single portable release packaging with all dynamic CPU/Vulkan backends included.
- [ ] **retroLM** — lightweight native GUI client for Windows 7 built on top of `retro-server.exe` with a built-in Hugging Face model downloader (TLS 1.2).

---

## License & Acknowledgements

- Licensed under the [MIT License](LICENSE).
- Forked from [ggml-org/llama.cpp](https://github.com/ggml-org/llama.cpp) and powered by [ggml](https://github.com/ggml-org/ggml).
- Third-party single-header libraries: [yhirose/cpp-httplib](https://github.com/yhirose/cpp-httplib) (MIT), [nlohmann/json](https://github.com/nlohmann/json) (MIT), [nothings/stb](https://github.com/nothings/stb) (Public Domain), [mackron/miniaudio](https://github.com/mackron/miniaudio) (Public Domain), [sheredom/subprocess.h](https://github.com/sheredom/subprocess.h) (Public Domain).
