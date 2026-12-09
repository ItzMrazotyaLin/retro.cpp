# HTTP API Server Guide (`retro-server.exe`)

`retro-server.exe` is an OpenAI-compatible local REST API server designed for Windows 7 SP1 x64 and GUI clients such as **retroLM**. By default it binds to `http://127.0.0.1:9931` without requiring an API key.

## Operating Modes

1. **Managed Multi-Model Catalog Mode (default when `-m` is omitted)**:
   - Recursively scans `-md, --models-dir` (defaults to `models\` next to `retro-server.exe`) to index `.gguf` files **without** preloading weights into RAM or VRAM (`0 MB` model memory at startup).
   - Models are loaded and unloaded dynamically on demand via `POST /api/models/load` and `POST /api/models/unload` while keeping a single stable HTTP endpoint on port `9931`.
   - **Strict No-Autoload Protection**: Inference requests (`POST /v1/chat/completions`) targeting an unloaded model never trigger automatic background loading; instead they return HTTP `400` (`model_not_loaded`).
2. **Single-Model Mode (when `-m, --model-file <path>` is passed)**:
   - Preloads the specified `.gguf` file immediately at startup and reports `status: ready` on `GET /`.

> [!NOTE]
> When neither `--cpu` nor `-ngl` is specified (and neither `"cpu": true` nor `"gpu_layers"` is sent in `/api/models/load`), `retro-server.exe` probes for a Vulkan 1.2 GPU and offloads all layers automatically, falling back to CPU (`-ngl 0`) if Vulkan is missing or VRAM allocation fails (OOM).

---

## Command-Line Flags

### `[CORE]` Flags

| Flag | Default | Description |
| :--- | :--- | :--- |
| `-m, --model-file <path>` | none (managed mode) | Preload a single `.gguf` model immediately at startup. |
| `-md, --models-dir <dir>` | `models/` | Root directory to recursively scan for `.gguf` models. |
| `--host <ip>` | `127.0.0.1` | Bind IP address. |
| `--port <num>` | `9931` | HTTP listen port. |
| `-c, --ctx-size <n>` | model / auto | Context window size in tokens (`0` = from model). |
| `-t, --threads <n>` | auto (physical cores) | CPU threads for generation. |
| `-n, --predict <n>` | `-1` | Default maximum tokens per reply (`-1` = unlimited). |
| `-ngl, --gpu-layers <n>` | `all` (if Vulkan available) | Layers to offload to GPU (`all`, `auto`, or integer). Falls back to `0` on CPU-only machines. |
| `--cpu` | off | Force CPU-only inference (disable GPU offloading). |
| `--list-devices` | - | List available compute devices (CPU / Vulkan GPU) and exit. |
| `--version` | - | Print version string and exit. |
| `-h, --help` | - | Print compact server help and exit. |

### `[EXTRA]` Flags

| Flag | Default | Description |
| :--- | :--- | :--- |
| `-fa, --flash-attention [mode]` | `auto` | Flash Attention (`on`, `off`, `auto`; alias: `--flash-attn`, bare `-fa` = `on`). |
| `-ctk, --cache-type-k <type>` | `f16` | K cache type (`f32`, `f16`, `bf16`, `f8_e4m3`, `q8_0`, `q4_0`, `q4_1`, `iq4_nl`, `q5_0`, `q5_1`). |
| `-ctv, --cache-type-v <type>` | `f16` | V cache type (same types; quantized V cache automatically enables `-fa on`). |
| `-b, --batch-size <n>` | `2048` | Logical maximum batch size. |
| `-ub, --ubatch-size <n>` | `512` | Physical maximum micro-batch size. |
| `-np, --parallel <n>` | `-1` (auto = `4`) | Concurrent request slots. Pass `-np 1` on low-RAM Win7 PCs to avoid 4x KV-cache reservation. |
| `--top-p <val>` | `0.95` | Default top-p sampling (`1.0` = disabled). |
| `--min-p <val>` | `0.05` | Default min-p sampling (`0.0` = disabled). |
| `--repeat-penalty <val>` | `1.00` | Default repetition penalty (`1.0` = disabled). |
| `--reasoning-budget <n>` | `-1` | Default thinking token budget (`0` = disable thinking, `-1` = unlimited). |
| `--mlock` | off | Lock model weights in RAM via Win32 `VirtualLock` (warns and continues if quota is exceeded). |
| `--no-mmap` | off | Disable `mmap` and read weights directly into RAM. |

> [!WARNING]
> Other upstream `llama.cpp` flags exist in the shared parser, but are hidden from `--help` and may cause errors as they have not been tested for Windows 7 SP1 compatibility.

---

## HTTP Endpoints

Base URL: `http://127.0.0.1:9931`

### 1. `GET /` — Status Page

Returns a lightweight HTML status page titled **`retro.cpp API`** showing the build version, server status (`ready` / `loading model...`), discovered models (`loaded` / `unloaded`), and links to the API endpoints.

### 2. `GET /health` — Health Check

```bash
curl http://127.0.0.1:9931/health
```

Response (`200 OK`):

```json
{
  "status": "ok"
}
```

### 3. `GET /v1/models` — Model Catalog & Status

Lists all discovered `.gguf` models (and triggers a fresh scan if `?reload=1` is passed), including each model's load state (`loaded: true | false`) and active `ctx_size`.

```bash
curl http://127.0.0.1:9931/v1/models
```

Response (`200 OK`):

```json
{
  "object": "list",
  "data": [
    {
      "id": "gemma-4-e4b-it-Q4_K_M.gguf",
      "path": "gemma-4-e4b-it-Q4_K_M.gguf",
      "size_bytes": 2841239552,
      "loaded": false,
      "ctx_size": 0,
      "object": "model",
      "owned_by": "retro.cpp",
      "status": {
        "value": "unloaded"
      }
    }
  ]
}
```

### 4. `POST /api/models/load` — Load a Model into RAM / VRAM

Loads a discovered model into memory and blocks until it is ready (or returns an error if loading fails). All tuning parameters except `model` are optional.

| Field | Type | Description |
| :--- | :--- | :--- |
| `model` | `string` (required) | Model ID / filename / relative path from `GET /v1/models`. |
| `ctx_size` | `integer` | Context window size in tokens (`> 0`). |
| `threads` | `integer` | CPU generation threads (`> 0`). |
| `gpu_layers` | `integer \| string` | Number of GPU layers (`>= 0`, `"auto"`, or `"all"`). |
| `cpu` | `boolean` | If `true`, forces CPU-only mode (`gpu_layers = 0`). |
| `parallel` | `integer` | Number of concurrent slots (`>= 1`, or `-1` for auto). Use `1` to minimize KV RAM. |
| `flash_attn` | `boolean \| string` | `true`/`false` or `"on"`/`"off"`/`"auto"`. |
| `no_mmap` | `boolean` | If `true`, disables memory-mapped loading (`--no-mmap`). |
| `cache_type_k` | `string` | K cache quantization type (`f32`, `f16`, `bf16`, `f8_e4m3`, `q8_0`, `q4_0`, `q4_1`, `iq4_nl`, `q5_0`, `q5_1`). |
| `cache_type_v` | `string` | V cache quantization type (same allowed types; quantized V requires `flash_attn` enabled). |
| `batch_size` | `integer` | Logical maximum batch size (`> 0`). |
| `ubatch_size` | `integer` | Physical maximum micro-batch size (`> 0`). |

#### Example (`curl`)

```bash
curl -X POST http://127.0.0.1:9931/api/models/load ^
  -H "Content-Type: application/json" ^
  -d "{\"model\":\"gemma-4-e4b-it-Q4_K_M.gguf\",\"ctx_size\":8192,\"threads\":4,\"parallel\":1,\"flash_attn\":\"on\",\"cache_type_k\":\"q8_0\",\"cache_type_v\":\"q8_0\",\"batch_size\":1024,\"ubatch_size\":256,\"no_mmap\":false}"
```

#### Example (`fetch`)

```js
const res = await fetch("http://127.0.0.1:9931/api/models/load", {
  method: "POST",
  headers: { "Content-Type": "application/json" },
  body: JSON.stringify({
    model: "gemma-4-e4b-it-Q4_K_M.gguf",
    ctx_size: 4096,
    threads: 4,
    parallel: 1,
    gpu_layers: 99,
    cpu: false,
    flash_attn: true,
    cache_type_k: "q8_0",
    cache_type_v: "q8_0",
    batch_size: 2048,
    ubatch_size: 512,
    no_mmap: true
  })
});
const data = await res.json();
```

Response (`200 OK`):

```json
{
  "success": true,
  "model": "gemma-4-e4b-it-Q4_K_M.gguf",
  "loaded": true,
  "ctx_size": 4096
}
```

### 5. `POST /api/models/unload` — Unload a Model

Stops the model worker instance and frees its RAM and VRAM immediately.

```bash
curl -X POST http://127.0.0.1:9931/api/models/unload ^
  -H "Content-Type: application/json" ^
  -d "{\"model\":\"gemma-4-e4b-it-Q4_K_M.gguf\"}"
```

Response (`200 OK`):

```json
{
  "success": true,
  "model": "gemma-4-e4b-it-Q4_K_M.gguf",
  "loaded": false
}
```

### 6. `POST /v1/chat/completions` — OpenAI-Compatible Inference

Runs chat completion (streaming via SSE when `"stream": true`, or single JSON response when `"stream": false`).

```bash
curl -X POST http://127.0.0.1:9931/v1/chat/completions ^
  -H "Content-Type: application/json" ^
  -d "{\"model\":\"gemma-4-e4b-it-Q4_K_M.gguf\",\"messages\":[{\"role\":\"user\",\"content\":\"Hello!\"}],\"max_tokens\":256,\"stream\":false}"
```

If the requested model is currently **unloaded**, the server refuses to autoload it and returns **HTTP `400 Bad Request`**:

```json
{
  "error": {
    "message": "Model is not loaded. Call POST /api/models/load first.",
    "type": "model_not_loaded"
  }
}
```
