// highaddr -- start a program with every free byte of its address space below 2 GB reserved, so what it allocates later
// lands above 0x80000000.  Development only, never shipped.
//
// Why: an LAA exe that never got a pointer above 2 GB has not been tested
// as LAA.  Windows hands out addresses bottom-up, so in ordinary runs the high half is used only once the low half is full.
// Code that compares pointers as signed ints, keeps a flag in bit 31, or stores an address in an int and sign-extends it
// works until then and fails "at random" afterwards.  This forces the case from the first allocation.
//
//   highaddr.exe [--keep-low-mb N] [--log <file>] [--every <s>] <program.exe> [its arguments]
//
// The child starts suspended; free regions below 2 GB are reserved (MEM_RESERVE, PAGE_NOACCESS, never committed); the
// child runs.  Every --every seconds (default 5) the child's address space is walked and one line written: committed MB
// below / above 2 GB by type (private, mapped, image), largest free region on each side.  The exit code is the child's.
// --keep-low-mb leaves that much of the highest free space below 2 GB unreserved (for a component that insists on low
// memory; 0 = reserve it all).
#define WIN32_LEAN_AND_MEAN
#include <windows.h>

#include <cstdarg>
#include <cstdio>
#include <cwchar>
#include <string>
#include <vector>

namespace {

constexpr ULONGLONG kTwoGb = 0x80000000ull;
constexpr ULONGLONG kGranularity = 0x10000ull;

FILE *g_log = nullptr;

void Line(const char *format, ...) {
    char text[1024];
    va_list args;
    va_start(args, format);
    vsnprintf(text, sizeof(text), format, args);
    va_end(args);
    SYSTEMTIME t;
    GetLocalTime(&t);
    char stamp[32];
    snprintf(stamp, sizeof(stamp), "%02u:%02u:%02u.%03u ", t.wHour, t.wMinute, t.wSecond, t.wMilliseconds);
    fputs(stamp, stdout);
    fputs(text, stdout);
    fputc('\n', stdout);
    fflush(stdout);
    if (g_log) {
        fputs(stamp, g_log);
        fputs(text, g_log);
        fputc('\n', g_log);
        fflush(g_log);
    }
}

struct Usage {
    ULONGLONG committed[2][3] = {};   // [below/above 2 GB][private, mapped, image]
    ULONGLONG largestFree[2] = {};
    ULONGLONG reserved[2] = {};       // reserved, not committed (ours included)
};

// The child is 32-bit (WOW64): its user space ends at 4 GB at most.
Usage Measure(HANDLE process) {
    Usage u;
    ULONGLONG p = kGranularity;
    MEMORY_BASIC_INFORMATION m = {};
    while (p < 0x100000000ull && VirtualQueryEx(process, reinterpret_cast<LPCVOID>(p), &m, sizeof(m)) == sizeof(m)) {
        const ULONGLONG base = ULONGLONG(reinterpret_cast<uintptr_t>(m.BaseAddress));
        const ULONGLONG end = base + m.RegionSize;
        if (end <= p) break;
        // split a region that straddles 2 GB
        for (int side = 0; side < 2; ++side) {
            const ULONGLONG lo = side == 0 ? base : (base > kTwoGb ? base : kTwoGb);
            const ULONGLONG hi = side == 0 ? (end < kTwoGb ? end : kTwoGb) : end;
            if (hi <= lo) continue;
            const ULONGLONG n = hi - lo;
            if (m.State == MEM_FREE) {
                if (n > u.largestFree[side]) u.largestFree[side] = n;
            } else if (m.State == MEM_RESERVE) {
                u.reserved[side] += n;
            } else if (m.State == MEM_COMMIT) {
                const int type = m.Type == MEM_PRIVATE ? 0 : m.Type == MEM_MAPPED ? 1 : 2;
                u.committed[side][type] += n;
            }
        }
        p = end;
    }
    return u;
}

void Report(const char *when, const Usage &u) {
    auto mb = [](ULONGLONG b) { return unsigned(b >> 20); };
    Line("%s: committed below 2 GB private %u / mapped %u / image %u MB; ABOVE 2 GB private %u / mapped %u / image %u MB; "
         "largest free below %u MB, above %u MB",
         when, mb(u.committed[0][0]), mb(u.committed[0][1]), mb(u.committed[0][2]), mb(u.committed[1][0]), mb(u.committed[1][1]),
         mb(u.committed[1][2]), mb(u.largestFree[0]), mb(u.largestFree[1]));
}

std::wstring Quote(const wchar_t *a) {
    std::wstring s = L"\"";
    s += a;
    s += L"\"";
    return s;
}

}  // namespace

