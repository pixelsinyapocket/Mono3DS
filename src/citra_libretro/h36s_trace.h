// Mono3DS H36S startup diagnostics. GPL-3.0-or-later
#pragma once

#ifdef MONO3DS_H36S
#include <fcntl.h>
#include <signal.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <ucontext.h>
#include <unistd.h>

#define H36_TRACE(...) do { fprintf(stderr, "[Mono3DS D41] " __VA_ARGS__); \
    fputc('\n', stderr); fflush(stderr); } while (0)

namespace H36Trace {
// Batocera kernels without CONFIG_PROC_PAGE_MONITOR still report process
// residency. Never count mapped file sizes as resident bytes.
inline void ResidentSnapshot(const char* phase) {
    FILE* status = fopen("/proc/self/status", "r");
    if (!status)
        return;
    char line[256];
    unsigned rss = 0, anon = 0, files = 0, shared = 0;
    while (fgets(line, sizeof(line), status)) {
        if (sscanf(line, "VmRSS: %u", &rss) == 1 ||
            sscanf(line, "RssAnon: %u", &anon) == 1 ||
            sscanf(line, "RssFile: %u", &files) == 1 ||
            sscanf(line, "RssShmem: %u", &shared) == 1)
            continue;
    }
    fclose(status);
    H36_TRACE("Process %s KiB rss=%u anon=%u file=%u shmem=%u", phase, rss, anon, files, shared);
}
// File-backed mappings are identifiable. The heap, JIT and anonymous driver
// allocations share an address space and cannot be assigned by pathname.
inline void MemorySnapshot(const char* phase) {
    ResidentSnapshot(phase);
    FILE* file = fopen("/proc/self/smaps", "r");
    if (!file) {
        H36_TRACE("Memory %s: smaps unavailable", phase);
        return;
    }
    struct Totals {
        unsigned rss{}, pss{}, private_kb{};
    };
    enum { Frontend, CoreImage, Graphics, Heap, Anonymous, Other, Total };
    Totals totals[Total + 1]{};
    const char* names[] = {"retroarch_image", "core_image", "graphics_maps", "heap",
                           "anonymous", "other_files", "total"};
    char line[1024];
    int group = Anonymous;
    while (fgets(line, sizeof(line), file)) {
        if (!strncmp(line, "Rss:", 4))
            totals[group].rss += strtoul(line + 4, nullptr, 10);
        else if (!strncmp(line, "Pss:", 4))
            totals[group].pss += strtoul(line + 4, nullptr, 10);
        else if (!strncmp(line, "Private_Clean:", 14) || !strncmp(line, "Private_Dirty:", 14))
            totals[group].private_kb += strtoul(line + 14, nullptr, 10);
        else if (line[0] >= '0' && line[0] <= 'f' &&
                 line[strspn(line, "0123456789abcdefABCDEF")] == '-') {
            const char* path = strchr(line, '/');
            if (strstr(line, "[heap]"))
                group = Heap;
            else if (!path || strstr(path, "/dev/zero") || strstr(path, "/memfd:"))
                group = Anonymous;
            else if (strstr(path, "mono3ds_") && strstr(path, "libretro.so"))
                group = CoreImage;
            else if (strstr(path, "/retroarch\n"))
                group = Frontend;
            else if (strstr(path, "libGLES") || strstr(path, "libEGL") ||
                     strstr(path, "libpvr") || strstr(path, "/dev/dri/") ||
                     strstr(path, "libIMG") || strstr(path, "libusc") || strstr(path, "libPVR"))
                group = Graphics;
            else
                group = Other;
        }
    }
    fclose(file);
    for (int i = 0; i <= Total; ++i) {
        const auto& m = totals[i];
        if (i != Total) {
            totals[Total].rss += m.rss;
            totals[Total].pss += m.pss;
            totals[Total].private_kb += m.private_kb;
        }
        H36_TRACE("Memory %s %s KiB rss=%u pss=%u private=%u", phase, names[i],
                  m.rss, m.pss, m.private_kb);
    }
}

inline struct sigaction previous{};
inline bool installed{};

// No heap, stdio or unwinding in the fault handler. Keep the matching unstripped
// ELF on the build host for offline symbol lookup using the recorded mappings.
inline void Fault(int sig, siginfo_t* info, void* raw) {
    const auto& cpu = static_cast<ucontext_t*>(raw)->uc_mcontext;
    char line[] = "[Mono3DS D41] SIGSEGV PC=0000000000000000 LR=0000000000000000 ADDR=0000000000000000\n";
    char* p = line;
    const uintptr_t values[] = {cpu.pc, cpu.regs[30], reinterpret_cast<uintptr_t>(info->si_addr)};
    for (auto value : values) {
        while (*p++ != '=') {}
        for (int shift = 60; shift >= 0; shift -= 4)
            *p++ = "0123456789abcdef"[(value >> shift) & 15];
    }
    auto emit = [](const char* data, size_t size) {
        while (size) {
            const auto n = write(STDERR_FILENO, data, size);
            if (n <= 0) break;
            size -= n;
            data += n;
        }
    };
    emit(line, sizeof(line) - 1);
    const int fd = open("/proc/self/maps", O_RDONLY);
    if (fd >= 0) {
        char buf[1024];
        for (int i = 0; i < 256; ++i) {
            const auto n = read(fd, buf, sizeof(buf));
            if (n <= 0) break;
            emit(buf, n);
        }
        close(fd);
    }
    raise(sig); // SA_RESETHAND restores the normal fatal outcome.
}

inline void Begin() {
    if (sigaction(SIGSEGV, nullptr, &previous) || previous.sa_handler != SIG_DFL) {
        H36_TRACE("Keeping existing fault handler");
        return;
    }
    struct sigaction action{};
    sigemptyset(&action.sa_mask);
    action.sa_flags = SA_SIGINFO | SA_RESETHAND;
    action.sa_sigaction = Fault;
    installed = sigaction(SIGSEGV, &action, nullptr) == 0;
    H36_TRACE("Startup fault trace armed=%d", installed);
}

inline void End() {
    struct sigaction current{};
    if (installed && !sigaction(SIGSEGV, nullptr, &current) &&
        current.sa_sigaction == Fault)
        sigaction(SIGSEGV, &previous, nullptr);
    installed = false;
}
} // namespace H36Trace
#else
#define H36_TRACE(...) ((void)0)
#endif
