# CLI Guide (`retro.exe`)

`retro.exe` is the native Windows 7 SP1 x64 command-line and Win32 Console TUI client for `retro.cpp`. It runs local `.gguf` models directly inside classic `cmd.exe` (`conhost.exe`) without requiring Windows 10+ ANSI VT sequences or the Universal C Runtime (UCRT).

## Key Capabilities

- **Native UTF-8 Console & Command Line**: Reads CLI arguments directly via UTF-16 `GetCommandLineW()` and uses Win32 `ReadConsoleW` / `WriteConsoleW` (`CP_UTF8`) so Cyrillic and Unicode prompts/outputs work reliably in Windows 7 `cmd.exe`. Unsupported non-BMP surrogate pairs (emoji) are filtered before rendering so classic Win7 fonts never show empty boxes.
- **Automatic GPU / CPU Dispatch**:
  - Loads `ggml-vulkan.dll` dynamically (`LoadLibraryW("vulkan-1.dll")`) and offloads all model layers to GPU by default when a Vulkan 1.2 device is available.
  - Falls back to CPU mode (`-ngl 0`) automatically when Vulkan drivers are absent or VRAM is insufficient (OOM).
  - Selects the fastest safe `ggml-cpu-*.dll` variant at runtime using both CPUID and OS `XSAVE`/`XCR0` checks to prevent `0xC000001D` illegal-instruction crashes on Windows 7.
- **Hardware Telemetry Card**: Displays OS version (`RtlGetVersion`), physical RAM, CPU model, active SIMD tier, loaded backend DLL, GPU status (`<Device> (<offloaded>/<total> layers)` or `None (CPU mode)`), threads, model metadata, and `CONTEXT : <n> tokens (batch: <b> / ubatch: <ub>)`.

---

## Command-Line Flags

### `[CORE]` Flags

| Flag | Default | Description |
| :--- | :--- | :--- |
| `-m, --model <path>` | interactive picker | Path to a local `.gguf` model file. Opens interactive picker if omitted in a console. |
| `-c, --ctx-size <n>` | model default | Context window size in tokens (`0` = use model's trained context length). |
| `-t, --threads <n>` | auto (physical cores) | Number of CPU threads to use during generation. |
| `-n, --predict <n>` | `-1` | Maximum tokens to generate per reply (`-1` = unlimited). |
| `-ngl, --gpu-layers <n>` | `all` (if Vulkan available) | Number of layers to offload to GPU (`all`, `auto`, or exact integer). Falls back to `0` if Vulkan is unavailable. |
| `--cpu` | off | Force CPU-only inference (alias for `-ngl 0`; disables GPU layer offloading). |
| `-sys, --system-prompt <text>` | none | Set system prompt for the conversation (full UTF-8 / Cyrillic support via `GetCommandLineW`). |
| `-p, --prompt <text>` | interactive | Run a single non-interactive prompt and exit. |
| `--temp <val>` | `0.80` | Sampling temperature (`<= 0.0` for greedy sampling). |
| `--list-devices` | - | List detected compute devices (Vulkan GPUs and CPU) and exit. |
| `--version` | - | Print version string (`retro.cpp v0.1 build ...`) and exit. |
| `-h, --help` | - | Print compact CLI help and exit. |

### `[EXTRA]` Flags

| Flag | Default | Description |
| :--- | :--- | :--- |
| `-fa, --flash-attention [mode]` | `auto` | Set Flash Attention (`on`, `off`, or `auto`; alias: `--flash-attn`). Passing bare `-fa` enables `on`. |
| `-ctk, --cache-type-k <type>` | `f16` | KV cache data type for Keys. |
| `-ctv, --cache-type-v <type>` | `f16` | KV cache data type for Values. Quantized V cache automatically enables Flash Attention (`-fa on`). |
| `-b, --batch-size <n>` | `2048` | Logical maximum prompt processing batch size. |
| `-ub, --ubatch-size <n>` | `512` | Physical maximum micro-batch size. |
| `--top-p <val>` | `0.95` | Nucleus (top-p) sampling threshold (`1.0` = disabled). |
| `--min-p <val>` | `0.05` | Min-p sampling threshold (`0.0` = disabled). |
| `--repeat-penalty <val>` | `1.00` | Repetition penalty for recent tokens (`1.0` = disabled). |
| `--reasoning-budget <n>` | `-1` | Thinking token budget (`0` = disable thinking / answer immediately, `-1` = unlimited, `N > 0` = max thinking tokens). |
| `--mlock` | off | Lock model weights in RAM via Win32 `VirtualLock` / `SetProcessWorkingSetSize`. Logs a warning and continues if OS working-set quota is insufficient. |
| `--no-mmap` | off | Disable memory-mapped (`CreateFileMapping`/`MapViewOfFile`) loading and read model weights directly into RAM. |

#### Supported KV Cache Types (`-ctk`, `-ctv`)

`f32`, `f16`, `bf16`, `f8_e4m3`, `q8_0`, `q4_0`, `q4_1`, `iq4_nl`, `q5_0`, `q5_1`

> [!NOTE]
> Quantizing the V cache (e.g. `-ctv q8_0` or `-ctv q4_0`) requires Flash Attention. If `-fa` is omitted (`auto`), `retro.cpp` automatically activates `-fa on`. Combining a quantized `-ctv` with `-fa off` exits cleanly with an error message.

> [!WARNING]
> Other upstream `llama.cpp` flags exist in the shared parser, but are hidden from `--help` and may cause errors as they have not been verified for Windows 7 SP1 compatibility.

---

## Examples

```bat
:: Launch interactive model picker (auto-detects Vulkan GPU or falls back to CPU)
retro.exe

:: Chat with a specific model using default Vulkan GPU offload
retro.exe -m models\model.gguf

:: Force CPU-only mode with custom threads, context size, and reply cap
retro.exe -m models\model.gguf --cpu -c 4096 -t 4 -n 512

:: Save RAM/VRAM on long contexts using quantized KV cache + tuned batching
retro.exe -m models\model.gguf -c 8192 -ctk q8_0 -ctv q8_0 -fa on -b 1024 -ub 256

:: Disable thinking block on reasoning models and set a Russian system prompt
retro.exe -m models\model.gguf --reasoning-budget 0 -sys "Answer briefly"

:: Tune sampling and lock weights in RAM without mmap
retro.exe -m models\model.gguf --temp 0.7 --top-p 0.9 --min-p 0.05 --repeat-penalty 1.1 --mlock --no-mmap

:: Non-interactive single prompt
retro.exe -m models\model.gguf -p "Summarize Windows 7 SP1 features in 3 bullet points."

:: Inspect available Vulkan/CPU devices
retro.exe --list-devices
```

---

## Interactive Chat Commands

Inside an interactive session, enter any of the following commands at the prompt:

| Command | Description |
| :--- | :--- |
| `/exit` | Exit the CLI session cleanly (`Ctrl+C` also interrupts or exits). |
| `/regen` | Regenerate the last assistant response. |
| `/clear` | Clear the conversation history. |
| `/read <file>` | Read a local text file and attach its contents to the next turn. |
| `/glob <pattern>` | List files matching a glob pattern (`*` / `**`). |

Closing the console window (`CTRL_CLOSE_EVENT`) or pressing `Ctrl+C` twice uses a native Win32 console control handler (`TerminateProcess`) to prevent Windows 7 thread-teardown `std::system_error` crashes.
