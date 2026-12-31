#include "devices.h"
#include <algorithm>
#include <devquery.h>
#include <pdh.h>
#include <wbemidl.h>
#include <winioctl.h>
#include <wrl/client.h>
#include <initguid.h>
#include <devpkey.h>

namespace trayloom {
namespace {
using Microsoft::WRL::ComPtr;
using std::vector;
using std::wstring;
using Row = ComPtr<IWbemClassObject>;

bool denied(HRESULT hr) {
    return hr == E_ACCESSDENIED || hr == HRESULT(WBEM_E_ACCESS_DENIED) || hr == HRESULT(WBEM_E_PRIVILEGE_NOT_HELD) ||
           hr == HRESULT_FROM_WIN32(ERROR_PRIVILEGE_NOT_HELD);
}

struct Storage {
    ComPtr<IWbemServices> service;
    bool accessDenied = false;

    HRESULT connect() {
        ComPtr<IWbemLocator> locator;
        HRESULT hr = CoCreateInstance(CLSID_WbemLocator, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&locator));
        if (FAILED(hr))
            return hr;
        auto path = SysAllocString(L"ROOT\\Microsoft\\Windows\\Storage");
        hr = locator->ConnectServer(path, nullptr, nullptr, nullptr, WBEM_FLAG_CONNECT_USE_MAX_WAIT, nullptr, nullptr,
                                    &service);
        SysFreeString(path);
        if (FAILED(hr))
            return hr;
        return CoSetProxyBlanket(service.Get(), RPC_C_AUTHN_WINNT, RPC_C_AUTHZ_NONE, nullptr, RPC_C_AUTHN_LEVEL_CALL,
                                 RPC_C_IMP_LEVEL_IMPERSONATE, nullptr, EOAC_NONE);
    }