int wmain(int argc, wchar_t **argv) {
    unsigned keepLowMb = 0, every = 5;
    std::wstring logPath;
    int i = 1;
    for (; i < argc; ++i) {
        if (wcscmp(argv[i], L"--keep-low-mb") == 0 && i + 1 < argc) keepLowMb = unsigned(_wtoi(argv[++i]));
        else if (wcscmp(argv[i], L"--log") == 0 && i + 1 < argc) logPath = argv[++i];
        else if (wcscmp(argv[i], L"--every") == 0 && i + 1 < argc) every = unsigned(_wtoi(argv[++i]));
        else break;
    }
    if (i >= argc) {
        fputs("highaddr.exe [--keep-low-mb N] [--log <file>] [--every <s>] <program.exe> [arguments]\n", stderr);
        return 100;
    }
    if (!logPath.empty()) _wfopen_s(&g_log, logPath.c_str(), L"a");
    if (every == 0) every = 5;

    const std::wstring program = argv[i];
    std::wstring commandLine = Quote(argv[i]);
    for (int k = i + 1; k < argc; ++k) commandLine += L" " + Quote(argv[k]);
    std::wstring folder = program;
    const size_t slash = folder.find_last_of(L"\\/");
    folder = slash == std::wstring::npos ? std::wstring() : folder.substr(0, slash);

    // A program without the LAA flag has no address space above 2 GB: reserving the low half would only starve it.
    {
        HANDLE f = CreateFileW(program.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, 0, nullptr);
        unsigned char head[0x400] = {};
        DWORD got = 0;
        if (f != INVALID_HANDLE_VALUE) {
            ReadFile(f, head, sizeof(head), &got, nullptr);
            CloseHandle(f);
        }
        DWORD pe = 0;
        memcpy(&pe, head + 0x3C, 4);
        if (got < sizeof(head) || pe + 24 > got || (head[pe + 22] & IMAGE_FILE_LARGE_ADDRESS_AWARE) == 0) {
            Line("highaddr: %ls is not LAA (or unreadable) -- refusing", program.c_str());
            return 102;
        }
    }

    STARTUPINFOW si = {};
    si.cb = sizeof(si);
    PROCESS_INFORMATION pi = {};
    std::vector<wchar_t> mutableLine(commandLine.begin(), commandLine.end());
    mutableLine.push_back(0);
    if (!CreateProcessW(program.c_str(), mutableLine.data(), nullptr, nullptr, FALSE, CREATE_SUSPENDED, nullptr,
                        folder.empty() ? nullptr : folder.c_str(), &si, &pi)) {
        Line("highaddr: CreateProcess failed, error %lu", GetLastError());
        return 101;
    }
    Line("highaddr: started %ls suspended, pid %lu", program.c_str(), pi.dwProcessId);
    Report("before reserving", Measure(pi.hProcess));

    // Free regions below 2 GB, lowest first.
    struct Region { ULONGLONG base, size; };
    std::vector<Region> free;
    ULONGLONG p = kGranularity;
    MEMORY_BASIC_INFORMATION m = {};
    while (p < kTwoGb && VirtualQueryEx(pi.hProcess, reinterpret_cast<LPCVOID>(p), &m, sizeof(m)) == sizeof(m)) {
        const ULONGLONG base = ULONGLONG(reinterpret_cast<uintptr_t>(m.BaseAddress));
        ULONGLONG end = base + m.RegionSize;
        if (end <= p) break;
        if (end > kTwoGb) end = kTwoGb;
        if (m.State == MEM_FREE) {
            const ULONGLONG lo = (base + kGranularity - 1) & ~(kGranularity - 1);
            const ULONGLONG hi = end & ~(kGranularity - 1);
            if (hi > lo) free.push_back({lo, hi - lo});
        }
        p = base + m.RegionSize;
    }
    // --keep-low-mb: leave the highest free space below 2 GB alone
    ULONGLONG keep = ULONGLONG(keepLowMb) << 20;
    for (size_t r = free.size(); r-- > 0 && keep > 0;) {
        const ULONGLONG take = free[r].size < keep ? free[r].size : keep;
        free[r].size -= take;   // reserve [base, base + size); the top `take` bytes stay free
        keep -= take;
    }
    ULONGLONG reservedBytes = 0;
    unsigned regions = 0, failed = 0;
    for (const Region &r : free) {
        if (r.size == 0) continue;
        if (VirtualAllocEx(pi.hProcess, reinterpret_cast<LPVOID>(uintptr_t(r.base)), SIZE_T(r.size), MEM_RESERVE, PAGE_NOACCESS)) {
            reservedBytes += r.size;
            ++regions;
        } else {
            ++failed;
        }
    }
    Line("highaddr: reserved %u MB below 2 GB in %u regions (%u refused), kept %u MB free on purpose", unsigned(reservedBytes >> 20),
         regions, failed, keepLowMb);
    Report("after reserving", Measure(pi.hProcess));

    ResumeThread(pi.hThread);
    CloseHandle(pi.hThread);

    ULONGLONG peakHigh = 0;
    unsigned tick = 0;
    for (;;) {
        const DWORD wait = WaitForSingleObject(pi.hProcess, every * 1000);
        if (wait == WAIT_OBJECT_0) break;
        const Usage u = Measure(pi.hProcess);
        const ULONGLONG high = u.committed[1][0] + u.committed[1][1] + u.committed[1][2];
        if (high > peakHigh) peakHigh = high;
        char when[32];
        snprintf(when, sizeof(when), "t+%us", ++tick * every);
        Report(when, u);
    }
    DWORD code = 0;
    GetExitCodeProcess(pi.hProcess, &code);
    Line("highaddr: the program ended, exit code 0x%08lX; peak committed above 2 GB %u MB", code, unsigned(peakHigh >> 20));
    CloseHandle(pi.hProcess);
    if (g_log) fclose(g_log);
    return int(code);
}
