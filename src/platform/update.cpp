#include "update.h"
#include "version.h"
#include <windows.h>
#include <bcrypt.h>
#include <winhttp.h>
#include <winrt/Windows.Foundation.Collections.h>
#include <winrt/Windows.Data.Json.h>
#include <array>
#include <optional>

namespace trayloom::update {
using namespace std;
namespace {
using Version = array<unsigned, 3>;
optional<Version> numbers(wstring_view s) {
    Version v{};
    for (size_t i = 0; i < v.size(); ++i) {
        if (i && !s.starts_with(L'.'))
            return {};
        if (i)
            s.remove_prefix(1);
        size_t n = s.find_first_not_of(L"0123456789");
        if (n == wstring_view::npos)
            n = s.size();
        if (!n || n > 5 || (n > 1 && s.front() == L'0'))
            return {};
        for (auto c : s.substr(0, n))
            v[i] = 10 * v[i] + (c - L'0');
        if (v[i] > 65535)
            return {};
        s.remove_prefix(n);
    }
    if (!s.empty())
        return {};
    return v;
}

wstring asset(const wstring& tag) {
    return L"TrayLoom-" + tag + L"-windows-x64.exe";
}
constexpr size_t limit = 16 * 1024 * 1024;
constexpr wchar_t hexDigits[] = L"0123456789abcdef";
bool validDigest(wstring_view s) {
    return s.size() == 71 && s.starts_with(L"sha256:") && s.find_first_not_of(hexDigits, 7) == wstring_view::npos;
}

// Construct the release URL locally. Only GitHub's signed asset redirect may leave github.com.
string get(wstring host, wstring path, size_t cap, bool download) {
    using Http = unique_ptr<void, decltype(&WinHttpCloseHandle)>;
    Http session(WinHttpOpen(L"TrayLoom", WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY, nullptr, nullptr, 0),
                 WinHttpCloseHandle);
    if (!session || !WinHttpSetTimeouts(session.get(), 4000, 5000, 5000, 10000))
        return {};
    auto start = GetTickCount64();
    for (int hop = 0; hop <= 2; ++hop) {
        Http conn(WinHttpConnect(session.get(), host.c_str(), INTERNET_DEFAULT_HTTPS_PORT, 0), WinHttpCloseHandle);
        if (!conn)
            return {};
        Http req(WinHttpOpenRequest(conn.get(), L"GET", path.c_str(), nullptr, nullptr, nullptr,
                                    WINHTTP_FLAG_SECURE | WINHTTP_FLAG_REFRESH),
                 WinHttpCloseHandle);
        DWORD flags = WINHTTP_DISABLE_REDIRECTS | WINHTTP_DISABLE_AUTHENTICATION | WINHTTP_DISABLE_COOKIES;
        if (!req || !WinHttpSetOption(req.get(), WINHTTP_OPTION_DISABLE_FEATURE, &flags, sizeof flags) ||
            !WinHttpSendRequest(req.get(), nullptr, 0, nullptr, 0, 0, 0) || !WinHttpReceiveResponse(req.get(), nullptr))
            return {};
        DWORD code{}, len = sizeof code;
        if (!WinHttpQueryHeaders(req.get(), WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER, nullptr, &code, &len,
                                 nullptr))
            return {};
        if (download && hop < 2 && (code == 302 || code == 307)) {
            wstring url(8192, L'\0');
            len = DWORD(url.size() * sizeof(wchar_t));
            if (!WinHttpQueryHeaders(req.get(), WINHTTP_QUERY_LOCATION, nullptr, url.data(), &len, nullptr))
                return {};
            url.resize(len / sizeof(wchar_t));
            constexpr wstring_view base = L"https://github.com/aqing520/TrayLoom/releases/download/";
            constexpr wstring_view suffix = L"/TrayLoom.json";
            if (!hop && path == L"/aqing520/TrayLoom/releases/latest/download/TrayLoom.json" && url.starts_with(base) &&
                url.ends_with(suffix)) {
                auto tag = wstring_view(url).substr(base.size(), url.size() - base.size() - suffix.size());
                if (!tag.starts_with(L'v') || !numbers(tag.substr(1)))
                    return {};
                path = url.substr(wstring_view(L"https://github.com").size());
                continue;
            }
            if (host != L"github.com")
                return {};
            host = L"release-assets.githubusercontent.com";
            auto prefix = L"https://" + host;
            if (!url.starts_with(prefix + L"/"))
                return {};
            path = url.substr(prefix.size());
            continue;
        }
        if (code != 200)
            return {};
        string data;
        char buf[16384];
        while (GetTickCount64() - start < 60000) {
            DWORD got{};
            if (!WinHttpReadData(req.get(), buf, sizeof buf, &got) || data.size() + got > cap)
                return {};
            if (!got)
                return data;
            data.append(buf, got);
        }
        break;
    }
    return {};
}
} // namespace

bool newer(wstring_view tag, wstring_view local, bool stable) {
    if (!tag.starts_with(L'v'))
        return false;
    auto a = numbers(tag.substr(1)), b = numbers(local);
    return a && b && (*a > *b || (!stable && *a == *b));
}

Result parse(string_view json) {
    using namespace winrt::Windows::Data::Json;
    try {
        auto root = JsonObject::Parse(winrt::to_hstring(json));
        wstring tag(root.GetNamedString(L"tag_name"));
        if (root.GetNamedBoolean(L"draft") || root.GetNamedBoolean(L"prerelease") || !tag.starts_with(L'v') ||
            !numbers(tag.substr(1)))
            return {Status::Invalid};
        if (!newer(tag, version, TRAYLOOM_STABLE))
            return {Status::Current, tag};
        for (auto item : root.GetNamedArray(L"assets")) {
            auto file = item.GetObject();
            if (file.GetNamedString(L"name") != asset(tag))
                continue;
            double size = file.GetNamedNumber(L"size");
            wstring digest(file.GetNamedString(L"digest"));
            if (size > 0 && size <= limit && size == double(size_t(size)) && validDigest(digest))
                return {Status::Available, tag, digest, size_t(size)};
        }
    } catch (const winrt::hresult_error&) {
    }
    return {Status::Invalid};
}

bool verified(string_view bytes, wstring_view digest) {
    if (bytes.empty() || bytes.size() > limit || !validDigest(digest))
        return false;
    BYTE hash[32]{};
    if (BCryptHash(BCRYPT_SHA256_ALG_HANDLE, nullptr, 0, (PUCHAR)bytes.data(), ULONG(bytes.size()), hash, sizeof hash) <
        0)
        return false;
    wstring actual = L"sha256:";
    for (auto b : hash) {
        actual += hexDigits[b >> 4];
        actual += hexDigits[b & 15];
    }
    return actual == digest;
}

Result fetch(Result request) {
    if (request.status == Status::Downloading) {
        if (!newer(request.tag, version, TRAYLOOM_STABLE) || !validDigest(request.digest) || !request.size ||
            request.size > limit)
            return {Status::Invalid};
        auto data =
            get(L"github.com", L"/aqing520/TrayLoom/releases/download/" + request.tag + L"/" + asset(request.tag),
                limit, true);
        if (data.empty())
            return {Status::Network};
        if (data.size() != request.size || !verified(data, request.digest))
            return {Status::Invalid};
        request.bytes = move(data);
        request.status = Status::Ready;
        return request;
    }
    // Prefer the release manifest to avoid anonymous API quotas on shared networks.
    auto json = get(L"github.com", L"/aqing520/TrayLoom/releases/latest/download/TrayLoom.json", 16384, true);
    if (json.empty())
        json = get(L"api.github.com", L"/repos/aqing520/TrayLoom/releases/latest", 512 * 1024, false);
    if (json.empty())
        return {Status::Network};
    winrt::init_apartment();
    auto result = parse(json);
    winrt::uninit_apartment();
    return result;
}
} // namespace trayloom::update
