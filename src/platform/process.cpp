#include "process.h"
#include <memory>

namespace trayloom {
namespace {
using Handle = std::unique_ptr<void, decltype(&CloseHandle)>;

struct Owner {
    alignas(TOKEN_USER) BYTE user[sizeof(TOKEN_USER) + SECURITY_MAX_SID_SIZE]{};
    DWORD session{};

    bool read(HANDLE process) {
        HANDLE raw{};
        if (!OpenProcessToken(process, TOKEN_QUERY, &raw))
            return false;
        Handle token(raw, CloseHandle);
        DWORD bytes{};
        return GetTokenInformation(raw, TokenSessionId, &session, sizeof(session), &bytes) && session &&
               GetTokenInformation(raw, TokenUser, user, sizeof(user), &bytes);
    }
    PSID sid() const { return reinterpret_cast<const TOKEN_USER*>(user)->User.Sid; }
};
} // namespace

EndResult endProcess(ProcessId target) {
    if (target.pid <= 4 || target.pid == GetCurrentProcessId() || target.created <= 0)
        return EndResult::Blocked;
    // Keep one handle across validation and termination, even if the PID is recycled.
    Handle process(OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION | PROCESS_TERMINATE | SYNCHRONIZE, FALSE, target.pid),
                   CloseHandle);
    if (!process)
        return GetLastError() == ERROR_INVALID_PARAMETER ? EndResult::Gone : EndResult::Blocked;
    FILETIME created{}, exit{}, kernel{}, user{};
    if (!GetProcessTimes(process.get(), &created, &exit, &kernel, &user))
        return EndResult::Failed;
    LONGLONG start{};
    memcpy(&start, &created, sizeof(start));
    if (start != target.created || WaitForSingleObject(process.get(), 0) != WAIT_TIMEOUT)
        return EndResult::Gone;
    BOOL critical = TRUE;
    Owner self, other;
    if (!IsProcessCritical(process.get(), &critical) || critical || !self.read(GetCurrentProcess()) ||
        !other.read(process.get()) || self.session != other.session || !EqualSid(self.sid(), other.sid()))
        return EndResult::Blocked;
    return TerminateProcess(process.get(), 1) ? EndResult::Requested : EndResult::Failed;
}
} // namespace trayloom
