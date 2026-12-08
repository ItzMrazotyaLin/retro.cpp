#include "arg.h"
#include "common.h"
#include "log.h"

#include "cli-context.h"
#include "retro-tui.h"

#include <signal.h>
#include <stdlib.h>
#include <cstring>

#if defined(_WIN32)
#define WIN32_LEAN_AND_MEAN
#ifndef NOMINMAX
#   define NOMINMAX
#endif
#include <windows.h>
#else
#include <unistd.h>
#endif

#if defined(_WIN32)
static void retro_win32_reset_console_color() {
    HANDLE h = GetStdHandle(STD_OUTPUT_HANDLE);
    if (h != INVALID_HANDLE_VALUE && h != nullptr) {
        CONSOLE_SCREEN_BUFFER_INFO csbi{};
        if (GetConsoleScreenBufferInfo(h, &csbi)) {
            SetConsoleTextAttribute(h, (csbi.wAttributes & 0xF0) | FOREGROUND_RED | FOREGROUND_GREEN | FOREGROUND_BLUE);
        }
    }
}

static std::string retro_wstring_to_utf8(const std::wstring & ws) {
    if (ws.empty()) {
        return std::string();
    }
    const int len = WideCharToMultiByte(CP_UTF8, 0, ws.data(), static_cast<int>(ws.size()), nullptr, 0, nullptr, nullptr);
    if (len <= 0) {
        return std::string();
    }
    std::string s(static_cast<size_t>(len), '\0');
    WideCharToMultiByte(CP_UTF8, 0, ws.data(), static_cast<int>(ws.size()), &s[0], len, nullptr, nullptr);
    return s;
}

static std::vector<std::string> retro_parse_win32_cmdline_utf8() {
    const wchar_t * cmd = GetCommandLineW();
    std::vector<std::string> out;
    if (!cmd) {
        return out;
    }

    const wchar_t * p = cmd;
    while (*p != L'\0') {
        while (*p == L' ' || *p == L'\t') {
            ++p;
        }
        if (*p == L'\0') {
            break;
        }
        std::wstring arg;
        bool in_quotes = false;
        while (*p != L'\0') {
            if (!in_quotes && (*p == L' ' || *p == L'\t')) {
                break;
            }
            if (*p == L'\\') {
                size_t backslashes = 0;
                while (*p == L'\\') {
                    ++backslashes;
                    ++p;
                }
                if (*p == L'"') {
                    arg.append(backslashes / 2, L'\\');
                    if ((backslashes % 2) != 0) {
                        arg.push_back(L'"');
                        ++p;
                    } else {
                        in_quotes = !in_quotes;
                        ++p;
                    }
                } else {
                    arg.append(backslashes, L'\\');
                }
            } else if (*p == L'"') {
                if (in_quotes && *(p + 1) == L'"') {
                    arg.push_back(L'"');
                    p += 2;
                } else {
                    in_quotes = !in_quotes;
                    ++p;
                }
            } else {
                arg.push_back(*p);
                ++p;
            }
        }
        out.push_back(retro_wstring_to_utf8(arg));
    }
    return out;
}
#endif

#if defined (__unix__) || (defined (__APPLE__) && defined (__MACH__)) || defined (_WIN32)
static void signal_handler(int) {
    if (cli_context::interrupted().load()) {
        // second Ctrl+C - exit immediately without running static destructors across active threads
#if defined(_WIN32)
        retro_win32_reset_console_color();
        fprintf(stdout, "\n");
        fflush(stdout);
        fflush(stderr);
        TerminateProcess(GetCurrentProcess(), 130);
#else
        fprintf(stdout, "\033[0m\n");
        fflush(stdout);
        fflush(stderr);
        _exit(130);
#endif
    }
    cli_context::interrupted().store(true);
}
#endif

