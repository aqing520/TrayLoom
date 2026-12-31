#pragma once
#include <trayloom/model.h>

namespace trayloom {
enum class EndResult { Requested, Gone, Blocked, Failed };
EndResult endProcess(ProcessId target);
} // namespace trayloom
