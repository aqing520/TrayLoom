#include <winsock2.h>
#include <ws2tcpip.h>
#include <iphlpapi.h>
#include <icmpapi.h>
#include <wlanapi.h>
#include <winhttp.h>
#include <algorithm>
#include <array>
#include <cmath>
#include <future>
#include <map>
#include <stop_token>
#include "network.h"
#include <trayloom/format.h>

namespace trayloom {
namespace {
using Ms = unsigned long long;
using Ids = std::vector<ULONG64>;
using std::to_wstring;
using std::wstring;
struct Bytes {
    ULONG64 in = 0, out = 0;
};

// One outstanding operation of each kind, including across changes of selection.
// Never destroy an unfinished async future in read()/close(): that would wait.
// Jobs own their inputs; only the sampler publishes results, never a callback.
template <class T> struct Job {
    std::future<T> pending;
    std::stop_source stop{std::nostopstate};
    Ms due = 0;
    bool ready() const {
        return pending.valid() && pending.wait_for(std::chrono::milliseconds(0)) == std::future_status::ready;
    }
    void cancel() {
        stop.request_stop();
        if (ready())
            pending = {};
    }
    bool take(T& result) {
        if (!ready())
            return false;
        auto value = pending.get();
        if (stop.stop_requested())
            return false;
        result = std::move(value);
        return true;
    }
    template <class F> bool start(Ms now, Ms period, F run) {
        if (pending.valid() || now < due)
            return false;
        due = now + period;
        stop = std::stop_source{};
        try {
            pending = std::async(std::launch::async, std::move(run), stop.get_token());
            return true;
        } catch (const std::system_error&) {
            due = now + 10000;
            return false;
        }
    }
};

void append(wstring& list, const wstring& value, const wchar_t* separator = L" · ") {
    if (value.empty())
        return;
    if (!list.empty())
        list += separator;
    list += value;
}

wstring hex(const BYTE* data, size_t length) {
    constexpr wchar_t digits[] = L"0123456789ABCDEF";
    wstring result;
    for (size_t i = 0; i < length; ++i) {
        if (i)
            result += L':';
        result += digits[data[i] >> 4];
        result += digits[data[i] & 15];
    }
    return result;
}

wstring linkRate(ULONG64 bps) {
    if (!bps || bps == ULONG64(-1))
        return {};
    // Interface link capacity is reported in bits, unlike the traffic counters.
    return rate(bps / 8.);
}

wstring ssidText(const DOT11_SSID& ssid) {
    // SSIDs are counted byte strings, not necessarily text or null terminated.
    if (!ssid.uSSIDLength || ssid.uSSIDLength > sizeof ssid.ucSSID)
        return {};
    wchar_t text[DOT11_SSID_MAX_LENGTH];
    int n = MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, reinterpret_cast<const char*>(ssid.ucSSID),
                                int(ssid.uSSIDLength), text, DOT11_SSID_MAX_LENGTH);
    if (!n || std::any_of(text, text + n, [](wchar_t c) { return c < 32 || c == 127; }))
        return hex(ssid.ucSSID, ssid.uSSIDLength);
    return wstring(text, n);
}

WifiInfo wireless(NET_LUID luid) {
    GUID guid{};
    DWORD version = 0, size = 0;
    HANDLE client{};
    if (ConvertInterfaceLuidToGuid(&luid, &guid))
        return {};
    // WLAN AutoConfig is optional on Server; don't trip the delay-load handler.
    auto module = LoadLibraryExW(L"wlanapi.dll", nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32);
    if (!module)
        return {};
    DWORD error = WlanOpenHandle(2, nullptr, &version, &client);
    FreeLibrary(module);
    if (error)
        return {};
    WLAN_CONNECTION_ATTRIBUTES connection{};
    ULONG channel = 0;
    void* data = nullptr;
    error = WlanQueryInterface(client, &guid, wlan_intf_opcode_current_connection, nullptr, &size, &data, nullptr);
    if (!error) {
        if (size >= sizeof connection)
            connection = *static_cast<WLAN_CONNECTION_ATTRIBUTES*>(data);
        WlanFreeMemory(data);
        if (!WlanQueryInterface(client, &guid, wlan_intf_opcode_channel_number, nullptr, &size, &data, nullptr)) {
            if (size >= sizeof channel)
                channel = *static_cast<ULONG*>(data);
            WlanFreeMemory(data);
        }
    }
    WlanCloseHandle(client, nullptr);
    WifiInfo result;
    result.denied = error == ERROR_ACCESS_DENIED;
    if (connection.isState != wlan_interface_state_connected)
        return result;
    const auto& a = connection.wlanAssociationAttributes;
    result.ssid = ssidText(a.dot11Ssid);
    result.bssid = hex(a.dot11Bssid, sizeof a.dot11Bssid);
    result.channel = channel;
    if (a.wlanSignalQuality <= 100)
        result.quality = int(a.wlanSignalQuality);
    // DOT11_PHY_TYPE values, including HE and EHT on older build SDKs.
    constexpr const wchar_t* phy[] = {L"",        L"FHSS",    L"DSSS",     L"IR",       L"802.11a",  L"802.11b",
                                      L"802.11g", L"802.11n", L"802.11ac", L"802.11ad", L"802.11ax", L"802.11be"};
    if (unsigned(a.dot11PhyType) < std::size(phy))
        result.protocol = phy[a.dot11PhyType];
    return result;
}

wstring numeric(const SOCKADDR* address) {
    wchar_t buf[INET6_ADDRSTRLEN];
    if (!address)
        return {};
    if (address->sa_family == AF_INET) {
        auto& ip = reinterpret_cast<const SOCKADDR_IN*>(address)->sin_addr;
        if (ip.s_addr && InetNtopW(AF_INET, &ip, buf, std::size(buf)))
            return buf;
    } else if (address->sa_family == AF_INET6) {
        auto& ip = *reinterpret_cast<const SOCKADDR_IN6*>(address);
        if (!IN6_IS_ADDR_UNSPECIFIED(&ip.sin6_addr) && InetNtopW(AF_INET6, &ip.sin6_addr, buf, std::size(buf))) {
            if (ip.sin6_scope_id)
                return buf + (L"%" + to_wstring(ip.sin6_scope_id));
            return buf;
        }
    }
    return {};
}

// One echo, with the source and gateway from the same active interface.
double echoGateway(const SOCKADDR* local, const SOCKADDR* gateway) {
    bool v6 = gateway->sa_family == AF_INET6;
    HANDLE icmp = v6 ? Icmp6CreateFile() : IcmpCreateFile();
    if (icmp == INVALID_HANDLE_VALUE)
        return -1;
    DWORD payload = 0;
    alignas(ICMP_ECHO_REPLY) BYTE reply[256]{};
    constexpr DWORD timeout = 750;
    double ms = -1;
    if (v6) {
        auto src = *reinterpret_cast<const SOCKADDR_IN6*>(local);
        auto dst = *reinterpret_cast<const SOCKADDR_IN6*>(gateway);
        auto r = reinterpret_cast<const ICMPV6_ECHO_REPLY*>(reply);
        if (Icmp6SendEcho2(icmp, nullptr, nullptr, nullptr, &src, &dst, &payload, sizeof payload, nullptr, reply,
                           sizeof reply, timeout) &&
            r->Status == IP_SUCCESS)
            ms = r->RoundTripTime;
    } else {
        auto src = reinterpret_cast<const SOCKADDR_IN*>(local)->sin_addr.s_addr;
        auto dst = reinterpret_cast<const SOCKADDR_IN*>(gateway)->sin_addr.s_addr;
        auto r = reinterpret_cast<const ICMP_ECHO_REPLY*>(reply);
        if (IcmpSendEcho2Ex(icmp, nullptr, nullptr, nullptr, src, dst, &payload, sizeof payload, nullptr, reply,
                            sizeof reply, timeout) &&
            r->Status == IP_SUCCESS && r->Address == dst)
            ms = r->RoundTripTime;
    }
    IcmpCloseHandle(icmp);
    return ms;
}

bool addAddress(IpAddresses& addresses, const SOCKADDR* addr) {
    auto value = numeric(addr);
    if (value.empty())
        return false;
    auto& list = addr->sa_family == AF_INET ? addresses.v4 : addresses.v6;
    if (std::find(list.begin(), list.end(), value) == list.end())
        list.push_back(std::move(value));
    return true;
}

struct Local {
    IpAddresses address, gateway, dns;
    WifiInfo wifi;
    wstring target;
    bool ready = false;
    double latency = -1;
    Ms time = 0;
};

Local localInfo(const Ids& ids, bool test, std::stop_token stop) {
    Local result;
    constexpr ULONG flags =
        GAA_FLAG_INCLUDE_GATEWAYS | GAA_FLAG_SKIP_ANYCAST | GAA_FLAG_SKIP_MULTICAST | GAA_FLAG_SKIP_FRIENDLY_NAME;
    ULONG bytes = 16384;
    std::vector<BYTE> buf;
    IP_ADAPTER_ADDRESSES* first = nullptr;
    for (int i = 0; i < 3 && bytes <= 4 * 1024 * 1024 && !stop.stop_requested(); ++i) {
        buf.resize(bytes);
        auto p = reinterpret_cast<IP_ADAPTER_ADDRESSES*>(buf.data());
        auto error = GetAdaptersAddresses(AF_UNSPEC, flags, nullptr, p, &bytes);
        if (!error)
            first = p;
        if (error != ERROR_BUFFER_OVERFLOW)
            break;
    }
    result.ready = first != nullptr;
    const SOCKADDR *source = nullptr, *target = nullptr;
    for (auto p = first; p && !stop.stop_requested(); p = p->Next) {
        if (p->OperStatus != IfOperStatusUp || std::find(ids.begin(), ids.end(), p->Luid.Value) == ids.end())
            continue;
        for (int family : {AF_INET, AF_INET6}) {
            const SOCKADDR* local = nullptr;
            for (auto u = p->FirstUnicastAddress; u; u = u->Next) {
                auto a = u->Address.lpSockaddr;
                if (!a || a->sa_family != family || u->DadState < IpDadStateDeprecated)
                    continue;
                local = a;
                if (family == AF_INET || !IN6_IS_ADDR_LINKLOCAL(&reinterpret_cast<SOCKADDR_IN6*>(a)->sin6_addr))
                    break;
            }
            if (family == AF_INET)
                addAddress(result.address, local);
            for (auto g = p->FirstGatewayAddress; g; g = g->Next) {
                auto a = g->Address.lpSockaddr;
                if (!a || a->sa_family != family || !addAddress(result.gateway, a))
                    continue;
                if (!target && local) {
                    source = local;
                    target = a;
                }
            }
        }
        for (auto d = p->FirstDnsServerAddress; d; d = d->Next)
            if (d->Address.lpSockaddr && d->Address.lpSockaddr->sa_family == AF_INET)
                addAddress(result.dns, d->Address.lpSockaddr);
        if (p->IfType == IF_TYPE_IEEE80211 && result.wifi.quality < 0)
            result.wifi = wireless(p->Luid);
    }
    if (test && !stop.stop_requested()) {
        if (target) {
            result.target = numeric(source) + L"/" + numeric(target);
            result.latency = echoGateway(source, target);
        }
        result.time = GetTickCount64();
    }
    return result;
}

wstring parseIp(const char* data, size_t size) {
    while (size && (data[size - 1] == '\r' || data[size - 1] == '\n'))
        --size;
    if (!size || size >= INET6_ADDRSTRLEN || memchr(data, 0, size))
        return {};
    std::string text(data, size);
    SOCKADDR_INET ip{};
    if (InetPtonA(AF_INET, text.c_str(), &ip.Ipv4.sin_addr) == 1)
        ip.si_family = AF_INET;
    else if (InetPtonA(AF_INET6, text.c_str(), &ip.Ipv6.sin6_addr) == 1)
        ip.si_family = AF_INET6;
    else
        return {};
    return numeric(reinterpret_cast<const SOCKADDR*>(&ip));
}

// Use normal OS routing. Don't force a request around a VPN or attribute a
// different interface's public address to an explicitly selected adapter.
bool usedAdapter(HINTERNET request, ULONG64 luid) {
    WINHTTP_CONNECTION_INFO info{};
    DWORD size = sizeof info;
    info.cbSize = size;
    if (!WinHttpQueryOption(request, WINHTTP_OPTION_CONNECTION_INFO, &info, &size))
        return false;
    MIB_UNICASTIPADDRESS_ROW row{};
    row.InterfaceLuid.Value = luid;
    row.Address.si_family = info.LocalAddress.ss_family;
    if (row.Address.si_family == AF_INET)
        row.Address.Ipv4.sin_addr = reinterpret_cast<SOCKADDR_IN*>(&info.LocalAddress)->sin_addr;
    else if (row.Address.si_family == AF_INET6)
        row.Address.Ipv6.sin6_addr = reinterpret_cast<SOCKADDR_IN6*>(&info.LocalAddress)->sin6_addr;
    else
        return false;
    return !GetUnicastIpAddressEntry(&row);
}

PublicAddress publicAddress(ULONG64 selected, int mode, std::stop_token stop) {
    using Http = std::unique_ptr<void, decltype(&WinHttpCloseHandle)>;
    Http session(WinHttpOpen(nullptr, WINHTTP_ACCESS_TYPE_NO_PROXY, nullptr, nullptr, 0), WinHttpCloseHandle);
    DWORD attempts = 1;
    if (!session || !WinHttpSetTimeouts(session.get(), 1500, 2000, 1500, 2000) ||
        !WinHttpSetOption(session.get(), WINHTTP_OPTION_CONNECT_RETRIES, &attempts, sizeof attempts))
        return {};
    const auto host = mode == IpRegion ? L"www.cloudflare.com" : L"api64.ipify.org";
    const auto path = mode == IpRegion ? L"/cdn-cgi/trace" : L"/";
    Http connection(WinHttpConnect(session.get(), host, INTERNET_DEFAULT_HTTPS_PORT, 0), WinHttpCloseHandle);
    if (!connection)
        return {};
    Http request(WinHttpOpenRequest(connection.get(), L"GET", path, nullptr, nullptr, nullptr, WINHTTP_FLAG_SECURE),
                 WinHttpCloseHandle);
    DWORD disable = WINHTTP_DISABLE_REDIRECTS | WINHTTP_DISABLE_AUTHENTICATION | WINHTTP_DISABLE_COOKIES;
    if (!request || !WinHttpSetOption(request.get(), WINHTTP_OPTION_DISABLE_FEATURE, &disable, sizeof disable) ||
        stop.stop_requested() || !WinHttpSendRequest(request.get(), nullptr, 0, nullptr, 0, 0, 0) ||
        !WinHttpReceiveResponse(request.get(), nullptr))
        return {};
    DWORD code = 0, size = sizeof code;
    if (!WinHttpQueryHeaders(request.get(), WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER, nullptr, &code,
                             &size, nullptr) ||
        code != 200 || (selected && !usedAdapter(request.get(), selected)))
        return {};
    char buf[2048];
    DWORD used = 0;
    for (int i = 0; i < 4 && used < sizeof buf && !stop.stop_requested(); ++i) {
        DWORD got = 0;
        if (!WinHttpReadData(request.get(), buf + used, DWORD(sizeof buf) - used, &got))
            return {};
        if (!got)
            return parsePublicAddress({buf, used}, mode);
        used += got;
    }
    return {};
}

struct Public {
    PublicAddress address;
    Ms time = 0;
};

} // namespace