static void print_retro_cli_help() {
    printf("%s - Native Windows 7 CLI\n", RETRO_FULL_VERSION);
    printf("Usage: retro.exe [options]\n\n");
    printf("  [CORE]  -m, --model <path>         Path to GGUF model (picker if omitted)\n");
    printf("  [CORE]  -c, --ctx-size <n>         Context size in tokens (0 = from model)\n");
    printf("  [CORE]  -t, --threads <n>          CPU threads for generation\n");
    printf("  [CORE]  -n, --predict <n>          Max tokens per reply (-1 = unlimited)\n");
    printf("  [CORE]  -ngl, --gpu-layers <n>     GPU layers (default: all on Vulkan GPU)\n");
    printf("  [CORE]  --cpu                      Force CPU-only inference (no GPU)\n");
    printf("  [CORE]  -sys, --system-prompt <s>  Set system prompt for the dialog\n");
    printf("  [CORE]  -p, --prompt <text>        Run single prompt and exit\n");
    printf("  [CORE]  --temp <val>               Sampling temperature\n");
    printf("  [CORE]  --list-devices             List compute devices (CPU / Vulkan)\n");
    printf("  [CORE]  --version                  Show version information and exit\n");
    printf("  [CORE]  -h, --help                 Show this help message and exit\n\n");
    printf("  [EXTRA] -fa, --flash-attention [m] Flash Attention (on/off/auto, --flash-attn)\n");
    printf("  [EXTRA] -ctk, --cache-type-k <t>   K cache type (default: f16)\n");
    printf("  [EXTRA] -ctv, --cache-type-v <t>   V cache type (default: f16; uses -fa)\n");
    printf("  [EXTRA]                            types: f32, f16, bf16, f8_e4m3, q8_0,\n");
    printf("  [EXTRA]                                   q4_0, q4_1, iq4_nl, q5_0, q5_1\n");
    printf("  [EXTRA] -b, --batch-size <n>       Logical max batch size (default: 2048)\n");
    printf("  [EXTRA] -ub, --ubatch-size <n>     Physical max micro-batch (default: 512)\n");
    printf("  [EXTRA] --top-p <val>              Top-p sampling (default: 0.95)\n");
    printf("  [EXTRA] --min-p <val>              Min-p sampling (default: 0.05)\n");
    printf("  [EXTRA] --repeat-penalty <val>     Repeat penalty (default: 1.00)\n");
    printf("  [EXTRA] --reasoning-budget <n>     Thinking budget (0 = off, -1 = unlim)\n");
    printf("  [EXTRA] --mlock                    Lock model in RAM (prevent pagefile)\n");
    printf("  [EXTRA] --no-mmap                  Disable mmap (load weights directly)\n\n");
    printf("Note: Other upstream llama.cpp flags exist, but are hidden and may cause\n");
    printf("      errors as they have not been tested for Windows 7 compatibility.\n");
}

// satisfies -Wmissing-declarations
int llama_cli(int argc, char ** argv);

int llama_cli(int argc, char ** argv) {
    retro_tui::init_console();

#if defined(_WIN32)
    std::vector<std::string> raw_args = retro_parse_win32_cmdline_utf8();
    std::vector<char *> utf8_argv;
    if (!raw_args.empty()) {
        utf8_argv.reserve(raw_args.size());
        for (std::string & s : raw_args) {
            utf8_argv.push_back(s.data());
        }
        argc = static_cast<int>(utf8_argv.size());
        argv = utf8_argv.data();
    }
#endif

    for (int i = 1; i < argc; ++i) {
        if (std::strcmp(argv[i], "--") == 0) {
            break;
        }
        if (std::strcmp(argv[i], "-h") == 0 || std::strcmp(argv[i], "--help") == 0 || std::strcmp(argv[i], "--usage") == 0) {
            print_retro_cli_help();
            fflush(stdout);
            return 0;
        }
    }

#if defined(_WIN32)
    auto console_ctrl_handler = +[](DWORD ctrl_type) -> BOOL {
        if (ctrl_type == CTRL_C_EVENT) {
            signal_handler(SIGINT);
            return TRUE;
        }
        if (ctrl_type == CTRL_BREAK_EVENT ||
            ctrl_type == CTRL_CLOSE_EVENT ||
            ctrl_type == CTRL_LOGOFF_EVENT ||
            ctrl_type == CTRL_SHUTDOWN_EVENT) {
            cli_context::interrupted().store(true);
            retro_win32_reset_console_color();
            fflush(stdout);
            fflush(stderr);
            // Terminate immediately so Windows console teardown does not race with
            // static C++ / winpthread destructors (std::system_error on thread join).
            TerminateProcess(GetCurrentProcess(), 0);
            return TRUE;
        }
        return FALSE;
    };
    SetConsoleCtrlHandler(reinterpret_cast<PHANDLER_ROUTINE>(console_ctrl_handler), TRUE);
#endif

    common_params params;

    params.verbosity = LOG_LEVEL_ERROR; // by default, less verbose logs

    common_init();

    if (!common_params_parse(argc, argv, params, LLAMA_EXAMPLE_CLI)) {
        return 1;
    }

    llama_backend_init();
    llama_numa_init(params.numa);
    common_resolve_gpu_default(params);

    bool launched_interactively = false;
    if (params.model.path.empty() && params.model.url.empty() &&
            params.model.hf_repo.empty() && params.model.docker_repo.empty() &&
            params.server_base.empty() && common_is_tty(stdin)) {
        if (!retro_tui::select_model_interactive(params.model.path, params)) {
            return 0;
        }
        launched_interactively = true;
    }

#if defined (__unix__) || (defined (__APPLE__) && defined (__MACH__))
    struct sigaction sigint_action;
    sigint_action.sa_handler = signal_handler;
    sigemptyset (&sigint_action.sa_mask);
    sigint_action.sa_flags = 0;
    sigaction(SIGINT, &sigint_action, NULL);
    sigaction(SIGTERM, &sigint_action, NULL);
#endif

    cli_context ctx_cli(params);

    if (!ctx_cli.init()) {
        if (launched_interactively) {
            retro_tui::wait_any_key("Failed to initialize model. Press any key to exit...");
        }
        return 1;
    }

    return ctx_cli.run();
}
