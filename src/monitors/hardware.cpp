#include "hardware.h"
#include <trayloom/format.h>
#include <winioctl.h>
#include <setupapi.h>
#include <initguid.h>
#include <poclass.h>
#include <wbemidl.h>
#include <psapi.h>
#include <wrl/client.h>

namespace trayloom {
using Microsoft::WRL::ComPtr;
namespace {
class Wmi {
    ComPtr<IWbemServices> service;

  public:
    bool connect(const wchar_t* ns) {
        service.Reset();
        ComPtr<IWbemLocator> locator;
        if (FAILED(CoCreateInstance(CLSID_WbemLocator, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&locator))))
            return false;
        auto path = SysAllocString(ns);
        HRESULT hr = locator->ConnectServer(path, nullptr, nullptr, nullptr, WBEM_FLAG_CONNECT_USE_MAX_WAIT, nullptr,
                                            nullptr, &service);
        SysFreeString(path);
        return SUCCEEDED(hr) &&
               SUCCEEDED(CoSetProxyBlanket(service.Get(), RPC_C_AUTHN_WINNT, RPC_C_AUTHZ_NONE, nullptr,
                                           RPC_C_AUTHN_LEVEL_CALL, RPC_C_IMP_LEVEL_IMPERSONATE, nullptr, EOAC_NONE));
    }
    template <class F> HRESULT query(const wchar_t* sql, F visit) {
        if (!service)
            return E_FAIL;
        ComPtr<IEnumWbemClassObject> rows;
        auto lang = SysAllocString(L"WQL"), statement = SysAllocString(sql);
        auto hr =
            service->ExecQuery(lang, statement, WBEM_FLAG_FORWARD_ONLY | WBEM_FLAG_RETURN_IMMEDIATELY, nullptr, &rows);
        SysFreeString(lang);
        SysFreeString(statement);
        if (!rows)
            return hr;
        for (;;) {
            ComPtr<IWbemClassObject> row;
            ULONG n = 0;
            hr = rows->Next(600, 1, &row, &n);
            if (hr != S_OK || !n)
                return hr;
            visit(row.Get());
        }
    }
    static double number(IWbemClassObject* row, const wchar_t* key) {
        VARIANT v{};
        double result = missing;
        if (SUCCEEDED(row->Get(key, 0, &v, nullptr, nullptr)) && v.vt != VT_NULL && v.vt != VT_EMPTY &&
            SUCCEEDED(VariantChangeType(&v, &v, 0, VT_R8)))
            result = v.dblVal;
        VariantClear(&v);
        return result;
    }
    static wstring text(IWbemClassObject* row, const wchar_t* key) {
        VARIANT v{};
        wstring result;
        if (SUCCEEDED(row->Get(key, 0, &v, nullptr, nullptr)) && v.vt == VT_BSTR && v.bstrVal)
            result = v.bstrVal;
        VariantClear(&v);
        return result;
    }
    HRESULT readMethod(const wchar_t* cls, const wchar_t* method, const wchar_t* parameter, BYTE id,
                       const wchar_t* output, double& value) {
        wstring path, sql = wstring(L"SELECT * FROM ") + cls;
        auto hr = query(sql.c_str(), [&](auto r) {
            if (path.empty())
                path = text(r, L"__RELPATH");
        });
        if (path.empty())
            return FAILED(hr) ? hr : E_FAIL;
        ComPtr<IWbemClassObject> type, def, args, result;
        if (parameter) {
            auto name = SysAllocString(cls);
            hr = service->GetObject(name, 0, nullptr, &type, nullptr);
            SysFreeString(name);
            if (FAILED(hr) || !type || FAILED(type->GetMethod(method, 0, &def, nullptr)) || !def ||
                FAILED(def->SpawnInstance(0, &args)))
                return E_FAIL;
            VARIANT v{};
            v.vt = VT_UI1;
            v.bVal = id;
            if (FAILED(args->Put(parameter, 0, &v, 0)))
                return E_FAIL;
        }
        auto instance = SysAllocString(path.c_str()), action = SysAllocString(method);
        hr = service->ExecMethod(instance, action, 0, nullptr, args.Get(), &result, nullptr);
        SysFreeString(instance);
        SysFreeString(action);
        if (SUCCEEDED(hr) && result && number(result.Get(), L"ReturnValue") <= 0)
            value = number(result.Get(), output);
        return hr;
    }
};

bool readBattery(HANDLE h, Pack& p) {
    BATTERY_QUERY_INFORMATION q{};
    ULONG timeout = 0;
    DWORD n = 0;
    if (!DeviceIoControl(h, IOCTL_BATTERY_QUERY_TAG, &timeout, sizeof timeout, &q.BatteryTag, sizeof q.BatteryTag, &n,
                         nullptr) ||
        !q.BatteryTag)
        return false;
    auto info = [&](BATTERY_QUERY_INFORMATION_LEVEL level, auto& out) {
        q.InformationLevel = level;
        return DeviceIoControl(h, IOCTL_BATTERY_QUERY_INFORMATION, &q, sizeof q, &out, sizeof out, &n, nullptr);
    };
    BATTERY_INFORMATION b{};
    if (!info(BatteryInformation, b) || !(b.Capabilities & BATTERY_SYSTEM_BATTERY))
        return false;
    bool absolute = !(b.Capabilities & BATTERY_CAPACITY_RELATIVE);
    if (absolute && b.DesignedCapacity && b.DesignedCapacity != BATTERY_UNKNOWN_CAPACITY)
        p.design = b.DesignedCapacity;
    if (absolute && b.FullChargedCapacity && b.FullChargedCapacity != BATTERY_UNKNOWN_CAPACITY)
        p.full = b.FullChargedCapacity;
    if (b.CycleCount && b.CycleCount < 100000)
        p.cycles = b.CycleCount;
    wchar_t name[128]{};
    if (info(BatteryDeviceName, name))
        p.name.assign(name, wcsnlen_s(name, 128));
    ULONG temp = 0;
    if (info(BatteryTemperature, temp) && temp >= 2732 && temp < 3732)
        p.temp = temp * .1 - 273.15;
    BATTERY_WAIT_STATUS wait{};
    wait.BatteryTag = q.BatteryTag;
    BATTERY_STATUS status{};
    if (DeviceIoControl(h, IOCTL_BATTERY_QUERY_STATUS, &wait, sizeof wait, &status, sizeof status, &n, nullptr)) {
        if (absolute && status.Capacity != BATTERY_UNKNOWN_CAPACITY)
            p.charge = status.Capacity;
        if (status.Voltage && status.Voltage != BATTERY_UNKNOWN_VOLTAGE)
            p.volts = status.Voltage * .001;
        if (absolute && ULONG(status.Rate) != BATTERY_UNKNOWN_RATE)
            p.watts = std::abs(status.Rate * .001);
        p.charging = (status.PowerState & BATTERY_CHARGING) != 0;
        p.discharging = (status.PowerState & BATTERY_DISCHARGING) != 0;
    }
    return true;
}
} // namespace
Pack readPack() {
    Pack p;
    auto set = SetupDiGetClassDevsW(&GUID_DEVICE_BATTERY, nullptr, nullptr, DIGCF_PRESENT | DIGCF_DEVICEINTERFACE);
    bool found = false;
    if (set != INVALID_HANDLE_VALUE) {
        SP_DEVICE_INTERFACE_DATA data{};
        data.cbSize = sizeof data;
        for (DWORD i = 0; !found && SetupDiEnumDeviceInterfaces(set, nullptr, &GUID_DEVICE_BATTERY, i, &data); ++i) {
            DWORD size = 0;
            SetupDiGetDeviceInterfaceDetailW(set, &data, nullptr, 0, &size, nullptr);
            if (size < sizeof(SP_DEVICE_INTERFACE_DETAIL_DATA_W))
                continue;
            std::vector<BYTE> buf(size);
            auto detail = reinterpret_cast<PSP_DEVICE_INTERFACE_DETAIL_DATA_W>(buf.data());
            detail->cbSize = sizeof(*detail);
            if (!SetupDiGetDeviceInterfaceDetailW(set, &data, detail, size, nullptr, nullptr))
                continue;
            auto h = CreateFileW(detail->DevicePath, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr,
                                 OPEN_EXISTING, 0, nullptr);
            if (h == INVALID_HANDLE_VALUE)
                continue;
            found = readBattery(h, p);
            CloseHandle(h);
        }
        SetupDiDestroyDeviceInfoList(set);
    }
    Wmi w;
    if ((!found || p.cycles < 0 || p.volts < 0) && w.connect(L"ROOT\\WMI")) {
        if (p.cycles < 0)
            w.query(L"SELECT CycleCount FROM BatteryCycleCount WHERE Active=TRUE", [&](auto r) {
                double n = Wmi::number(r, L"CycleCount");
                if (n > 0 && n < 100000)
                    p.cycles = n;
            });
        if (p.volts < 0)
            w.query(L"SELECT * FROM BatteryStatus WHERE Active=TRUE", [&](auto r) {
                double v = Wmi::number(r, L"Voltage");
                if (v > 0 && v < 100000)
                    p.volts = v * .001;
            });
        if (!found) {
            w.query(L"SELECT * FROM BatteryStaticData WHERE Active=TRUE", [&](auto r) {
                double caps = Wmi::number(r, L"Capabilities");
                if (caps == missing || (ULONG(LONGLONG(caps)) & BATTERY_CAPACITY_RELATIVE))
                    return;
                p.name = Wmi::text(r, L"DeviceName");
                p.design = Wmi::number(r, L"DesignedCapacity");
                if (p.design <= 0 || p.design > 1e7)
                    p.design = missing;
            });
            if (p.design > 0) {
                w.query(L"SELECT * FROM BatteryFullChargedCapacity WHERE Active=TRUE",
                        [&](auto r) { p.full = Wmi::number(r, L"FullChargedCapacity"); });
                w.query(L"SELECT * FROM BatteryStatus WHERE Active=TRUE", [&](auto r) {
                    p.charge = Wmi::number(r, L"RemainingCapacity");
                    double in = Wmi::number(r, L"ChargeRate"), out = Wmi::number(r, L"DischargeRate");
                    p.charging = in > 0 && in < 1e6;
                    p.discharging = out > 0 && out < 1e6;
                    if (p.charging || p.discharging || (in == 0 && out == 0))
                        p.watts = (p.charging ? in : out) * .001;
                });
            }
        }
    }
    return p;
}