PublicAddress parsePublicAddress(std::string_view body, int mode) {
    if (mode == IpOnly)
        return {parseIp(body.data(), body.size()), {}};
    if (mode != IpRegion || body.find('\0') != body.npos)
        return {};
    PublicAddress result;
    while (!body.empty()) {
        auto end = body.find('\n');
        auto line = body.substr(0, end);
        body.remove_prefix(end == body.npos ? body.size() : end + 1);
        if (line.ends_with('\r'))
            line.remove_suffix(1);
        if (line.starts_with("ip=")) {
            if (!result.ip.empty())
                return {};
            result.ip = parseIp(line.data() + 3, line.size() - 3);
            if (result.ip.empty())
                return {};
        } else if (line.starts_with("loc=")) {
            auto code = line.substr(4);
            if (code.size() == 2 && code != "XX" && code != "ZZ" &&
                code.find_first_not_of("ABCDEFGHIJKLMNOPQRSTUVWXYZ") == code.npos)
                result.country.assign(code.begin(), code.end());
        }
    }
    return result.ip.empty() ? PublicAddress{} : result;
}

struct NetworkProbe::State {
    struct Interface {
        Bytes last;
        Ms seen = 0;
    };
    std::map<ULONG64, Interface> interfaces;
    Ms sequence = 0, last = 0;
    Ids active;
    unsigned selected = 0;
    bool testing = false;
    Ms nextEcho = 0;
    Job<Local> details;
    Job<Public> lookup;
    int ipMode = IpOff;
    Local local;
    PublicIpCache external;
    bool showing = false, lookupEnabled = false;
    double jitter = -1;

