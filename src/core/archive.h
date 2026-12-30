#pragma once
#include "history.h"

namespace trayloom {
// The file contains no variable-length input, handles, addresses or names. Only the worker accesses it.
class Archive {
    using Streams = std::array<Timeline*, Count + 2>;
    static constexpr Tick magic = 0x31545349484c5550ULL;
    struct Entry;
    wstring path;
    HANDLE file = INVALID_HANDLE_VALUE;
    Tick epoch = 0, due = 0;
    bool allowed = false;
    bool start(Tick now, const Streams& streams);
    bool save(Tick now, const Streams& streams);

  public:
    explicit Archive(wstring filename = {}) : path(std::move(filename)) {}
    Archive(const Archive&) = delete;
    ~Archive();
    bool update(bool enable, Tick now, const Streams& streams, bool flush = false);
};
} // namespace trayloom
