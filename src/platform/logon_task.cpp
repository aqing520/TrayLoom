#include "logon_task.h"
#include "paths.h"
#include "release_name.h"
#include <sddl.h>

namespace trayloom::startup {
using std::wstring;
namespace {
struct String {
    BSTR value{};
    explicit String(const wchar_t* text = nullptr) : value(text ? SysAllocString(text) : nullptr) {}
    ~String() { SysFreeString(value); }
    String(const String&) = delete;
    operator BSTR() const { return value; }
    const wchar_t* text() const { return value ? value : L""; }
};
bool sameUser(const wchar_t* name, const wstring& sid) {
    if (name == sid)
        return true;
    if (!*name)
        return false;
    alignas(DWORD) BYTE buffer[SECURITY_MAX_SID_SIZE]{};
    wchar_t domain[256]{};
    DWORD bytes = sizeof(buffer), size = DWORD(std::size(domain));
    SID_NAME_USE use{};
    PSID expected{};
    if (!LookupAccountNameW(nullptr, name, buffer, &bytes, domain, &size, &use) ||
        !ConvertStringSidToSidW(sid.c_str(), &expected))
        return false;
    bool ok = EqualSid(buffer, expected) != FALSE;
    LocalFree(expected);
    return ok;
}

struct Scheduler {
    ComPtr<ITaskService> service;
    ComPtr<ITaskFolder> folder;
    wstring sid, name;
    explicit Scheduler(const wstring& id) : sid(id), name(L"TrayLoom-" + id) {}
    bool connect() {
        VARIANT empty{};
        return !sid.empty() &&
               SUCCEEDED(
                   CoCreateInstance(CLSID_TaskScheduler, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&service))) &&
               SUCCEEDED(service->Connect(empty, empty, empty, empty)) &&
               SUCCEEDED(service->GetFolder(String(L"\\"), &folder));
    }
    State read() {
        State state;
        ComPtr<IRegisteredTask> entry;
        auto hr = folder->GetTask(String(name.c_str()), &entry);
        if (hr == HRESULT_FROM_WIN32(ERROR_FILE_NOT_FOUND))
            return state;
        ComPtr<ITaskDefinition> task;
        VARIANT_BOOL enabled{};
        if (FAILED(hr) || FAILED(entry->get_Definition(&task)) || FAILED(entry->get_Enabled(&enabled)))
            state.status = Status::Unavailable;
        else if (!matches(task.Get(), sid, state.target))
            state.status = Status::Conflict;
        else
            state.status =
                enabled && !_wcsicmp(state.target.c_str(), executablePath().c_str()) ? Status::On : Status::Repair;
        return state;
    }
    bool save(bool create) {
        auto task = definition(service.Get(), sid, executablePath());
        if (!task)
            return false;
        // Only administrators and SYSTEM may edit this task. The interactive user can inspect it.
        String principal(sid.c_str()), acl((L"O:BAG:BAD:P(A;;FA;;;SY)(A;;FA;;;BA)(A;;FR;;;" + sid + L")").c_str());
        if (!principal.value || !acl.value)
            return false;
        VARIANT account{}, empty{}, security{};
        account.vt = security.vt = VT_BSTR;
        account.bstrVal = principal.value;
        security.bstrVal = acl.value;
        ComPtr<IRegisteredTask> registered;
        return SUCCEEDED(folder->RegisterTaskDefinition(
            String(name.c_str()), task.Get(), (create ? TASK_CREATE : TASK_UPDATE) | TASK_DONT_ADD_PRINCIPAL_ACE,
            account, empty, TASK_LOGON_INTERACTIVE_TOKEN, security, &registered));
    }
};
} // namespace

Identity currentUser() {
    Identity user;
    HANDLE token{};
    if (!OpenProcessToken(GetCurrentProcess(), TOKEN_QUERY, &token))
        return user;
    alignas(TOKEN_USER) BYTE data[sizeof(TOKEN_USER) + SECURITY_MAX_SID_SIZE]{};
    DWORD size{};
    LPWSTR sid{};
    TOKEN_ELEVATION_TYPE type{};
    TOKEN_ELEVATION elevation{};
    if (GetTokenInformation(token, TokenElevationType, &type, sizeof type, &size) &&
        GetTokenInformation(token, TokenElevation, &elevation, sizeof elevation, &size) &&
        GetTokenInformation(token, TokenUser, data, sizeof data, &size) &&
        ConvertSidToStringSidW(reinterpret_cast<TOKEN_USER*>(data)->User.Sid, &sid)) {
        user.sid = sid;
        LocalFree(sid);
        user.elevated = elevation.TokenIsElevated != 0;
        user.canElevate = user.elevated || type == TokenElevationTypeLimited;
    }
    CloseHandle(token);
    return user;
}