    Ids counters(NetworkData& out, unsigned index, bool detail, Ms now) {
        ++sequence;
        MIB_IF_TABLE2* raw = nullptr;
        if (GetIfTable2(&raw))
            return {};
        std::unique_ptr<MIB_IF_TABLE2, decltype(&FreeMibTable)> table(raw, FreeMibTable);
        Ids ids;
        Bytes sum;
        bool valid = false;
        for (ULONG i = 0; i < raw->NumEntries; ++i) {
            const auto& r = raw->Table[i];
            const auto& flags = r.InterfaceAndOperStatusFlags;
            if (r.OperStatus != IfOperStatusUp || flags.FilterInterface || flags.EndPointInterface ||
                r.Type == IF_TYPE_SOFTWARE_LOOPBACK || !r.InterfaceIndex)
                continue;
            if (detail)
                out.adapters.emplace_back(r.InterfaceIndex, r.Alias);
            bool hardware = flags.HardwareInterface && r.Type != IF_TYPE_TUNNEL;
            bool include = index ? index == r.InterfaceIndex : hardware;
            auto& entry = interfaces[r.InterfaceLuid.Value];
            // Keep baselines for every choice. A hot-plug, failed table read or
            // counter rollback invalidates only that interval.
            if (entry.seen && entry.seen + 1 == sequence && now >= last && r.InOctets >= entry.last.in &&
                r.OutOctets >= entry.last.out) {
                Bytes diff{r.InOctets - entry.last.in, r.OutOctets - entry.last.out};
                if (include && now > last) {
                    valid = true;
                    sum.in += diff.in;
                    sum.out += diff.out;
                }
            }
            entry.last = {r.InOctets, r.OutOctets};
            entry.seen = sequence;
            if (!include)
                continue;
            ids.push_back(r.InterfaceLuid.Value);
            if (r.Type == IF_TYPE_IEEE80211)
                out.wireless = true;
            append(out.adapter, r.Alias, L" + ");
            if (detail)
                append(out.mac, hex(r.PhysicalAddress, r.PhysicalAddressLength));
            wstring rx = linkRate(r.ReceiveLinkSpeed), tx = linkRate(r.TransmitLinkSpeed);
            if (rx == tx)
                append(out.link, rx);
            else {
                if (!rx.empty())
                    append(out.link, L"↓ " + rx);
                if (!tx.empty())
                    append(out.link, L"↑ " + tx);
            }
        }
        std::sort(out.adapters.begin(), out.adapters.end());
        std::sort(ids.begin(), ids.end());
        if (valid) {
            out.down = sum.in * 1000. / (now - last);
            out.up = sum.out * 1000. / (now - last);
        }
        last = now;
        return ids;
    }

