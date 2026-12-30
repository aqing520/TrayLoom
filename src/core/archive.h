#pragma once
#include "history.h"

namespace trayloom {
// The file contains no variable-length input, handles, addresses or names. Only the worker accesses it.
class Archive {
    using Streams = std::array<Timeline*, Count + 2>;
    static constexpr Tick magic = 0x31545349484c5550ULL;
    struct Entry {
        Tick index;
        Timeline::Bucket bucket;
    };
    static constexpr DWORD maximum = DWORD((Count + 2) * 1441 * sizeof(Entry));
    wstring path;
    HANDLE file = INVALID_HANDLE_VALUE;
    Tick epoch = 0, due = 0;
    bool allowed = false;
    bool start(Tick now, const Streams& streams) {
        FILETIME utc{};
        GetSystemTimeAsFileTime(&utc);
        epoch = ((Tick(utc.dwHighDateTime) << 32) | utc.dwLowDateTime) / 10000 - now;
        file = CreateFileW(path.c_str(), GENERIC_READ | GENERIC_WRITE, 0, nullptr, OPEN_ALWAYS,
                           FILE_ATTRIBUTE_NORMAL | FILE_FLAG_OPEN_REPARSE_POINT, nullptr);
        if (file == INVALID_HANDLE_VALUE)
            return false;
        BY_HANDLE_FILE_INFORMATION info{};
        if (!GetFileInformationByHandle(file, &info) || info.nNumberOfLinks != 1 ||
            info.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT || info.nFileSizeHigh ||
            info.nFileSizeLow > maximum + sizeof(magic))
            return false;
        DWORD length = info.nFileSizeLow, n = 0;
        if (!length)
            return WriteFile(file, &magic, sizeof magic, &n, nullptr) && n == sizeof magic;
        Tick tag = 0;
        if (!ReadFile(file, &tag, sizeof tag, &n, nullptr) || n != sizeof tag || tag != magic)
            return false;
        length -= DWORD(sizeof tag);
        if (length % sizeof(Entry))
            return false;
        std::vector<Entry> entries(length / sizeof(Entry));
        if (length && (!ReadFile(file, entries.data(), length, &n, nullptr) || n != length))
            return false;
        for (auto& e : entries) {
            if (e.index >= streams.size())
                continue;
            auto& b = e.bucket;
            auto& pt = b.point;
            if (pt.ms > epoch + now || epoch + now - pt.ms > 86400000 || b.n[0] > 100000 || b.n[1] > 100000)
                continue;
            auto valid = [](double x) { return std::isfinite(x) && (x == missing || (x >= 0 && x < 1e16)); };
            bool ok = true;
            for (auto r : {pt.r, pt.low, pt.high})
                ok &= valid(r.value) && valid(r.other);
            if (!ok)
                continue;
            // Unsigned Tick subtraction gives elapsed time even for samples predating this boot.
            pt.ms -= epoch;
            auto& list = streams[e.index]->minutes;
            if (list.size() < 1441 && (list.empty() || now - list.back().point.ms > now - pt.ms))
                list.push_back(b);
        }
        return true;
    }
    bool save(Tick now, const Streams& streams) {
        std::vector<Entry> entries;
        for (size_t i = 0; i < streams.size(); ++i) {
            for (auto b : streams[i]->minutes)
                if (now - b.point.ms <= 86400000) {
                    b.point.ms += epoch;
                    entries.push_back({i, b});
                }
        }
        DWORD cb = DWORD(entries.size() * sizeof(Entry)), n = 0;
        return SetFilePointer(file, sizeof magic, nullptr, FILE_BEGIN) != INVALID_SET_FILE_POINTER &&
               (!cb || (WriteFile(file, entries.data(), cb, &n, nullptr) && n == cb)) && SetEndOfFile(file);
    }

  public:
    explicit Archive(wstring filename = {}) : path(std::move(filename)) {}
    Archive(const Archive&) = delete;
    ~Archive() {
        if (file != INVALID_HANDLE_VALUE)
            CloseHandle(file);
    }
    bool update(bool enable, Tick now, const Streams& streams, bool flush = false) {
        if (!enable) {
            bool ok = true;
            if (file != INVALID_HANDLE_VALUE) {
                if (allowed)
                    ok = SetFilePointer(file, sizeof magic, nullptr, FILE_BEGIN) != INVALID_SET_FILE_POINTER &&
                         SetEndOfFile(file);
                CloseHandle(file);
                file = INVALID_HANDLE_VALUE;
            }
            allowed = false;
            due = 0;
            return ok;
        }
        if (!due) {
            if (path.empty()) {
                wchar_t exe[32768]{};
                GetModuleFileNameW(nullptr, exe, DWORD(std::size(exe)));
                path = exe;
                path.resize(path.find_last_of(L'\\') + 1);
                path += L"TrayLoom.history";
            }
            allowed = start(now, streams);
            due = now + 60000;
        }
        if (!allowed)
            return false;
        if (!flush && now < due)
            return true;
        due = now + 60000;
        return save(now, streams);
    }
};
} // namespace trayloom
