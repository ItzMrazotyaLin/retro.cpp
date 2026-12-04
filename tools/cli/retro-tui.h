#pragma once

#include "common.h"
#include "console.h"
#include "llama.h"
#include "retro_version.h"

#include <algorithm>
#include <cctype>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <cwchar>
#include <filesystem>
#include <set>
#include <string>
#include <thread>
#include <vector>

#if defined(_WIN32)
#    ifndef WIN32_LEAN_AND_MEAN
#        define WIN32_LEAN_AND_MEAN
#    endif
#    ifndef NOMINMAX
#        define NOMINMAX
#    endif
#    include <windows.h>
#endif

namespace retro_tui {

struct system_info_data {
    std::string os_name;
    std::string ram_info;
    std::string cpu_brand;
    std::string simd_info;
    std::string backend_dll;
};

struct runtime_info_data {
    std::string model_name;
    std::string model_ftype;
    uint64_t    model_n_params  = 0;
    uint64_t    model_size      = 0;
    int32_t     n_ctx           = 0;
    int32_t     n_batch         = 0;
    int32_t     n_ubatch        = 0;
    int32_t     n_threads       = 0;
    int32_t     n_threads_batch = 0;
    int32_t     n_threads_total = 0;
    int32_t     n_gpu_layers    = 0;
    std::string gpu_device;
    int32_t     gpu_layers_offloaded = 0;
    int32_t     gpu_layers_total     = 0;
    std::string modalities;
    bool        has_custom_sys_prompt = false;
    bool        has_vision = false;
    bool        has_audio  = false;
    bool        has_video  = false;
};

struct model_entry {
    std::string full_path;
    std::string display_name;
    uint64_t    size_bytes = 0;
    bool        is_mmproj  = false;
};

inline std::string path_to_utf8(const std::filesystem::path & p) {
    try {
#if defined(__cpp_lib_char8_t)
        const std::u8string u8 = p.u8string();
        return std::string(reinterpret_cast<const char *>(u8.data()), u8.size());
#else
        return p.u8string();
#endif
    } catch (...) {
        return p.string();
    }
}

inline std::filesystem::path utf8_to_path(const std::string & s) {
#if defined(__cpp_lib_char8_t)
    return std::filesystem::path(std::u8string_view(reinterpret_cast<const char8_t *>(s.data()), s.size()));
#else
    return std::filesystem::u8path(s);
#endif
}

inline std::string format_bytes(uint64_t bytes) {
    char buf[64];
    const double gb = static_cast<double>(bytes) / (1024.0 * 1024.0 * 1024.0);
    if (gb >= 1.0) {
        std::snprintf(buf, sizeof(buf), "%.2f GB", gb);
    } else {
        const double mb = static_cast<double>(bytes) / (1024.0 * 1024.0);
        std::snprintf(buf, sizeof(buf), "%.1f MB", mb);
    }
    return buf;
}

inline std::string format_params_count(uint64_t n_params) {
    if (n_params == 0) {
        return "";
    }
    char buf[64];
    if (n_params >= 1000000000ULL) {
        std::snprintf(buf, sizeof(buf), "%.2fB", static_cast<double>(n_params) / 1.0e9);
    } else if (n_params >= 1000000ULL) {
        std::snprintf(buf, sizeof(buf), "%.1fM", static_cast<double>(n_params) / 1.0e6);
    } else {
        std::snprintf(buf, sizeof(buf), "%llu", static_cast<unsigned long long>(n_params));
    }
    return buf;
}

inline std::string trim_copy(const std::string & s) {
    size_t b = 0;
    while (b < s.size() && std::isspace(static_cast<unsigned char>(s[b]))) {
        ++b;
    }
    size_t e = s.size();
    while (e > b && std::isspace(static_cast<unsigned char>(s[e - 1]))) {
        --e;
    }
    return s.substr(b, e - b);
}

#if defined(__x86_64__) || defined(_M_AMD64)
inline void cpuid_query(uint32_t leaf, uint32_t subleaf, uint32_t regs[4]) {
#    if defined(_MSC_VER)
    int out[4] = {};
    __cpuidex(out, static_cast<int>(leaf), static_cast<int>(subleaf));
    for (int i = 0; i < 4; ++i) {
        regs[i] = static_cast<uint32_t>(out[i]);
    }
#    else
    __asm__ __volatile__(
        "cpuid"
        : "=a"(regs[0]), "=b"(regs[1]), "=c"(regs[2]), "=d"(regs[3])
        : "a"(leaf), "c"(subleaf));
#    endif
}

inline uint64_t read_xcr0() {
#    if defined(_MSC_VER)
    return _xgetbv(0);
#    else
    uint32_t eax = 0, edx = 0;
    __asm__ __volatile__("xgetbv" : "=a"(eax), "=d"(edx) : "c"(0));
    return (static_cast<uint64_t>(edx) << 32) | eax;
#    endif
}
#endif

inline std::string get_active_cpu_backend_name() {
    auto * dev = ggml_backend_dev_by_type(GGML_BACKEND_DEVICE_TYPE_CPU);
    if (!dev) {
        return "none";
    }
    auto * reg = ggml_backend_dev_backend_reg(dev);
#if defined(_WIN32)
    if (reg) {
        void * sym = ggml_backend_reg_get_proc_address(reg, "ggml_backend_get_features");
        if (!sym) {
            sym = ggml_backend_reg_get_proc_address(reg, "ggml_backend_init");
        }
        if (sym) {
            HMODULE hmod = nullptr;
            if (GetModuleHandleExW(
                    GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                    reinterpret_cast<LPCWSTR>(sym), &hmod) && hmod != nullptr) {
                wchar_t mod_path[MAX_PATH] = {};
                DWORD len = GetModuleFileNameW(hmod, mod_path, MAX_PATH);
                if (len > 0 && len < MAX_PATH) {
                    std::string fname = path_to_utf8(std::filesystem::path(mod_path).filename());
                    if (!fname.empty()) {
                        return fname;
                    }
                }
            }
        }
    }
#endif
    const char * desc = ggml_backend_dev_description(dev);
    if (desc && desc[0] != '\0') {
        return desc;
    }
    if (reg) {
        const char * rname = ggml_backend_reg_name(reg);
        if (rname && rname[0] != '\0') {
            return rname;
        }
    }
    return "CPU";
}

inline system_info_data get_system_info() {
    system_info_data info;

#if defined(_WIN32)
    typedef LONG(WINAPI * RtlGetVersionFn)(OSVERSIONINFOEXW *);
    OSVERSIONINFOEXW osvi = {};
    osvi.dwOSVersionInfoSize = sizeof(osvi);
    bool got_ver = false;
    HMODULE hNtdll = GetModuleHandleW(L"ntdll.dll");
    if (hNtdll != nullptr) {
        auto pRtlGetVersion = reinterpret_cast<RtlGetVersionFn>(
            reinterpret_cast<void *>(GetProcAddress(hNtdll, "RtlGetVersion")));
        if (pRtlGetVersion != nullptr && pRtlGetVersion(&osvi) == 0) {
            got_ver = true;
        }
    }
    if (!got_ver) {
#if defined(__GNUC__)
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wdeprecated-declarations"
#endif
        got_ver = GetVersionExW(reinterpret_cast<OSVERSIONINFOW *>(&osvi)) != 0;
#if defined(__GNUC__)
#pragma GCC diagnostic pop
#endif
    }

    SYSTEM_INFO sys_info = {};
    GetNativeSystemInfo(&sys_info);
    const char * arch = "x86";
    if (sys_info.wProcessorArchitecture == PROCESSOR_ARCHITECTURE_AMD64) {
        arch = "x64";
    } else if (sys_info.wProcessorArchitecture == PROCESSOR_ARCHITECTURE_ARM64) {
        arch = "ARM64";
    }

    if (got_ver) {
        std::string ver_label = "Windows";
        if (osvi.dwMajorVersion == 6 && osvi.dwMinorVersion == 1) {
            ver_label = "Windows 7";
        } else if (osvi.dwMajorVersion == 6 && osvi.dwMinorVersion == 2) {
            ver_label = "Windows 8";
        } else if (osvi.dwMajorVersion == 6 && osvi.dwMinorVersion == 3) {
            ver_label = "Windows 8.1";
        } else if (osvi.dwMajorVersion == 10 && osvi.dwBuildNumber >= 22000) {
            ver_label = "Windows 11";
        } else if (osvi.dwMajorVersion >= 10) {
            ver_label = "Windows 10";
        }

        std::string sp;
        if (osvi.wServicePackMajor > 0) {
            sp = " SP" + std::to_string(osvi.wServicePackMajor);
        }

        char buf[128];
        std::snprintf(buf, sizeof(buf), "%s%s %s (%lu.%lu.%lu)",
                      ver_label.c_str(), sp.c_str(), arch,
                      static_cast<unsigned long>(osvi.dwMajorVersion),
                      static_cast<unsigned long>(osvi.dwMinorVersion),
                      static_cast<unsigned long>(osvi.dwBuildNumber));
        info.os_name = buf;
    } else {
        info.os_name = std::string("Windows ") + arch;
    }

    MEMORYSTATUSEX mem = {};
    mem.dwLength = sizeof(mem);
    if (GlobalMemoryStatusEx(&mem)) {
        info.ram_info = format_bytes(mem.ullAvailPhys) + " free / " + format_bytes(mem.ullTotalPhys) + " total";
    } else {
        info.ram_info = "unknown";
    }
#else
    info.os_name  = "POSIX";
    info.ram_info = "unknown";
#endif

#if defined(__x86_64__) || defined(_M_AMD64)
    uint32_t regs[4] = {};
    cpuid_query(0x80000000u, 0, regs);
    const uint32_t max_ext = regs[0];
    if (max_ext >= 0x80000004u) {
        char brand[49] = {};
        for (uint32_t i = 0; i < 3; ++i) {
            cpuid_query(0x80000002u + i, 0, regs);
            std::memcpy(brand + i * 16, regs, 16);
        }
        info.cpu_brand = trim_copy(brand);
    }

    cpuid_query(0, 0, regs);
    const uint32_t max_leaf = regs[0];
    bool hw_sse42 = false;
    bool hw_avx   = false;
    bool hw_fma   = false;
    bool hw_f16c  = false;
    bool hw_avx2  = false;
    bool hw_avx512 = false;
    bool os_avx   = false;
    bool os_avx512 = false;

    if (max_leaf >= 1) {
        cpuid_query(1, 0, regs);
        hw_sse42 = (regs[2] & (1u << 20)) != 0;
        const bool osxsave = (regs[2] & (1u << 27)) != 0;
        const uint64_t xcr0 = osxsave ? read_xcr0() : 0;
        os_avx    = (xcr0 & 0x06u) == 0x06u;
        os_avx512 = os_avx && ((xcr0 & 0xE0u) == 0xE0u);
        hw_fma    = (regs[2] & (1u << 12)) != 0;
        hw_avx    = (regs[2] & (1u << 28)) != 0;
        hw_f16c   = (regs[2] & (1u << 29)) != 0;
    }
    if (max_leaf >= 7) {
        cpuid_query(7, 0, regs);
        hw_avx2   = (regs[1] & (1u << 5)) != 0;
        hw_avx512 = (regs[1] & (1u << 16)) != 0;
    }

    const char * sys_str = llama_print_system_info();
    std::string active_str = sys_str ? sys_str : "";

    auto has_feat = [&](const char * name) -> bool {
        return active_str.find(std::string(name) + " = 1") != std::string::npos;
    };

    std::vector<std::string> simd_tags;
    if (hw_sse42) {
        simd_tags.emplace_back("SSE4.2");
    }
    if (hw_avx && os_avx) {
        simd_tags.emplace_back("AVX");
    }
    if (hw_avx2 && os_avx) {
        simd_tags.emplace_back("AVX2");
    }
    if (hw_fma && os_avx) {
        simd_tags.emplace_back("FMA");
    }
    if (hw_f16c && os_avx) {
        simd_tags.emplace_back("F16C");
    }
    if (hw_avx512 && os_avx512) {
        simd_tags.emplace_back("AVX-512");
    }
    if (simd_tags.empty()) {
        simd_tags.emplace_back("SSE2");
    }

    std::string active_tier = "x64";
    if (has_feat("AVX512")) {
        active_tier = "AVX-512";
    } else if (has_feat("AVX2")) {
        active_tier = has_feat("FMA") ? "AVX2+FMA" : "AVX2";
    } else if (has_feat("AVX")) {
        active_tier = "AVX";
    } else if (hw_sse42) {
        active_tier = "SSE4.2";
    }

    info.simd_info = active_tier + " (CPU: ";
    for (size_t i = 0; i < simd_tags.size(); ++i) {
        if (i > 0) {
            info.simd_info += "/";
        }
        info.simd_info += simd_tags[i];
    }
    info.simd_info += ")";
#else
    info.cpu_brand = "Unknown CPU";
    info.simd_info = "Generic";
#endif

    info.backend_dll = get_active_cpu_backend_name();

    return info;
}

inline runtime_info_data make_runtime_info(const common_params & params) {
    runtime_info_data rt;
    const int32_t total = static_cast<int32_t>(std::thread::hardware_concurrency());
    const int32_t math_threads = common_cpu_get_num_math();
    rt.n_threads_total = total > 0 ? total : math_threads;
    rt.n_threads = params.cpuparams.n_threads > 0 ? params.cpuparams.n_threads : math_threads;
    rt.n_threads_batch = params.cpuparams_batch.n_threads > 0 ? params.cpuparams_batch.n_threads : rt.n_threads;
    rt.n_ctx    = params.n_ctx;
    rt.n_batch  = params.n_batch;
    rt.n_ubatch = params.n_ubatch;
    rt.n_gpu_layers = params.n_gpu_layers;
    rt.has_custom_sys_prompt = !params.system_prompt.empty();
    return rt;
}

#if defined(_WIN32)

class win_console {
public:
    win_console() {
        h_out_ = GetStdHandle(STD_OUTPUT_HANDLE);
        h_in_  = GetStdHandle(STD_INPUT_HANDLE);
        DWORD mode = 0;
        has_out_ = (h_out_ != INVALID_HANDLE_VALUE && h_out_ != nullptr &&
                    GetFileType(h_out_) == FILE_TYPE_CHAR && GetConsoleMode(h_out_, &mode));
        has_in_  = (h_in_  != INVALID_HANDLE_VALUE && h_in_  != nullptr &&
                    GetFileType(h_in_)  == FILE_TYPE_CHAR && GetConsoleMode(h_in_,  &mode));
        if (has_out_) {
            CONSOLE_SCREEN_BUFFER_INFO csbi = {};
            if (GetConsoleScreenBufferInfo(h_out_, &csbi)) {
                default_attrs_ = csbi.wAttributes;
            }
        }
    }