    void clearLocal() {
        details.cancel();
        local = {};
        jitter = -1;
        details.due = 0;
    }
    void clearPublic() {
        lookup.cancel();
        external = {};
    }

    void collect(NetworkData& out, Ms now) {
        Local next;
        if (details.take(next) && next.ready) {
            // A roam can keep the same interface LUID.
            if (local.ready && (next.wifi.ssid != local.wifi.ssid || next.gateway != local.gateway ||
                                next.address.v4 != local.address.v4))
                clearPublic();
            jitter = next.latency >= 0 && local.latency >= 0 && next.target == local.target
                         ? std::abs(next.latency - local.latency)
                         : -1;
            local = std::move(next);
        }
        Public result;
        if (lookup.take(result)) {
            external.complete(std::move(result.address), result.time);
            lookup.due = result.time + 60000;
        }
        if (showing && !active.empty()) {
            // When a cancelled request finishes after a rapid switch, schedule
            // its replacement now, even if the rate counter runs every minute.
            bool test = testing && now >= nextEcho;
            if (details.start(now, 5000,
                              [ids = active, test](std::stop_token stop) { return localInfo(ids, test, stop); })) {
                if (test)
                    nextEcho = details.due;
                else if (testing)
                    details.due = nextEcho;
            }
            out.address = local.address;
            out.gateway = local.gateway;
            out.dns = local.dns;
            out.wifi = local.wifi;
            out.localReady = local.ready;
            if (testing) {
                out.latency = local.latency;
                out.jitter = jitter;
                out.probeTime = local.time;
                out.status = !local.time            ? Caption{L"网关检测中", L"Checking gateway"}
                             : local.target.empty() ? Caption{L"无可用网关", L"No gateway"}
                             : local.latency < 0    ? Caption{L"网关无响应", L"Gateway timeout"}
                                                    : Caption{L"网关正常", L"Gateway OK"};
            }
            if (lookupEnabled) {
                if (now >= external.retry)
                    lookup.start(now, 60000, [id = selected ? active.front() : 0, mode = ipMode](std::stop_token stop) {
                        auto ip = publicAddress(id, mode, stop);
                        return Public{std::move(ip), GetTickCount64()};
                    });
                out.publicIp = external.valid(now) ? external.address.ip : L"";
                out.country = external.valid(now) ? external.address.country : L"";
                out.publicExpires = external.expires;
                out.publicStatus = {};
                if (out.publicIp.empty())
                    out.publicStatus = lookup.pending.valid() ? Caption{L"查询中…", L"Checking…"}
                                       : external.retry       ? Caption{L"暂不可用", L"Unavailable"}
                                                              : Caption{L"等待查询", L"Pending"};
            }
        }
    }
};