ComPtr<ITaskDefinition> definition(ITaskService* service, const wstring& sid, const wstring& exe) {
    ComPtr<ITaskDefinition> task;
    ComPtr<IRegistrationInfo> info;
    ComPtr<IPrincipal> principal;
    ComPtr<ITaskSettings> settings;
    ComPtr<ITriggerCollection> triggers;
    ComPtr<ITrigger> trigger;
    ComPtr<ILogonTrigger> logon;
    ComPtr<IActionCollection> actions;
    ComPtr<IAction> action;
    ComPtr<IExecAction> launch;
    String id(sid.c_str()), path(exe.c_str());
    if (!service || sid.empty() || exe.empty() || !id.value || !path.value || FAILED(service->NewTask(0, &task)) ||
        FAILED(task->get_RegistrationInfo(&info)) || FAILED(info->put_Author(String(L"TrayLoom"))) ||
        FAILED(info->put_Description(String(L"Start the TrayLoom taskbar monitor at sign-in for this account."))) ||
        FAILED(task->get_Principal(&principal)) || FAILED(principal->put_UserId(id)) ||
        FAILED(principal->put_LogonType(TASK_LOGON_INTERACTIVE_TOKEN)) ||
        FAILED(principal->put_RunLevel(TASK_RUNLEVEL_HIGHEST)) || FAILED(task->get_Settings(&settings)) ||
        FAILED(settings->put_DisallowStartIfOnBatteries(VARIANT_FALSE)) ||
        FAILED(settings->put_StopIfGoingOnBatteries(VARIANT_FALSE)) ||
        FAILED(settings->put_ExecutionTimeLimit(String(L"PT0S"))) ||
        FAILED(settings->put_MultipleInstances(TASK_INSTANCES_IGNORE_NEW)) || FAILED(task->get_Triggers(&triggers)) ||
        FAILED(triggers->Create(TASK_TRIGGER_LOGON, &trigger)) || FAILED(trigger.As(&logon)) ||
        FAILED(logon->put_UserId(id)) || FAILED(task->get_Actions(&actions)) ||
        FAILED(actions->Create(TASK_ACTION_EXEC, &action)) || FAILED(action.As(&launch)) ||
        FAILED(launch->put_Path(path)))
        return {};
    return task;
}

bool matches(ITaskDefinition* task, const wstring& sid, wstring& target) {
    ComPtr<IRegistrationInfo> info;
    ComPtr<IPrincipal> principal;
    ComPtr<ITriggerCollection> triggers;
    ComPtr<ITrigger> trigger;
    ComPtr<ILogonTrigger> logon;
    ComPtr<IActionCollection> actions;
    ComPtr<IAction> action;
    ComPtr<IExecAction> launch;
    String author, account, user, path, args, dir;
    TASK_RUNLEVEL_TYPE level{};
    TASK_LOGON_TYPE type{};
    LONG n{};
    if (!task || sid.empty() || FAILED(task->get_RegistrationInfo(&info)) || FAILED(info->get_Author(&author.value)) ||
        wcscmp(author.text(), L"TrayLoom") || FAILED(task->get_Principal(&principal)) ||
        FAILED(principal->get_UserId(&account.value)) || !sameUser(account.text(), sid) ||
        FAILED(principal->get_RunLevel(&level)) || level != TASK_RUNLEVEL_HIGHEST ||
        FAILED(principal->get_LogonType(&type)) || type != TASK_LOGON_INTERACTIVE_TOKEN ||
        FAILED(task->get_Triggers(&triggers)) || FAILED(triggers->get_Count(&n)) || n != 1 ||
        FAILED(triggers->get_Item(1, &trigger)) || FAILED(trigger.As(&logon)) ||
        FAILED(logon->get_UserId(&user.value)) || !sameUser(user.text(), sid) || FAILED(task->get_Actions(&actions)) ||
        FAILED(actions->get_Count(&n)) || n != 1 || FAILED(actions->get_Item(1, &action)) ||
        FAILED(action.As(&launch)) || FAILED(launch->get_Path(&path.value)) ||
        FAILED(launch->get_Arguments(&args.value)) || *args.text() ||
        FAILED(launch->get_WorkingDirectory(&dir.value)) || *dir.text())
        return false;
    target = path.text();
    auto pos = target.rfind(L'\\');
    return pos != wstring::npos && update::executableName(std::wstring_view(target).substr(pos + 1));
}

State readTask() {
    Scheduler scheduler(currentUser().sid);
    if (!scheduler.connect()) {
        State s;
        s.status = Status::Unavailable;
        return s;
    }
    return scheduler.read();
}

Result writeTask(bool enable, const wstring& requestedSid) {
    auto user = currentUser();
    if (!user.elevated || user.sid.empty() || requestedSid != user.sid)
        return Result::NotAdmin;
    if (!protectedExecutable(executablePath()))
        return Result::Unsafe;
    Scheduler scheduler(user.sid);
    if (!scheduler.connect())
        return Result::Failed;
    auto old = scheduler.read();
    if (old.status == Status::Unavailable || old.status == Status::Conflict)
        return Result::Changed;
    if (enable) {
        if (old.status == Status::On)
            return Result::Ok;
        if (!scheduler.save(old.status == Status::Off))
            return Result::Failed;
        return scheduler.read().status == Status::On ? Result::Ok : Result::Failed;
    }
    if (old.status == Status::Off)
        return Result::Ok;
    if (FAILED(scheduler.folder->DeleteTask(String(scheduler.name.c_str()), 0)))
        return Result::Failed;
    return scheduler.read().status == Status::Off ? Result::Ok : Result::Failed;
}
} // namespace trayloom::startup