    vector<Row> query(const wstring& sql) {
        vector<Row> result;
        ComPtr<IEnumWbemClassObject> rows;
        auto lang = SysAllocString(L"WQL"), statement = SysAllocString(sql.c_str());
        HRESULT hr = service->ExecQuery(
            lang, statement, WBEM_FLAG_FORWARD_ONLY | WBEM_FLAG_RETURN_IMMEDIATELY | WBEM_FLAG_ENSURE_LOCATABLE,
            nullptr, &rows);
        SysFreeString(lang);
        SysFreeString(statement);
        while (SUCCEEDED(hr) && rows) {
            Row row;
            ULONG n = 0;
            hr = rows->Next(1000, 1, &row, &n);
            if (hr != S_OK || !n)
                break;
            result.push_back(std::move(row));
        }
        if (denied(hr))
            accessDenied = true;
        return result;
    }
};

wstring text(const Row& row, const wchar_t* key) {
    VARIANT v{};
    wstring s;
    if (SUCCEEDED(row->Get(key, 0, &v, nullptr, nullptr)) && v.vt == VT_BSTR && v.bstrVal)
        s = v.bstrVal;
    VariantClear(&v);
    return s;
}

int number(const Row& row, const wchar_t* key) {
    VARIANT v{};
    int n = -1;
    if (SUCCEEDED(row->Get(key, 0, &v, nullptr, nullptr)) && v.vt != VT_NULL && v.vt != VT_EMPTY &&
        SUCCEEDED(VariantChangeType(&v, &v, 0, VT_I4)))
        n = v.lVal;
    VariantClear(&v);
    return n;
}

// A volume can have several extents on the same disk or span multiple disks.
vector<int> diskNumbers(const wstring& drive, bool& accessDenied) {
    vector<int> numbers;
    HANDLE h = CreateFileW((L"\\\\.\\" + drive).c_str(), 0, FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr, OPEN_EXISTING,
                           0, nullptr);
    if (h == INVALID_HANDLE_VALUE) {
        accessDenied = GetLastError() == ERROR_ACCESS_DENIED;
        return numbers;
    }
    alignas(VOLUME_DISK_EXTENTS) BYTE buf[4096];
    DWORD bytes = 0;
    BOOL ok = DeviceIoControl(h, IOCTL_VOLUME_GET_VOLUME_DISK_EXTENTS, nullptr, 0, buf, sizeof buf, &bytes, nullptr);
    if (!ok)
        accessDenied = GetLastError() == ERROR_ACCESS_DENIED;
    CloseHandle(h);
    if (!ok || bytes < sizeof(VOLUME_DISK_EXTENTS))
        return numbers;
    auto extents = reinterpret_cast<const VOLUME_DISK_EXTENTS*>(buf);
    if (extents->NumberOfDiskExtents > (bytes - offsetof(VOLUME_DISK_EXTENTS, Extents)) / sizeof(DISK_EXTENT))
        return numbers;
    for (DWORD i = 0; i < extents->NumberOfDiskExtents; ++i) {
        int n = int(extents->Extents[i].DiskNumber);
        if (std::find(numbers.begin(), numbers.end(), n) == numbers.end())
            numbers.push_back(n);
    }
    return numbers;
}

// Disk numbers refer to MSFT_Disk, not necessarily to MSFT_PhysicalDisk.DeviceId.
// Join on unique ID when available; Storage Spaces exposes its members via associations.
vector<Row> physicalDisks(Storage& storage, const vector<int>& numbers, bool& partial) {
    vector<Row> result;
    auto disks = storage.query(L"SELECT * FROM MSFT_Disk");
    auto physical = storage.query(L"SELECT * FROM MSFT_PhysicalDisk");
    for (int n : numbers) {
        auto it = std::find_if(disks.begin(), disks.end(), [n](auto& d) { return number(d, L"Number") == n; });
        if (it == disks.end()) {
            partial = true;
            continue;
        }
        int bus = number(*it, L"BusType");
        if (bus == BusTypeSpaces) {
            auto virtuals = storage.query(L"ASSOCIATORS OF {" + text(*it, L"__RELPATH") +
                                          L"} WHERE AssocClass=MSFT_VirtualDiskToDisk");
            if (virtuals.empty())
                partial = true;
            for (auto& v : virtuals) {
                auto members = storage.query(L"ASSOCIATORS OF {" + text(v, L"__RELPATH") +
                                             L"} WHERE AssocClass=MSFT_VirtualDiskToPhysicalDisk");
                if (members.empty())
                    partial = true;
                result.insert(result.end(), members.begin(), members.end());
            }
            continue;
        }
        auto id = text(*it, L"UniqueId");
        auto match = std::find_if(physical.begin(), physical.end(), [&](auto& p) {
            auto key = text(p, L"UniqueId");
            if (!id.empty() && !key.empty())
                return !_wcsicmp(id.c_str(), key.c_str());
            return bus == number(p, L"BusType") && number(p, L"DeviceId") == n;
        });
        if (match != physical.end())
            result.push_back(*match);
        else
            partial = true;
    }
    return result;
}

void describe(DiskData& d) {
    Storage storage;
    auto numbers = diskNumbers(d.drive, storage.accessDenied);
    bool partial = false;
    vector<Row> disks;
    if (!numbers.empty()) {
        HRESULT hr = storage.connect();
        if (SUCCEEDED(hr))
            disks = physicalDisks(storage, numbers, partial);
        else
            storage.accessDenied = denied(hr);
    }
    if (disks.empty()) {
        d.health = d.reliability =
            storage.accessDenied ? Caption{L"权限不足", L"Denied"} : Caption{L"暂无数据", L"No data"};
        return;
    }
    bool healthDenied = storage.accessDenied;
    storage.accessDenied = false;
    int worst = -1;
    vector<Row> fallback;
    bool queried = false;
    for (auto& disk : disks) {
        auto model = text(disk, L"Model");
        if (model.empty())
            model = text(disk, L"FriendlyName");
        if (!model.empty()) {
            if (!d.model.empty())
                d.model += L" + ";
            d.model += model;
        }
        int health = number(disk, L"HealthStatus");
        if (health >= 0 && health <= 2)
            worst = std::max(worst, health);
        else
            partial = true;
        auto counters = storage.query(L"ASSOCIATORS OF {" + text(disk, L"__RELPATH") +
                                      L"} WHERE AssocClass=MSFT_PhysicalDiskToStorageReliabilityCounter");
        // Some providers return an empty association even on access denied. The
        // counter class reports the actual error and can also expose unlinked rows.
        if (counters.empty() && !storage.accessDenied) {
            if (!queried) {
                fallback = storage.query(L"SELECT DeviceId, Temperature, Wear FROM MSFT_StorageReliabilityCounter");
                queried = true;
            }
            auto id = text(disk, L"DeviceId");
            if (!id.empty())
                for (auto& row : fallback)
                    if (id == text(row, L"DeviceId"))
                        counters.push_back(row);
        }
        for (auto& row : counters) {
            int temp = number(row, L"Temperature"), wear = number(row, L"Wear");
            if (temp > 0 && temp < 200)
                d.temperature = std::max(d.temperature, double(temp));
            if (wear >= 0 && wear <= 100)
                d.wear = std::max(d.wear, double(wear));
        }
    }
    d.health = worst == 2   ? Caption{L"不健康", L"Unhealthy"}
               : worst == 1 ? Caption{L"警告", L"Warning"}
               : worst == 0 ? Caption{L"健康", L"Healthy"}
                            : Caption{L"未知", L"Unknown"};
    if (partial && worst >= 0)
        d.partial = healthDenied ? Caption{L"（部分无权限）", L" (partial)"} : Caption{L"（部分未知）", L" (partial)"};
    if (storage.accessDenied)
        d.reliability = Caption{L"权限不足", L"Denied"};
    else if (d.temperature < 0 && d.wear < 0)
        d.reliability = Caption{L"暂无数据", L"No data"};
    else
        d.reliability = disks.size() > 1 ? Caption{L"已报告的最高值", L"Max reported"} : Caption{L"可用", L"Available"};
}

void counter(PDH_HCOUNTER handle, double& rate, double& total) {
    PDH_RAW_COUNTER raw{};
    if (!PdhGetRawCounterValue(handle, nullptr, &raw) && raw.CStatus <= 1 && raw.FirstValue >= 0)
        total = double(raw.FirstValue);
    PDH_FMT_COUNTERVALUE value{};
    if (!PdhGetFormattedCounterValue(handle, PDH_FMT_DOUBLE, nullptr, &value) && value.CStatus <= 1 &&
        value.doubleValue >= 0)
        rate = value.doubleValue;
}

bool localDrive(const wchar_t* root) {
    auto type = GetDriveTypeW(root);
    return type == DRIVE_FIXED || type == DRIVE_REMOVABLE;
}
} // namespace

