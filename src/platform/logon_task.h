#pragma once
#include "startup.h"
#include <taskschd.h>
#include <wrl/client.h>

namespace trayloom::startup {
using Microsoft::WRL::ComPtr;
struct Identity {
    std::wstring sid;
    bool elevated = false, canElevate = false;
};
Identity currentUser();
ComPtr<ITaskDefinition> definition(ITaskService* service, const std::wstring& sid, const std::wstring& exe);
bool matches(ITaskDefinition* task, const std::wstring& sid, std::wstring& target);
State readTask();
Result writeTask(bool enable, const std::wstring& requestedSid);
} // namespace trayloom::startup