    ~win_console() {
        reset_color();
    }

    bool valid() const {
        return has_out_;
    }

    bool has_input() const {
        return has_in_;
    }

    WORD bg() const {
        return default_attrs_ & 0x00F0;
    }

    WORD default_attrs() const {
        return default_attrs_;
    }

    void set_color(WORD fg_attrs) const {
        if (has_out_) {
            SetConsoleTextAttribute(h_out_, bg() | (fg_attrs & 0x000F));
        }
    }

    void set_raw_attrs(WORD attrs) const {
        if (has_out_) {
            SetConsoleTextAttribute(h_out_, attrs);
        }
    }

    void reset_color() const {
        if (has_out_) {
            SetConsoleTextAttribute(h_out_, default_attrs_);
        }
    }

    int width() const {
        if (has_out_) {
            CONSOLE_SCREEN_BUFFER_INFO csbi = {};
            if (GetConsoleScreenBufferInfo(h_out_, &csbi)) {
                return std::max<int>(40, csbi.srWindow.Right - csbi.srWindow.Left + 1);
            }
        }
        return 80;
    }

    COORD cursor_pos() const {
        COORD pos = {0, 0};
        if (has_out_) {
            CONSOLE_SCREEN_BUFFER_INFO csbi = {};
            if (GetConsoleScreenBufferInfo(h_out_, &csbi)) {
                pos = csbi.dwCursorPosition;
            }
        }
        return pos;
    }