NetworkProbe::NetworkProbe() : state(std::make_unique<State>()) {
}
NetworkProbe::~NetworkProbe() {
    close();
}

void NetworkProbe::close() {
    auto& s = *state;
    ++s.sequence;
    s.active.clear();
    s.clearLocal();
    s.clearPublic();
    s.testing = s.showing = s.lookupEnabled = false;
}

void NetworkProbe::hide(bool keepPublic) {
    auto& s = *state;
    if (s.showing) {
        s.details.cancel();
        s.details.due = 0;
        s.showing = s.testing = s.lookupEnabled = false;
        ++s.sequence;
    }
    if (!keepPublic)
        s.clearPublic();
}

bool NetworkProbe::pending() const {
    return state->showing &&
           (state->details.pending.valid() || (state->lookupEnabled && state->lookup.pending.valid()));
}

bool NetworkProbe::ready() const {
    return state->showing && (state->details.ready() || (state->lookupEnabled && state->lookup.ready()));
}

void NetworkProbe::collect(NetworkData& out, Ms now) {
    state->collect(out, now);
}

NetworkData NetworkProbe::read(unsigned index, bool detail, bool testGateway, int ipMode, Ms now) {
    auto& s = *state;
    NetworkData out;
    auto ids = s.counters(out, index, detail, now);
    bool changed = ids != s.active || index != s.selected;
    bool show = detail && !ids.empty();
    if (changed)
        s.clearLocal();
    if (changed || ipMode != s.ipMode) {
        s.clearPublic();
        s.lookup.due = 0;
    }
    s.ipMode = ipMode;
    if ((!show && s.showing) || s.testing != (detail && testGateway)) {
        s.details.cancel();
        s.details.due = 0;
        s.local.time = 0;
        s.local.latency = s.jitter = -1;
    }
    s.selected = index;
    s.active = std::move(ids);
    out.interfaces = s.active;
    s.showing = show;
    s.testing = detail && testGateway;
    s.lookupEnabled = detail && ipMode != IpOff;
    // Closing a panel stops new requests. A request already sent may finish
    // and populate the cache, even if the next read is in the background.
    s.collect(out, now);
    if (detail && !show)
        out.status = index ? Caption{L"所选接口不可用", L"Interface unavailable"}
                           : Caption{L"无活动物理网卡", L"No active physical adapter"};
    return out;
}
} // namespace trayloom