Thermal readThermal(SensorMode mode, Tick now) {
    const bool detail = mode == SensorMode::Detail;
    const bool fans = detail || mode == SensorMode::Fans;
    const bool gpu = mode != SensorMode::CpuOnly;
    struct Cache {
        Tick retry = 0;
        bool denied = false;
    };
    static thread_local Cache cache;
    static thread_local SensorMode attempted = SensorMode::CpuOnly;
    Thermal t;
    if (now < cache.retry && mode <= attempted) {
        t.status = cache.denied ? Caption{L"联想接口无权限", L"Lenovo: access denied"}
                                : Caption{L"无可用硬件源", L"No sensor source"};
        return t;
    }
    attempted = mode;
    cache.retry = 0;
    Wmi w;
    bool monitor = false;
    for (auto ns : {L"ROOT\\LibreHardwareMonitor", L"ROOT\\OpenHardwareMonitor"})
        if (w.connect(ns)) {
            monitor = true;
            const auto query = detail ? L"SELECT * FROM Sensor WHERE SensorType='Temperature' OR SensorType='Power' "
                                        L"OR SensorType='Fan' OR SensorType='Voltage' OR SensorType='Current'"
                               : fans ? L"SELECT * FROM Sensor WHERE SensorType='Temperature' OR SensorType='Fan'"
                                      : L"SELECT * FROM Sensor WHERE SensorType='Temperature'";
            w.query(query, [&](auto r) {
                auto type = Wmi::text(r, L"SensorType"), parent = Wmi::text(r, L"Parent");
                auto v = Wmi::number(r, L"Value");
                if (v < 0 || !std::isfinite(v) || parent.starts_with(L"/battery"))
                    return;
                if (type == L"Temperature") {
                    if (v <= 0 || v >= 150)
                        return;
                    for (auto prefix : {L"/amdcpu/", L"/intelcpu/", L"/genericcpu/"})
                        if (!_wcsnicmp(parent.c_str(), prefix, wcslen(prefix)))
                            t.cpu = std::max(t.cpu, v);
                    if (parent.starts_with(L"/gpu"))
                        t.gpu = std::max(t.gpu, v);
                    return;
                }
                if (type == L"Fan") {
                    if (v >= 100000)
                        return;
                    if (!parent.starts_with(L"/gpu")) {
                        if (t.fan0 < 0) {
                            t.fan0 = v;
                            return;
                        }
                        if (t.fan1 < 0) {
                            t.fan1 = v;
                            return;
                        }
                    }
                }
                if (detail) {
                    auto name = Wmi::text(r, L"Name");
                    if (name.find_first_not_of(L" \t\r\n") == wstring::npos || !_wcsnicmp(name.c_str(), L"Battery", 7))
                        return;
                    auto unit = type == L"Power"     ? L" W"
                                : type == L"Voltage" ? L" V"
                                : type == L"Current" ? L" A"
                                : type == L"Fan"     ? L" RPM"
                                                     : L"";
                    if (*unit)
                        t.extra.emplace_back(std::move(name), num(v, type == L"Fan" ? 0 : 2, unit));
                }
            });
            if (t.cpu > 0)
                t.source = Caption{L"硬件监控 WMI", L"Hardware monitor"};
            break;
        }
    if ((t.cpu < 0 || (gpu && t.gpu < 0) || (fans && (t.fan0 < 0 || t.fan1 < 0))) && !cache.denied &&
        w.connect(L"ROOT\\WMI")) {
        auto check = [&](HRESULT hr) {
            if (hr == E_ACCESSDENIED || hr == HRESULT(WBEM_E_ACCESS_DENIED))
                cache.denied = true;
        };
        if (t.cpu < 0) {
            check(w.readMethod(L"LENOVO_GAMEZONE_DATA", L"GetCPUTemp", nullptr, 0, L"Data", t.cpu));
            if (t.cpu > 0 && t.cpu < 150)
                t.source = Caption{L"联想固件", L"Lenovo firmware"};
            else
                t.cpu = missing;
        }
        if (t.cpu < 0 || gpu) {
            auto read = [&](bool fan, BYTE id, double& v) {
                check(w.readMethod(
                    L"LENOVO_FAN_METHOD", fan ? L"Fan_GetCurrentFanSpeed" : L"Fan_GetCurrentSensorTemperature",
                    fan ? L"FanID" : L"SensorID", id, fan ? L"CurrentFanSpeed" : L"CurrentSensorTemperature", v));
                if (!std::isfinite(v) || v <= 0 || v >= (fan ? 20000 : 150))
                    v = missing;
            };
            if (t.cpu < 0) {
                read(false, 3, t.cpu);
                if (t.cpu > 0)
                    t.source = Caption{L"联想探头 3（候选）", L"Lenovo #3 (unverified)"};
            }
            if (gpu && t.gpu < 0)
                read(false, 4, t.gpu);
            if (fans) {
                if (t.fan0 < 0)
                    read(true, 0, t.fan0);
                if (t.fan1 < 0)
                    read(true, 1, t.fan1);
            }
        }
    }
    t.status = cache.denied       ? Caption{L"联想接口无权限", L"Lenovo: access denied"}
               : t.source.empty() ? Caption{L"无 CPU 温度读数", L"No CPU temperature"}
                                  : t.source;
    if (!monitor && t.cpu < 0 && t.gpu < 0 && t.fan0 < 0 && t.fan1 < 0)
        cache.retry = now + 60000;
    return t;
}
double packagePower() {
    static thread_local double energy = missing, time = missing;
    double watts = missing;
    Wmi w;
    if (w.connect(L"ROOT\\CIMV2")) {
        w.query(
            L"SELECT Energy, Time FROM Win32_PerfRawData_PowerMeterCounter_EnergyMeter WHERE Name='RAPL_Package0_PKG'",
            [&](auto r) {
                double e = Wmi::number(r, L"Energy"), t = Wmi::number(r, L"Time");
                // Windows Energy Meter returns picowatt-hours and milliseconds; counter resets break the interval.
                if (energy >= 0 && time >= 0 && e > energy && t > time && t - time <= 120000) {
                    double v = (e - energy) * 3.6e-6 / (t - time);
                    if (v > 0 && v < 2000)
                        watts = v;
                }
                energy = e;
                time = t;
            });
    }
    return watts;
}
void memoryDetails(Snapshot& s) {
    s.pagefile = s.pageLimit = missing;
    EnumPageFilesW(
        [](void* ctx, PENUM_PAGE_FILE_INFORMATION f, LPCWSTR) -> BOOL {
            auto& frame = *static_cast<Snapshot*>(ctx);
            SYSTEM_INFO sys{};
            GetSystemInfo(&sys);
            frame.pagefile = std::max(0., frame.pagefile) + double(f->TotalInUse) * sys.dwPageSize;
            frame.pageLimit = std::max(0., frame.pageLimit) + double(f->TotalSize) * sys.dwPageSize;
            return TRUE;
        },
        &s);
}
} // namespace trayloom