    void set_cursor_pos(SHORT x, SHORT y) const {
        if (has_out_) {
            COORD pos = {x, y};
            SetConsoleCursorPosition(h_out_, pos);
        }
    }

    void clear_screen() const {
        if (!has_out_) {
            return;
        }
        CONSOLE_SCREEN_BUFFER_INFO csbi = {};
        if (!GetConsoleScreenBufferInfo(h_out_, &csbi)) {
            return;
        }
        const DWORD cells = static_cast<DWORD>(csbi.dwSize.X) * static_cast<DWORD>(csbi.dwSize.Y);
        const COORD origin = {0, 0};
        DWORD written = 0;
        FillConsoleOutputCharacterW(h_out_, L' ', cells, origin, &written);
        FillConsoleOutputAttribute(h_out_, default_attrs_, cells, origin, &written);
        SetConsoleCursorPosition(h_out_, origin);
    }

    void fill_line(SHORT y, wchar_t ch, WORD attrs, SHORT count) const {
        if (!has_out_ || count <= 0) {
            return;
        }
        COORD pos = {0, y};
        DWORD written = 0;
        FillConsoleOutputCharacterW(h_out_, ch, static_cast<DWORD>(count), pos, &written);
        FillConsoleOutputAttribute(h_out_, attrs, static_cast<DWORD>(count), pos, &written);
    }

