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
static void reset_win32_console_color() {
    HANDLE h = GetStdHandle(STD_OUTPUT_HANDLE);
    if (h != INVALID_HANDLE_VALUE && h != nullptr) {
        CONSOLE_SCREEN_BUFFER_INFO csbi{};
        if (GetConsoleScreenBufferInfo(h, &csbi)) {
            SetConsoleTextAttribute(h, (csbi.wAttributes & 0xF0) | FOREGROUND_RED | FOREGROUND_GREEN | FOREGROUND_BLUE);
        }
    }
}
#endif

#if defined (__unix__) || (defined (__APPLE__) && defined (__MACH__)) || defined (_WIN32)
static void signal_handler(int) {
    if (cli_context::interrupted().load()) {
        // second Ctrl+C - exit immediately without running static destructors across active threads
#if defined(_WIN32)
        reset_win32_console_color();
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
    printf("  [CORE] -m, --model <path>     Path to GGUF model (interactive picker if omitted)\n");
    printf("  [CORE] -c, --ctx-size <n>     Context window size in tokens (0 = from model)\n");
    printf("  [CORE] -t, --threads <n>      CPU threads for generation\n");
    printf("  [CORE] -ngl, --gpu-layers <n> Layers to offload to GPU (default: all on Vulkan GPU)\n");
    printf("  [CORE] --cpu                  Force CPU-only inference (disable GPU offloading)\n");
    printf("  [CORE] --list-devices         List available compute devices (CPU / Vulkan GPU) and exit\n");
    printf("  [CORE] -p, --prompt <text>    Run single prompt and exit (non-interactive)\n");
    printf("  [CORE] --temp <val>           Sampling temperature\n");
    printf("  [CORE] --version              Show version information and exit\n");
    printf("  [CORE] -h, --help             Show this help message and exit\n\n");
    printf("Note: Other advanced ggml flags (e.g. -b, --top-p) are also supported,\n");
    printf("      but hidden here for brevity.\n");
}

// satisfies -Wmissing-declarations
int llama_cli(int argc, char ** argv);

int llama_cli(int argc, char ** argv) {
    retro_tui::init_console();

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
            reset_win32_console_color();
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
