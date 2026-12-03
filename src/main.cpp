#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <atomic>
#include <fstream>
#include <iomanip>
#include <iostream>
#include <locale>
#include <sstream>
#include <string>
#include <thread>
#include <vector>

std::string option(int argc, char* argv[], const std::string& key, const std::string& fallback) {
    for (int i = 1; i + 1 < argc; ++i)
        if (argv[i] == key) return argv[i + 1];
    return fallback;
}
std::string errorText(DWORD code) {
    char* message = nullptr;
    DWORD count = FormatMessageA(FORMAT_MESSAGE_ALLOCATE_BUFFER | FORMAT_MESSAGE_FROM_SYSTEM |
        FORMAT_MESSAGE_IGNORE_INSERTS, nullptr, code, 0,
        reinterpret_cast<LPSTR>(&message), 0, nullptr);
    std::string result = count && message ? message : "Unknown error";
    if (message) LocalFree(message);
    return result;
}
std::string num(double value) {
    std::ostringstream stream;
    stream.imbue(std::locale::classic());
    stream << std::fixed << std::setprecision(3) << value;
    return stream.str();
}
void appendCsv(const std::string& path, const std::string& header, const std::string& line) {
    if (path.empty()) return;
    std::ifstream in(path);
    bool exists = in.good() && in.peek() != std::ifstream::traits_type::eof();
    in.close();
    std::ofstream out(path, std::ios::app);
    if (!out) { std::cerr << "Cannot write file " << path << '\n'; return; }
    if (!exists) out << header << '\n';
    out << line << '\n';
}
unsigned long long asNumber(FILETIME ft) {
    ULARGE_INTEGER n;
    n.LowPart = ft.dwLowDateTime;
    n.HighPart = ft.dwHighDateTime;
    return n.QuadPart;
}
struct Counters { unsigned long long idle, kernel, user; };
bool getCounters(Counters& counters) {
    FILETIME idle{}, kernel{}, user{};
    if (!GetSystemTimes(&idle, &kernel, &user)) {
        DWORD code = GetLastError();
        std::cerr << "GetSystemTimes error=" << code << ' ' << errorText(code) << '\n';
        return false;
    }
    counters = {asNumber(idle), asNumber(kernel), asNumber(user)};
    return true;
}
std::string architecture(WORD code) {
    switch (code) {
    case PROCESSOR_ARCHITECTURE_AMD64: return "x64";
    case PROCESSOR_ARCHITECTURE_ARM64: return "ARM64";
    case PROCESSOR_ARCHITECTURE_INTEL: return "x86";
    case PROCESSOR_ARCHITECTURE_ARM: return "ARM";
    default: return "Other (" + std::to_string(code) + ")";
    }
}
int main(int argc, char* argv[]) {
    int interval, samples, load, run, studentId;
    try {
        interval = std::stoi(option(argc, argv, "--interval", "500"));
        samples = std::stoi(option(argc, argv, "--samples", "10"));
        load = std::stoi(option(argc, argv, "--load", "0"));
        run = std::stoi(option(argc, argv, "--run", "1"));
        studentId = std::stoi(option(argc, argv, "--student-id", "0"));
    } catch (...) { std::cerr << "Invalid numeric parameter.\n"; return 1; }
    if (interval < 50 || interval > 10000 || samples < 1 || samples > 10000 ||
        (load != 0 && load != 1) || run < 1 || studentId < 0 || studentId > 999) {
        std::cerr << "Use interval 50..10000, samples 1..10000, load 0/1, student-id 0..999.\n";
        return 1;
    }
    std::string csvPath = option(argc, argv, "--csv", "");
    std::string summaryPath = option(argc, argv, "--summary", "");
    SYSTEM_INFO info{};
    GetNativeSystemInfo(&info);
    std::cout << "[INFO] CPU architecture=" << architecture(info.wProcessorArchitecture)
        << " logical_processors=" << info.dwNumberOfProcessors
        << " page_size=" << info.dwPageSize << " bytes\n";
    std::cout << "[INFO] interval=" << interval << " ms samples=" << samples
              << " load=" << (load ? "ON" : "OFF") << '\n';

    LARGE_INTEGER frequency{}, start{}, stop{};
    if (!QueryPerformanceFrequency(&frequency) || !QueryPerformanceCounter(&start)) {
        DWORD code = GetLastError();
        std::cerr << "QueryPerformanceCounter error=" << code << ' ' << errorText(code) << '\n';
        return 1;
    }
    Counters before{};
    if (!getCounters(before)) return 1;
    std::atomic<bool> busy(true);
    std::thread worker;
    if (load) {
        worker = std::thread([&busy]() {
            volatile unsigned long long value = 1;
            while (busy.load(std::memory_order_relaxed))
                value = value * 1664525ULL + 1013904223ULL;
        });
    }
    int completed = 0;
    double sumUsage = 0, sumInterval = 0;
    for (int i = 1; i <= samples; ++i) {
        LARGE_INTEGER tickBegin{}, tickEnd{};
        QueryPerformanceCounter(&tickBegin);
        Sleep(static_cast<DWORD>(interval));
        Counters after{};
        if (!getCounters(after)) break;
        QueryPerformanceCounter(&tickEnd);
        unsigned long long idle = after.idle - before.idle;
        unsigned long long kernel = after.kernel - before.kernel;
        unsigned long long user = after.user - before.user;
        unsigned long long total = kernel + user;
        double cpu = total ? 100.0 * static_cast<double>(total - idle) / total : 0;
        if (cpu < 0) cpu = 0;
        if (cpu > 100) cpu = 100;
        double observedMs = 1000.0 * (tickEnd.QuadPart - tickBegin.QuadPart) / frequency.QuadPart;
        std::cout << "[MEASURE] sample=" << i << " cpu=" << num(cpu)
            << "% idle_ticks=" << idle << " kernel_ticks=" << kernel
            << " user_ticks=" << user << " observed_ms=" << num(observedMs) << '\n';
        appendCsv(csvPath,
            "run,student_id,interval_ms,samples,load,sample,cpu_percent,idle_ticks,kernel_ticks,user_ticks,observed_ms",
            std::to_string(run) + "," + std::to_string(studentId) + "," +
            std::to_string(interval) + "," + std::to_string(samples) + "," +
            std::to_string(load) + "," + std::to_string(i) + "," + num(cpu) + "," +
            std::to_string(idle) + "," + std::to_string(kernel) + "," +
            std::to_string(user) + "," + num(observedMs));
        before = after;
        sumUsage += cpu;
        sumInterval += observedMs;
        ++completed;
    }
    busy = false;
    if (worker.joinable()) worker.join();
    QueryPerformanceCounter(&stop);
    if (completed != samples) { std::cerr << "Measurement was interrupted.\n"; return 2; }
    double durationMs = 1000.0 * (stop.QuadPart - start.QuadPart) / frequency.QuadPart;
    std::cout << "[RESULT] average_cpu=" << num(sumUsage / completed)
        << "% average_observed_interval_ms=" << num(sumInterval / completed)
        << " total_ms=" << num(durationMs) << '\n';
    appendCsv(summaryPath,
        "run,student_id,interval_ms,samples,load,avg_cpu_percent,avg_observed_ms,total_ms",
        std::to_string(run) + "," + std::to_string(studentId) + "," +
        std::to_string(interval) + "," + std::to_string(samples) + "," +
        std::to_string(load) + "," + num(sumUsage / completed) + "," +
        num(sumInterval / completed) + "," + num(durationMs));
    return 0;
}
