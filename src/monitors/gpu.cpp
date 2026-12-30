#include "gpu.h"
#include "engines.h"

namespace trayloom {
namespace {
struct Target {
    char pci[32];
    LUID id;
};
struct Ranks {
    struct Row {
        DWORD pid;
        double usage;
    };
    Row data[192]{};
    DWORD count = 0;
};
static_assert(sizeof(Ranks) <= 4096);
enum RequestFlag : BYTE { Temperature = 1, Detail = 2, VideoMemory = 4, Rank = 8 };
struct Report {
    double load = missing, temperature = missing, vram = missing, total = missing;
    double watts = missing, mhz = missing, rpm = missing;
};
class Nvidia {
    HMODULE lib = nullptr;
    void* device = nullptr;
    bool initialized = false;
    struct Util {
        unsigned gpu, memory;
    };
    struct Memory {
        Tick total, free, used;
    };
    struct FanSpeedV1 {
        unsigned version, fan, speed;
    };
    template <class... Args> bool call(const char* name, Args... args) {
        const auto fn = reinterpret_cast<int (*)(Args...)>(GetProcAddress(lib, name));
        return fn && fn(args...) == 0;
    }

  public:
    explicit Nvidia(const char* pci) {
        if (!*pci)
            return;
        lib = LoadLibraryExW(L"nvml.dll", nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32);
        if (!lib)
            return;
        initialized = call("nvmlInit_v2");
        if (initialized && !call("nvmlDeviceGetHandleByPciBusId_v2", pci, &device))
            device = nullptr;
    }
    ~Nvidia() {
        if (initialized)
            call("nvmlShutdown");
        if (lib)
            FreeLibrary(lib);
    }
    void read(Report& r, BYTE flags) {
        if (!device)
            return;
        Util util{};
        unsigned value = 0;
        if (call("nvmlDeviceGetUtilizationRates", device, &util) && util.gpu <= 100)
            r.load = util.gpu;
        if ((flags & Temperature) && call("nvmlDeviceGetTemperature", device, 0u, &value) && value > 0 && value < 150)
            r.temperature = value;
        Memory mem{};
        if ((flags & VideoMemory) && call("nvmlDeviceGetMemoryInfo", device, &mem) && mem.total &&
            mem.used <= mem.total) {
            r.vram = double(mem.used);
            r.total = double(mem.total);
        }
        if (flags & Detail) {
            if (call("nvmlDeviceGetPowerUsage", device, &value))
                r.watts = value / 1000.;
            if (call("nvmlDeviceGetClockInfo", device, 0u, &value))
                r.mhz = value;
            // The older nvmlDeviceGetFanSpeed returns a percentage, not RPM.
            FanSpeedV1 fan{sizeof(FanSpeedV1) | (1u << 24), 0, 0};
            if (call("nvmlDeviceGetFanSpeedRPM", device, &fan) && fan.speed < 100000)
                r.rpm = fan.speed;
        }
    }
};
void reset(HANDLE& h) {
    if (h)
        CloseHandle(h);
    h = nullptr;
}
} // namespace

int gpuHost() {
    HANDLE in = GetStdHandle(STD_INPUT_HANDLE), out = GetStdHandle(STD_OUTPUT_HANDLE);
    if (GetFileType(in) != FILE_TYPE_PIPE || GetFileType(out) != FILE_TYPE_PIPE)
        return 1;
    Target target{};
    DWORD n = 0;
    if (!ReadFile(in, &target, sizeof target, &n, nullptr) || n != sizeof target || target.pci[sizeof target.pci - 1])
        return 1;
    Nvidia nvml(target.pci);
    EngineRanking ranking;
    BYTE flags{};
    while (ReadFile(in, &flags, 1, &n, nullptr) && n == 1) {
        if (flags == Rank) {
            Ranks rows;
            for (auto [pid, usage] : ranking.ranking(target.id)) {
                if (rows.count == std::size(rows.data))
                    break;
                rows.data[rows.count++] = {pid, usage};
            }
            if (!WriteFile(out, &rows, sizeof rows, &n, nullptr) || n != sizeof rows)
                break;
            continue;
        }
        Report report{};
        nvml.read(report, flags);
        if (!WriteFile(out, &report, sizeof report, &n, nullptr) || n != sizeof report)
            break;
    }
    return 0;
}

bool GpuHost::start() {
    SECURITY_ATTRIBUTES sa{sizeof(sa), nullptr, TRUE};
    HANDLE in = nullptr, out = nullptr;
    bool ok = false;
    if (CreatePipe(&in, &request, &sa, 0) && CreatePipe(&response, &out, &sa, 0) &&
        SetHandleInformation(request, HANDLE_FLAG_INHERIT, 0) &&
        SetHandleInformation(response, HANDLE_FLAG_INHERIT, 0)) {
        STARTUPINFOEXW si{};
        si.StartupInfo.cb = sizeof(si);
        si.StartupInfo.dwFlags = STARTF_USESTDHANDLES;
        si.StartupInfo.hStdInput = in;
        si.StartupInfo.hStdOutput = out;
        si.StartupInfo.hStdError = out;
        SIZE_T bytes = 0;
        InitializeProcThreadAttributeList(nullptr, 1, 0, &bytes);
        std::vector<BYTE> storage(bytes);
        si.lpAttributeList = reinterpret_cast<LPPROC_THREAD_ATTRIBUTE_LIST>(storage.data());
        if (InitializeProcThreadAttributeList(si.lpAttributeList, 1, 0, &bytes)) {
            HANDLE handles[]{in, out};
            wchar_t exe[32768]{};
            wchar_t args[] = L"TrayLoom.exe --gpu-detail";
            PROCESS_INFORMATION pi{};
            if (UpdateProcThreadAttribute(si.lpAttributeList, 0, PROC_THREAD_ATTRIBUTE_HANDLE_LIST, handles,
                                          sizeof handles, nullptr, nullptr) &&
                GetModuleFileNameW(nullptr, exe, DWORD(std::size(exe))) &&
                CreateProcessW(exe, args, nullptr, nullptr, TRUE, EXTENDED_STARTUPINFO_PRESENT | CREATE_NO_WINDOW,
                               nullptr, nullptr, &si.StartupInfo, &pi)) {
                process = pi.hProcess;
                CloseHandle(pi.hThread);
                ok = true;
            }
            DeleteProcThreadAttributeList(si.lpAttributeList);
        }
    }
    reset(in);
    reset(out);
    // Bind one helper lifetime to one adapter. Subsequent requests only need flags.
    Target dest{};
    dest.id = luid;
    DWORD bytes = 0;
    return ok && !strcpy_s(dest.pci, target.c_str()) && WriteFile(request, &dest, sizeof dest, &bytes, nullptr) &&
           bytes == sizeof dest;
}
void GpuHost::release() {
    reset(request);
    reset(response);
    if (process)
        WaitForSingleObject(process, 500);
    reset(process);
}
void GpuHost::select(const Engines& engines) {
    auto id = engines.luid();
    if (target != engines.nvmlBusId() || id.HighPart != luid.HighPart || id.LowPart != luid.LowPart) {
        release();
        target = engines.nvmlBusId();
        luid = id;
        retry = 0;
    }
}
bool GpuHost::exchange(BYTE flags, void* reply, DWORD length) {
    if (GetTickCount64() < retry)
        return false;
    DWORD bytes = 0;
    if ((process || start()) && WriteFile(request, &flags, 1, &bytes, nullptr)) {
        Tick deadline = GetTickCount64() + 2000;
        while (PeekNamedPipe(response, nullptr, 0, nullptr, &bytes, nullptr)) {
            if (bytes >= length) {
                if (ReadFile(response, reply, length, &bytes, nullptr) && bytes == length)
                    return true;
                break;
            }
            if (GetTickCount64() >= deadline || WaitForSingleObject(process, 10) != WAIT_TIMEOUT)
                break;
        }
    }
    release();
    retry = GetTickCount64() + 30000;
    return false;
}
std::vector<std::pair<DWORD, double>> GpuHost::ranking(const Engines& engines) {
    select(engines);
    Ranks rows;
    std::vector<std::pair<DWORD, double>> result;
    if ((luid.LowPart || luid.HighPart) && exchange(Rank, &rows, sizeof rows) && rows.count <= std::size(rows.data)) {
        for (DWORD i = 0; i < rows.count; ++i)
            result.emplace_back(rows.data[i].pid, rows.data[i].usage);
    }
    return result;
}
void GpuHost::read(Snapshot& s, bool temperature, bool detail, const Engines& engines) {
    select(engines);
    BYTE flags = BYTE((temperature ? Temperature : 0) | (detail ? Detail : 0) | (s.vram < 0 ? VideoMemory : 0));
    Report report{};
    if (target.empty() || !exchange(flags, &report, sizeof report))
        return;
    if (!detail && report.load < 0 && report.temperature < 0 && report.vram < 0) {
        release();
        retry = GetTickCount64() + 30000;
        return;
    }
    if (s.metrics[GPU].value < 0)
        s.metrics[GPU].value = report.load;
    if (temperature && s.gpuTemp < 0)
        s.gpuTemp = report.temperature;
    if (s.vram < 0 && report.vram >= 0) {
        s.vram = report.vram;
        s.vramTotal = report.total;
    }
    if (report.watts >= 0)
        s.watts = report.watts;
    if (report.mhz >= 0)
        s.mhz = report.mhz;
    if (s.gpuFan < 0)
        s.gpuFan = report.rpm;
}
} // namespace trayloom