struct DiskProbe::State {
    PDH_HQUERY query{};
    PDH_HCOUNTER reads{}, writes{};
    int selected = -1;
    ULONGLONG retry = 0, refresh = 0, listRefresh = 0;
    DWORD mask = 0;
    vector<int> volumes;
    DiskData details;
    ~State() { reset(); }
    void reset() {
        if (query)
            PdhCloseQuery(query);
        query = nullptr;
        retry = 0;
    }
    bool open(const wstring& drive) {
        wstring path = selected ? L"\\LogicalDisk(" + drive + L")\\Disk " : L"\\PhysicalDisk(_Total)\\Disk ";
        return !PdhOpenQueryW(nullptr, 0, &query) &&
               !PdhAddEnglishCounterW(query, (path + L"Read Bytes/sec").c_str(), 0, &reads) &&
               !PdhAddEnglishCounterW(query, (path + L"Write Bytes/sec").c_str(), 0, &writes);
    }
    void sample(DiskData& d, ULONGLONG now) {
        if (now < retry)
            return;
        if ((!query && !open(d.drive)) || PdhCollectQueryData(query)) {
            reset();
            retry = now + 30000;
            return;
        }
        counter(reads, d.read, d.readTotal);
        counter(writes, d.write, d.writeTotal);
    }
};

DiskProbe::DiskProbe() = default;
DiskProbe::~DiskProbe() = default;
void DiskProbe::close() {
    state.reset();
}