    void write_utf8(const std::string & s) const {
        if (s.empty()) {
            return;
        }
        if (has_out_) {
            int wlen = MultiByteToWideChar(CP_UTF8, 0, s.data(), static_cast<int>(s.size()), nullptr, 0);
            if (wlen > 0) {
                std::vector<wchar_t> wbuf(static_cast<size_t>(wlen));
                MultiByteToWideChar(CP_UTF8, 0, s.data(), static_cast<int>(s.size()), wbuf.data(), wlen);
                console::sanitize_win7_wchars(wbuf);
                if (!wbuf.empty()) {
                    DWORD written = 0;
                    WriteConsoleW(h_out_, wbuf.data(), static_cast<DWORD>(wbuf.size()), &written, nullptr);
                }
                return;
            }
        }
        std::fwrite(s.data(), 1, s.size(), stdout);
        std::fflush(stdout);
    }

    void write_colored(WORD fg_attrs, const std::string & s) const {
        set_color(fg_attrs);
        write_utf8(s);
        reset_color();
    }

    void write_rule(wchar_t ch, WORD fg_attrs, int len) const {
        if (has_out_ && len > 0) {
            CONSOLE_SCREEN_BUFFER_INFO csbi = {};
            if (GetConsoleScreenBufferInfo(h_out_, &csbi)) {
                DWORD written = 0;
                const WORD attrs = bg() | (fg_attrs & 0x000F);
                FillConsoleOutputCharacterW(h_out_, ch, static_cast<DWORD>(len), csbi.dwCursorPosition, &written);
                FillConsoleOutputAttribute(h_out_, attrs, static_cast<DWORD>(len), csbi.dwCursorPosition, &written);
                COORD next = {0, static_cast<SHORT>(csbi.dwCursorPosition.Y + 1)};
                if (next.Y >= csbi.dwSize.Y) {
                    write_utf8("\n");
                } else {
                    SetConsoleCursorPosition(h_out_, next);
                }
                return;
            }
        }
        std::string line(static_cast<size_t>(std::max(1, len)), static_cast<char>(ch));
        line.push_back('\n');
        write_utf8(line);
    }

    enum key_code {
        KEY_NONE = 0,
        KEY_UP,
        KEY_DOWN,
        KEY_HOME,
        KEY_END,
        KEY_ENTER,
        KEY_ESC,
        KEY_CHAR,
    };

