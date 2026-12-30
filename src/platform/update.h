#pragma once
#include <string>
#include <string_view>
#include <future>

namespace trayloom::update {
enum class Status {
    Idle,
    Checking,
    Current,
    Available,
    Downloading,
    Ready,
    Network,
    Invalid,
    Permission,
    SettingsError,
    Failed,
    Recovery
};
struct Result {
    Status status = Status::Idle;
    std::wstring tag;
    std::wstring digest;
    size_t size = 0;
    std::string bytes;
};

bool newer(std::wstring_view tag, std::wstring_view local, bool stable);
Result parse(std::string_view json);
bool verified(std::string_view bytes, std::wstring_view digest);
Result fetch(Result request);
Status install(const Result& result);
} // namespace trayloom::update