DiskData DiskProbe::read(int volume, bool detail, unsigned long long now) {
    if (!state)
        state = std::make_unique<State>();
    auto& s = *state;
    if (s.selected != volume) {
        s.reset();
        s.selected = volume;
    }
    DWORD mask = GetLogicalDrives();
    if (mask != s.mask || now >= s.listRefresh) {
        s.volumes.clear();
        wchar_t path[] = L"A:\\";
        for (int i = 0; i < 26; ++i) {
            path[0] = wchar_t(L'A' + i);
            if ((mask & (1u << i)) && localDrive(path))
                s.volumes.push_back(i + 1);
        }
        s.mask = mask;
        s.listRefresh = now + 30000;
    }
    DiskData d;
    wchar_t root[] = L"?:\\";
    if (!volume) {
        wchar_t dir[MAX_PATH]{};
        if (GetWindowsDirectoryW(dir, MAX_PATH) && dir[1] == L':')
            root[0] = dir[0];
    } else if (volume >= 1 && volume <= 26)
        root[0] = wchar_t(L'A' + volume - 1);
    bool local = root[0] != L'?' && localDrive(root);
    if (!local) {
        s.details = {};
        if (volume)
            s.reset();
    } else {
        d.drive.assign(root, 2);
        if (detail) {
            if (s.details.drive != d.drive || now >= s.refresh) {
                s.details = d;
                describe(s.details);
                s.refresh = now + 30000;
            }
            d = s.details;
        }
        ULARGE_INTEGER total{}, available{};
        if (GetDiskFreeSpaceExW(root, &available, &total, nullptr) && total.QuadPart >= available.QuadPart) {
            d.total = double(total.QuadPart);
            d.used = double(total.QuadPart - available.QuadPart);
        }
    }
    d.volumes = s.volumes;
    if (!volume || local)
        s.sample(d, now);
    return d;
}

namespace {
// Windows' Bluetooth battery property can be on a profile child instead of
// the Bluetooth parent. System.Devices.BatteryLife is another percentage key.
constexpr DEVPROPKEY btBattery{{0x104ea319, 0x6ee2, 0x4701, {0xbd, 0x47, 0x8d, 0xdb, 0xf4, 0x25, 0xbb, 0xe5}}, 2};
constexpr DEVPROPKEY batteryLife{{0x49cd1f76, 0x5626, 0x4b17, {0xa4, 0xe8, 0x18, 0xb4, 0xaa, 0x1a, 0x22, 0x13}}, 10};

struct Objects {
    ULONG count = 0;
    const DEV_OBJECT* data = nullptr;
    ~Objects() {
        if (data)
            DevFreeObjects(count, data);
    }
};

const DEVPROPERTY* property(const DEV_OBJECT& obj, const DEVPROPKEY& key) {
    return DevFindProperty(&key, DEVPROP_STORE_SYSTEM, nullptr, obj.cPropertyCount, obj.pProperties);
}

wstring deviceName(const DEV_OBJECT& obj, const DEVPROPKEY& key) {
    auto p = property(obj, key);
    if (!p || p->Type != DEVPROP_TYPE_STRING || !p->BufferSize)
        return {};
    auto s = static_cast<const wchar_t*>(p->Buffer);
    return wstring(s, wcsnlen(s, p->BufferSize / sizeof(wchar_t)));
}

double battery(const DEV_OBJECT& obj) {
    for (auto& key : {btBattery, batteryLife}) {
        auto p = property(obj, key);
        if (!p)
            continue;
        unsigned level = 255;
        if (p->Type == DEVPROP_TYPE_BYTE && p->BufferSize == 1)
            level = *static_cast<BYTE*>(p->Buffer);
        if (p->Type == DEVPROP_TYPE_UINT32 && p->BufferSize == 4)
            level = *static_cast<DWORD*>(p->Buffer);
        if (level <= 100)
            return level;
    }
    return -1;
}
} // namespace

