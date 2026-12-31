#include "archive.h"
#include "platform/paths.h"

namespace trayloom {
struct Archive::Entry {
    Tick index;
    Bucket bucket;
};

bool Archive::start(Tick now, const Streams& streams) {
    constexpr DWORD maximum = DWORD((Count + 2) * 1441 * sizeof(Entry));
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
        // Slot 7 remains reserved for old Bluetooth entries so VRAM and latency keep their indices.
        if (e.index >= streams.size() || e.index == Bluetooth)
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
        if (list.size() < 1441 && (list.empty() || now - list.back().point.ms > now - pt.ms)) {
            list.push_back(b);
            if (now - pt.ms <= trendWindow)
                streams[e.index]->restored.push_back(pt);
        }
    }
    return true;
}

bool Archive::save(Tick now, const Streams& streams) {
    std::vector<Entry> entries;
    for (size_t i = 0; i < streams.size(); ++i) {
        if (i == Bluetooth)
            continue;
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

Archive::~Archive() {
    if (file != INVALID_HANDLE_VALUE)
        CloseHandle(file);
}

bool Archive::update(bool enable, Tick now, const Streams& streams, bool flush) {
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
        if (path.empty())
            path = dataPath(L"TrayLoom.history");
        UserFileAccess access;
        allowed = access && !path.empty() && start(now, streams);
        due = now + 60000;
    }
    if (!allowed)
        return false;
    if (!flush && now < due)
        return true;
    due = now + 60000;
    return save(now, streams);
}
} // namespace trayloom