    key_code read_key(wchar_t & out_ch) const {
        out_ch = 0;
        if (!has_in_) {
            return KEY_NONE;
        }
        while (true) {
            INPUT_RECORD rec = {};
            DWORD read = 0;
            if (!ReadConsoleInputW(h_in_, &rec, 1, &read) || read == 0) {
                return KEY_NONE;
            }
            if (rec.EventType != KEY_EVENT || !rec.Event.KeyEvent.bKeyDown) {
                continue;
            }
            const WORD vk = rec.Event.KeyEvent.wVirtualKeyCode;
            const wchar_t uc = rec.Event.KeyEvent.uChar.UnicodeChar;
            if (vk == VK_UP)     return KEY_UP;
            if (vk == VK_DOWN)   return KEY_DOWN;
            if (vk == VK_HOME)   return KEY_HOME;
            if (vk == VK_END)    return KEY_END;
            if (vk == VK_RETURN) return KEY_ENTER;
            if (vk == VK_ESCAPE) return KEY_ESC;
            if (uc != 0) {
                out_ch = uc;
                return KEY_CHAR;
            }
        }
    }

private:
    HANDLE h_out_ = INVALID_HANDLE_VALUE;
    HANDLE h_in_  = INVALID_HANDLE_VALUE;
    bool   has_out_ = false;
    bool   has_in_  = false;
    WORD   default_attrs_ = FOREGROUND_RED | FOREGROUND_GREEN | FOREGROUND_BLUE;
};

#endif // _WIN32

inline void ensure_win7_truetype_font() {
#if defined(_WIN32)
    HANDLE hOut = GetStdHandle(STD_OUTPUT_HANDLE);
    DWORD mode = 0;
    if (hOut == INVALID_HANDLE_VALUE || hOut == nullptr ||
            GetFileType(hOut) != FILE_TYPE_CHAR || !GetConsoleMode(hOut, &mode)) {
        return;
    }

    CONSOLE_FONT_INFOEX cfi{};
    cfi.cbSize = sizeof(cfi);
    SHORT target_height = 16;
    bool need_switch = true;
    if (GetCurrentConsoleFontEx(hOut, FALSE, &cfi)) {
        if (cfi.dwFontSize.Y >= 12 && cfi.dwFontSize.Y <= 28) {
            target_height = cfi.dwFontSize.Y;
        }
        const bool is_truetype = (cfi.FontFamily & TMPF_TRUETYPE) != 0;
        const bool supports_cyrillic =
            (_wcsicmp(cfi.FaceName, L"Lucida Console") == 0) ||
            (_wcsicmp(cfi.FaceName, L"Consolas") == 0);
        if (is_truetype && supports_cyrillic) {
            need_switch = false;
        }
    }

    if (need_switch) {
        CONSOLE_FONT_INFOEX next{};
        next.cbSize = sizeof(next);
        next.nFont = 0;
        next.dwFontSize.X = 0;
        next.dwFontSize.Y = target_height;
        next.FontFamily = FF_DONTCARE;
        next.FontWeight = FW_NORMAL;
        std::wcsncpy(next.FaceName, L"Lucida Console", LF_FACESIZE - 1);
        next.FaceName[LF_FACESIZE - 1] = L'\0';
        SetCurrentConsoleFontEx(hOut, FALSE, &next);
    }
#endif
}

inline void init_console() {
#if defined(_WIN32)
    SetConsoleOutputCP(CP_UTF8);
    SetConsoleCP(CP_UTF8);
    SetConsoleTitleW(L"retro.cpp CLI");
    ensure_win7_truetype_font();
#endif
}

inline size_t utf8_codepoint_len(const std::string & s) {
    size_t count = 0;
    for (unsigned char c : s) {
        if ((c & 0xC0u) != 0x80u) {
            ++count;
        }
    }
    return count;
}

inline std::string fit_text(const std::string & s, size_t max_chars) {
    if (utf8_codepoint_len(s) <= max_chars) {
        return s;
    }
    if (max_chars <= 3) {
        std::string out;
        size_t chars = 0;
        for (size_t i = 0; i < s.size(); ++i) {
            if ((static_cast<unsigned char>(s[i]) & 0xC0u) != 0x80u) {
                if (chars >= max_chars) break;
                ++chars;
            }
            out.push_back(s[i]);
        }
        return out;
    }
    const size_t limit = max_chars - 3;
    std::string out;
    size_t chars = 0;
    for (size_t i = 0; i < s.size(); ++i) {
        if ((static_cast<unsigned char>(s[i]) & 0xC0u) != 0x80u) {
            if (chars >= limit) break;
            ++chars;
        }
        out.push_back(s[i]);
    }
    out += "...";
    return out;
}

inline void print_retro_header(const system_info_data & sys,
                               const runtime_info_data * rt = nullptr) {
#if defined(_WIN32)
    win_console con;
    const int box_w = std::min(78, std::max(58, con.width() - 2));
    const int inner_w = box_w - 4;

    // Calm classic terminal palette
    const WORD c_border = FOREGROUND_INTENSITY;
    const WORD c_label  = FOREGROUND_RED | FOREGROUND_GREEN | FOREGROUND_BLUE;
    const WORD c_white  = FOREGROUND_RED | FOREGROUND_GREEN | FOREGROUND_BLUE | FOREGROUND_INTENSITY;
    const WORD c_accent = FOREGROUND_GREEN | FOREGROUND_BLUE; // calm muted teal

    con.write_utf8("\n");
    const char * logo[] = {
        "  ____  _____ _____ ____   ___     ____ ____  ____  ",
        " |  _ \\| ____|_   _|  _ \\ / _ \\   / ___|  _ \\|  _ \\ ",
        " | |_) |  _|   | | | |_) | | | | | |   | |_) | |_) |",
        " |  _ <| |___  | | |  _ <| |_| |_| |___|  __/|  __/ ",
        " |_| \\_\\_____| |_| |_| \\_\\\\___/(_)\\____|_|   |_|    ",
    };
    for (int i = 0; i < 5; ++i) {
        con.write_colored(c_white, std::string(logo[i]) + "\n");
    }

    auto print_kv = [&](const char * label, const std::string & val, WORD val_color) {
        con.write_colored(c_border, "| ");
        con.write_colored(c_label, label);
        const size_t label_len = std::strlen(label);
        const size_t max_val = static_cast<size_t>(std::max<int>(8, inner_w - static_cast<int>(label_len)));
        const std::string clipped = fit_text(val, max_val);
        const size_t clipped_chars = utf8_codepoint_len(clipped);
        con.write_colored(val_color, clipped);
        if (clipped_chars < max_val) {
            con.write_utf8(std::string(max_val - clipped_chars, ' '));
        }
        con.write_colored(c_border, " |\n");
    };

    const std::string border = "+" + std::string(static_cast<size_t>(box_w - 2), '-') + "+\n";
    con.write_colored(c_border, border);
    print_kv("VERSION : ", RETRO_FULL_VERSION, c_white);
    print_kv("OS      : ", sys.os_name,     c_white);
    print_kv("RAM     : ", sys.ram_info,    c_white);
    if (!sys.cpu_brand.empty()) {
        print_kv("CPU     : ", sys.cpu_brand, c_white);
    }
    print_kv("SIMD    : ", sys.simd_info,   c_accent);
    print_kv("BACKEND : ", sys.backend_dll, c_accent);

    {
        std::string gpu_str = "None (CPU mode)";
        WORD gpu_color = c_label;
        if (rt != nullptr && rt->gpu_layers_offloaded > 0 && !rt->gpu_device.empty()) {
            gpu_str = rt->gpu_device + " (" + std::to_string(rt->gpu_layers_offloaded) + "/" +
                      std::to_string(rt->gpu_layers_total) + " layers)";
            gpu_color = c_accent;
        } else if (rt != nullptr && rt->gpu_layers_total == 0 && rt->n_gpu_layers != 0) {
            for (size_t i = 0; i < ggml_backend_dev_count(); ++i) {
                ggml_backend_dev_t dev = ggml_backend_dev_get(i);
                const auto dtype = ggml_backend_dev_type(dev);
                if (dtype == GGML_BACKEND_DEVICE_TYPE_GPU || dtype == GGML_BACKEND_DEVICE_TYPE_IGPU) {
                    const char * dname = ggml_backend_dev_description(dev);
                    if (!dname || !*dname) {
                        dname = ggml_backend_dev_name(dev);
                    }
                    if (dname && *dname) {
                        gpu_str = std::string(dname) + " (ready)";
                        gpu_color = c_accent;
                    }
                    break;
                }
            }
        }
        print_kv("GPU     : ", gpu_str, gpu_color);
    }

    if (rt != nullptr && rt->n_threads > 0) {
        std::string thr = std::to_string(rt->n_threads) + " / " + std::to_string(rt->n_threads_total);
        if (rt->n_threads_batch > 0 && rt->n_threads_batch != rt->n_threads) {
            thr += " (batch: " + std::to_string(rt->n_threads_batch) + ")";
        }
        print_kv("THREADS : ", thr, c_white);
    }

    if (rt != nullptr && !rt->model_name.empty()) {
        con.write_colored(c_border, border);

        std::string m_line = rt->model_name;
        if (!rt->model_ftype.empty()) {
            m_line += " [" + rt->model_ftype + "]";
        }
        print_kv("MODEL   : ", m_line, c_white);

        std::string params_line;
        const std::string p_cnt = format_params_count(rt->model_n_params);
        if (!p_cnt.empty() && rt->model_size > 0) {
            params_line = p_cnt + " | " + format_bytes(rt->model_size);
        } else if (!p_cnt.empty()) {
            params_line = p_cnt;
        } else if (rt->model_size > 0) {
            params_line = format_bytes(rt->model_size);
        }
        if (!params_line.empty()) {
            print_kv("PARAMS  : ", params_line, c_white);
        }

        if (rt->n_ctx > 0 || rt->n_batch > 0) {
            std::string ctx_line;
            if (rt->n_ctx > 0) {
                ctx_line = std::to_string(rt->n_ctx) + " tokens";
            } else {
                ctx_line = "auto";
            }
            if (rt->n_batch > 0) {
                ctx_line += " (batch: " + std::to_string(rt->n_batch);
                if (rt->n_ubatch > 0 && rt->n_ubatch != rt->n_batch) {
                    ctx_line += " / ubatch: " + std::to_string(rt->n_ubatch);
                }
                ctx_line += ")";
            }
            print_kv("CONTEXT : ", ctx_line, c_white);
        }

        if (!rt->modalities.empty()) {
            print_kv("MODES   : ", rt->modalities, c_white);
        }
        if (rt->has_custom_sys_prompt) {
            print_kv("SYSTEM  : ", "custom system prompt active", c_white);
        }
    }
    con.write_colored(c_border, border);

    if (rt != nullptr && !rt->model_name.empty()) {
        con.write_colored(c_label, "Commands: ");
        con.write_colored(c_border, "/exit (or Ctrl+C)  /regen  /clear  /read <file>  /glob <pat>");
        if (rt->has_vision) con.write_colored(c_border, "  /image <file>");
        if (rt->has_audio)  con.write_colored(c_border, "  /audio <file>");
        if (rt->has_video)  con.write_colored(c_border, "  /video <file>");
        con.write_utf8("\n");
        con.write_rule(L'-', c_border, box_w);
    }
#else
    std::printf("\n%s | %s | RAM: %s | SIMD: %s | Backend: %s\n",
                RETRO_FULL_VERSION, sys.os_name.c_str(), sys.ram_info.c_str(), sys.simd_info.c_str(), sys.backend_dll.c_str());
    if (rt != nullptr && !rt->model_name.empty()) {
        std::printf("Model: %s (%s) | Context: %d tokens (batch %d) | Threads: %d / %d\n",
                    rt->model_name.c_str(), rt->model_ftype.c_str(),
                    rt->n_ctx, rt->n_batch, rt->n_threads, rt->n_threads_total);
        if (rt->has_custom_sys_prompt) {
            std::printf("using custom system prompt\n");
        }
        std::printf("Commands: /exit, /regen, /clear, /read <file>, /glob <pattern>\n\n");
    }
#endif
}

inline void print_timings(double prompt_tps, double gen_tps) {
    char pbuf[32];
    char gbuf[32];
    std::snprintf(pbuf, sizeof(pbuf), "%.1f t/s", prompt_tps);
    std::snprintf(gbuf, sizeof(gbuf), "%.1f t/s", gen_tps);

#if defined(_WIN32)
    win_console con;
    const WORD c_border = FOREGROUND_INTENSITY;
    const WORD c_label  = FOREGROUND_RED | FOREGROUND_GREEN | FOREGROUND_BLUE;
    const WORD c_white  = FOREGROUND_RED | FOREGROUND_GREEN | FOREGROUND_BLUE | FOREGROUND_INTENSITY;

    std::string body = " Prompt: " + std::string(pbuf) + "  |  Generation: " + std::string(gbuf) + " ";
    std::string border = "+" + std::string(body.size(), '-') + "+\n";

    con.write_utf8("\n");
    con.write_colored(c_border, border);
    con.write_colored(c_border, "|");
    con.write_colored(c_label,  " Prompt: ");
    con.write_colored(c_white,  pbuf);
    con.write_colored(c_border, "  |  ");
    con.write_colored(c_label,  "Generation: ");
    con.write_colored(c_white,  gbuf);
    con.write_colored(c_border, " |\n");
    con.write_colored(c_border, border);
#else
    std::printf("\n[ Prompt: %s | Generation: %s ]\n", pbuf, gbuf);
#endif
}

inline std::filesystem::path get_executable_dir() {
#if defined(_WIN32)
    wchar_t buf[MAX_PATH] = {};
    DWORD len = GetModuleFileNameW(nullptr, buf, MAX_PATH);
    if (len > 0 && len < MAX_PATH) {
        return std::filesystem::path(buf).parent_path();
    }
#endif
    return std::filesystem::current_path();
}

inline std::vector<model_entry> scan_gguf_models() {
    std::vector<model_entry> result;
    std::set<std::string> seen_canonical;
    std::error_code ec;

    const auto cwd = std::filesystem::current_path(ec);
    const auto exe_dir = get_executable_dir();

    auto is_gguf = [](const std::filesystem::path & p) -> bool {
        std::string ext = path_to_utf8(p.extension());
        std::transform(ext.begin(), ext.end(), ext.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
        return ext == ".gguf";
    };

    auto add_file = [&](const std::filesystem::path & p) {
        std::error_code fec;
        if (!std::filesystem::is_regular_file(p, fec) || !is_gguf(p)) {
            return;
        }
        auto canon = std::filesystem::weakly_canonical(p, fec);
        std::string key = fec ? path_to_utf8(p) : path_to_utf8(canon);
        std::string key_lwr = key;
        std::transform(key_lwr.begin(), key_lwr.end(), key_lwr.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
        if (!seen_canonical.insert(key_lwr).second) {
            return;
        }

        uint64_t fsize = std::filesystem::file_size(p, fec);
        if (fec) {
            fsize = 0;
        }

        std::string disp = path_to_utf8(p.filename());
        if (!cwd.empty()) {
            auto rel = std::filesystem::relative(p, cwd, fec);
            if (!fec && !rel.empty()) {
                std::string rel_s = path_to_utf8(rel);
                if (rel_s.rfind("..", 0) != 0) {
                    disp = rel_s;
                }
            }
        }

        std::string fname_lwr = path_to_utf8(p.filename());
        std::transform(fname_lwr.begin(), fname_lwr.end(), fname_lwr.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });

        model_entry entry;
        entry.full_path    = path_to_utf8(p);
        entry.display_name = disp;
        entry.size_bytes   = fsize;
        entry.is_mmproj    = fname_lwr.find("mmproj") != std::string::npos;
        result.push_back(std::move(entry));
    };

    auto scan_dir = [&](const std::filesystem::path & dir, bool recursive) {
        std::error_code dec;
        if (!std::filesystem::exists(dir, dec) || !std::filesystem::is_directory(dir, dec)) {
            return;
        }
        if (recursive) {
            for (const auto & it : std::filesystem::recursive_directory_iterator(
                     dir, std::filesystem::directory_options::skip_permission_denied, dec)) {
                if (dec) {
                    dec.clear();
                    continue;
                }
                add_file(it.path());
            }
        } else {
            for (const auto & it : std::filesystem::directory_iterator(
                     dir, std::filesystem::directory_options::skip_permission_denied, dec)) {
                if (dec) {
                    dec.clear();
                    continue;
                }
                add_file(it.path());
            }
        }
    };

    scan_dir(cwd, false);
    scan_dir(cwd / "models", true);
    if (!exe_dir.empty()) {
        scan_dir(exe_dir, false);
        scan_dir(exe_dir / "models", true);
    }

    std::sort(result.begin(), result.end(), [](const model_entry & a, const model_entry & b) {
        if (a.is_mmproj != b.is_mmproj) {
            return !a.is_mmproj;
        }
        std::string al = a.display_name;
        std::string bl = b.display_name;
        std::transform(al.begin(), al.end(), al.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
        std::transform(bl.begin(), bl.end(), bl.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
        return al < bl;
    });

    return result;
}

inline void wait_any_key(const std::string & prompt = "Press any key to exit...") {
#if defined(_WIN32)
    win_console con;
    con.write_colored(FOREGROUND_INTENSITY, "\n" + prompt + "\n");
    if (con.has_input()) {
        wchar_t dummy = 0;
        con.read_key(dummy);
        return;
    }
#endif
    std::printf("\n%s\n", prompt.c_str());
    std::fflush(stdout);
    std::getchar();
}

inline bool select_model_interactive(std::string & out_model_path, const common_params & params) {
#if defined(_WIN32)
    win_console con;
    if (!con.valid() || !con.has_input()) {
        return false;
    }

    const WORD c_border = FOREGROUND_INTENSITY;
    const WORD c_label  = FOREGROUND_RED | FOREGROUND_GREEN | FOREGROUND_BLUE;
    const WORD c_white  = FOREGROUND_RED | FOREGROUND_GREEN | FOREGROUND_BLUE | FOREGROUND_INTENSITY;
    const WORD c_red    = FOREGROUND_RED | FOREGROUND_INTENSITY;
    const WORD c_sel    = BACKGROUND_RED | BACKGROUND_GREEN | BACKGROUND_BLUE; // classic black on light gray

    const system_info_data sys = get_system_info();
    const runtime_info_data rt = make_runtime_info(params);
    std::vector<model_entry> models = scan_gguf_models();

    if (models.empty()) {
        con.clear_screen();
        print_retro_header(sys, &rt);
        const int box_w = std::min(78, std::max(58, con.width() - 2));
        con.write_colored(c_red,   "\nNo .gguf models found in current folder or models\\ directory.\n");
        con.write_colored(c_white, "To get started:\n");
        con.write_colored(c_label, "  1. Put one or more .gguf model files into this folder or models\\\n");
        con.write_colored(c_label, "  2. Double-click retro.exe again, or run:\n");
        con.write_colored(c_white, "     retro.exe -m path\\to\\model.gguf\n");
        con.write_rule(L'-', c_border, box_w);
        wait_any_key("Press any key to exit...");
        return false;
    }

    size_t selected = 0;
    size_t scroll_offset = 0;
    const size_t max_visible = 10;

    con.clear_screen();
    print_retro_header(sys, &rt);

    const int box_w = std::min(78, std::max(58, con.width() - 2));
    con.write_colored(c_label, "Select a GGUF model to launch:\n");
    con.write_colored(c_border, "+" + std::string(static_cast<size_t>(box_w - 2), '-') + "+\n");

    const COORD list_origin = con.cursor_pos();
    const size_t visible_rows = std::min(max_visible, models.size());

    auto draw_list = [&]() {
        if (selected < scroll_offset) {
            scroll_offset = selected;
        } else if (selected >= scroll_offset + visible_rows) {
            scroll_offset = selected - visible_rows + 1;
        }

        for (size_t row = 0; row < visible_rows; ++row) {
            const size_t idx = scroll_offset + row;
            const SHORT y = static_cast<SHORT>(list_origin.Y + static_cast<SHORT>(row));
            con.set_cursor_pos(0, y);

            const auto & m = models[idx];
            const bool is_sel = (idx == selected);

            char idx_buf[16];
            std::snprintf(idx_buf, sizeof(idx_buf), "%2zu. ", idx + 1);
            const std::string size_str = " (" + format_bytes(m.size_bytes) + ")";
            const int inner_w = box_w - 4;
            const int name_max = std::max(12, inner_w - 4 - static_cast<int>(size_str.size()) - 2);
            const std::string name_str = fit_text(m.display_name, static_cast<size_t>(name_max));

            std::string row_text = std::string(is_sel ? "> " : "  ") + idx_buf + name_str;
            const size_t row_chars = utf8_codepoint_len(row_text) + size_str.size();
            const int pad = inner_w - static_cast<int>(row_chars);
            if (pad > 0) {
                row_text.append(static_cast<size_t>(pad), ' ');
            }
            row_text += size_str;

            con.write_colored(c_border, "| ");
            if (is_sel) {
                con.set_raw_attrs(c_sel);
                con.write_utf8(row_text);
                con.reset_color();
            } else {
                con.write_colored(c_label, std::string("  ") + idx_buf);
                con.write_colored(m.is_mmproj ? c_border : c_white, name_str);
                if (pad > 0) {
                    con.write_utf8(std::string(static_cast<size_t>(pad), ' '));
                }
                con.write_colored(c_label, size_str);
            }
            con.write_colored(c_border, " |\n");
        }

        con.set_cursor_pos(0, static_cast<SHORT>(list_origin.Y + static_cast<SHORT>(visible_rows)));
        con.write_colored(c_border, "+" + std::string(static_cast<size_t>(box_w - 2), '-') + "+\n");
        char status_buf[128];
        std::snprintf(status_buf, sizeof(status_buf), "Models: %zu  |  Selected: %zu/%zu",
                      models.size(), selected + 1, models.size());
        con.fill_line(static_cast<SHORT>(list_origin.Y + static_cast<SHORT>(visible_rows) + 1),
                      L' ', con.default_attrs(), static_cast<SHORT>(box_w));
        con.write_colored(c_label, std::string(status_buf) + "\n");
        con.write_colored(c_border, "[Up/Down] Move  [1-9] Quick Pick  [Enter] Load  [R] Rescan  [Esc/Q] Exit\n");
    };

    draw_list();

    while (true) {
        wchar_t ch = 0;
        const auto key = con.read_key(ch);
        if (key == win_console::KEY_NONE || key == win_console::KEY_ESC) {
            con.write_utf8("\n");
            return false;
        }
        if (key == win_console::KEY_UP) {
            selected = (selected == 0) ? (models.size() - 1) : (selected - 1);
            draw_list();
        } else if (key == win_console::KEY_DOWN) {
            selected = (selected + 1) % models.size();
            draw_list();
        } else if (key == win_console::KEY_HOME) {
            selected = 0;
            draw_list();
        } else if (key == win_console::KEY_END) {
            selected = models.size() - 1;
            draw_list();
        } else if (key == win_console::KEY_ENTER) {
            out_model_path = models[selected].full_path;
            con.write_colored(c_white, "\nSelected: " + models[selected].display_name + "\n");
            return true;
        } else if (key == win_console::KEY_CHAR) {
            if (ch == L'q' || ch == L'Q') {
                con.write_utf8("\n");
                return false;
            }
            if (ch == L'w' || ch == L'W' || ch == L'k' || ch == L'K') {
                selected = (selected == 0) ? (models.size() - 1) : (selected - 1);
                draw_list();
            } else if (ch == L's' || ch == L'S' || ch == L'j' || ch == L'J') {
                selected = (selected + 1) % models.size();
                draw_list();
            } else if (ch == L' ') {
                out_model_path = models[selected].full_path;
                con.write_colored(c_white, "\nSelected: " + models[selected].display_name + "\n");
                return true;
            } else if (ch == L'r' || ch == L'R') {
                models = scan_gguf_models();
                if (models.empty()) {
                    con.write_colored(c_red, "\nNo .gguf models found.\n");
                    wait_any_key("Press any key to exit...");
                    return false;
                }
                selected = 0;
                scroll_offset = 0;
                return select_model_interactive(out_model_path, params);
            } else if (ch >= L'1' && ch <= L'9') {
                const size_t pick = static_cast<size_t>(ch - L'1');
                if (pick < models.size()) {
                    out_model_path = models[pick].full_path;
                    con.write_colored(c_white, "\nSelected: " + models[pick].display_name + "\n");
                    return true;
                }
            }
        }
    }
#else
    (void) out_model_path;
    (void) params;
    return false;
#endif
}

} // namespace retro_tui