vector<BluetoothDevice> bluetoothDevices() {
    // Query local PnP containers only. No radio discovery, endpoint activation or GATT reads.
    vector<BluetoothDevice> devices;
    wchar_t method[] = L"Bluetooth"; // Bluetooth and Bluetooth Low Energy
    DEVPROP_BOOLEAN connected = DEVPROP_TRUE;
    DEVPROP_FILTER_EXPRESSION filter[] = {
        {DEVPROP_OPERATOR_AND_OPEN},
        {DEVPROP_OPERATOR_LIST_ELEMENT_BEGINS_WITH_IGNORE_CASE,
         {{DEVPKEY_DeviceContainer_DiscoveryMethod}, DEVPROP_TYPE_STRING, sizeof method, method}},
        {DEVPROP_OPERATOR_EQUALS,
         {{DEVPKEY_DeviceContainer_IsConnected}, DEVPROP_TYPE_BOOLEAN, sizeof connected, &connected}},
        {DEVPROP_OPERATOR_AND_CLOSE}};
    DEVPROPCOMPKEY keys[] = {{DEVPKEY_DeviceContainer_FriendlyName}, {DEVPKEY_NAME}, {btBattery}, {batteryLife}};
    Objects containers;
    if (FAILED(DevGetObjects(DevObjectTypeDeviceContainer, DevQueryFlagNone, ARRAYSIZE(keys), keys, ARRAYSIZE(filter),
                             filter, &containers.count, &containers.data)) ||
        !containers.count)
        return devices;

    // Restrict the profile query to these connected containers. Class names are
    // supplied by Windows, independent of user nicknames and display language.
    vector<GUID> ids(containers.count);
    vector<DEVPROP_FILTER_EXPRESSION> profiles{{DEVPROP_OPERATOR_OR_OPEN}};
    for (ULONG i = 0; i < containers.count; ++i) {
        const auto& obj = containers.data[i];
        auto name = deviceName(obj, DEVPKEY_DeviceContainer_FriendlyName);
        if (name.empty())
            name = deviceName(obj, DEVPKEY_NAME);
        devices.push_back({std::move(name), battery(obj)});
        if (SUCCEEDED(CLSIDFromString(obj.pszObjectId, &ids[i])))
            profiles.push_back(
                {DEVPROP_OPERATOR_EQUALS, {{DEVPKEY_Device_ContainerId}, DEVPROP_TYPE_GUID, sizeof(GUID), &ids[i]}});
    }
    profiles.push_back({DEVPROP_OPERATOR_OR_CLOSE});
    DEVPROPCOMPKEY props[] = {{DEVPKEY_Device_ContainerId}, {DEVPKEY_Device_Class}, {btBattery}, {batteryLife}};
    Objects nodes;
    if (profiles.size() > 2 &&
        SUCCEEDED(DevGetObjects(DevObjectTypeDevice, DevQueryFlagNone, ARRAYSIZE(props), props, ULONG(profiles.size()),
                                profiles.data(), &nodes.count, &nodes.data))) {
        for (ULONG j = 0; j < nodes.count; ++j) {
            const auto& obj = nodes.data[j];
            auto p = property(obj, DEVPKEY_Device_ContainerId);
            if (!p || p->Type != DEVPROP_TYPE_GUID || p->BufferSize != sizeof(GUID))
                continue;
            auto it = std::find(ids.begin(), ids.end(), *static_cast<const GUID*>(p->Buffer));
            if (it == ids.end())
                continue;
            auto& device = devices[it - ids.begin()];
            if (device.battery < 0)
                device.battery = battery(obj);
            const auto cls = deviceName(obj, DEVPKEY_Device_Class);
            if (!_wcsicmp(cls.c_str(), L"AudioEndpoint") || !_wcsicmp(cls.c_str(), L"MEDIA"))
                device.kind = DeviceKind::Audio;
            else if (device.kind != DeviceKind::Audio && !_wcsicmp(cls.c_str(), L"Mouse"))
                device.kind = DeviceKind::Mouse;
            else if (device.kind == DeviceKind::Other && !_wcsicmp(cls.c_str(), L"Keyboard"))
                device.kind = DeviceKind::Keyboard;
        }
    }
    std::stable_sort(devices.begin(), devices.end(), [](const auto& a, const auto& b) {
        return (a.battery < 0 ? 101 : a.battery) < (b.battery < 0 ? 101 : b.battery);
    });
    return devices;
}
} // namespace trayloom
