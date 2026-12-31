#include "application.h"
#include "platform/paths.h"

namespace trayloom {
void Application::changeStartup() {
    using startup::Result;
    using startup::Status;
    if (menuOpen || !fly || ui.page != Settings || Tab + ui.tab != AppearanceTab)
        return;
    const auto before = ui.logon;
    ui.error.clear();
    if (before.status == Status::Unavailable || before.status == Status::Conflict) {
        ui.logon = startup::inspect();
        return;
    }
    const auto owner = fly;
    const auto generation = visit;
    menuOpen = true;
    bool enable = before.status != Status::On;
    auto perform = [&]() {
        const bool migrate = before.status == Status::Legacy || before.status == Status::Repair;
        wstring prompt;
        if (migrate) {
            prompt = p.tr(L"检测到已有的登录启动项。", L"An existing sign-in entry was found.");
            if (!before.target.empty())
                prompt += L"\n\n" + before.target;
            if (!before.legacy.empty())
                prompt += L"\n\n" + before.legacy;
            prompt += p.tr(L"\n\n是：改用当前程序以管理员权限启动。\n否：关闭并移除上述启动项。\n取消：保持不变。",
                           L"\n\nYes — switch to this copy with administrator privileges.\nNo — remove the entries "
                           L"above.\nCancel — keep the current settings.");
        } else if (enable) {
            prompt = p.tr(L"允许 TrayLoom 在你登录 Windows "
                          L"时以管理员权限运行吗？\n\n这将为当前账户创建计划任务。以后登录时不会再次弹出 UAC。",
                          L"Start TrayLoom as administrator when you sign in?\n\nThis creates a scheduled task for "
                          L"your account. Future sign-ins will not show a UAC prompt.");
        } else {
            prompt = p.tr(L"关闭管理员自启动并删除当前账户的 TrayLoom 计划任务？",
                          L"Turn off administrator startup and remove your TrayLoom scheduled task?");
        }
        if (enable)
            prompt += L"\n\n" + executablePath();
        int choice =
            MessageBoxW(owner, prompt.c_str(), L"TrayLoom",
                        MB_ICONQUESTION | (migrate ? MB_YESNOCANCEL | MB_DEFBUTTON3 : MB_OKCANCEL | MB_DEFBUTTON2));
        if (migrate && (choice == IDYES || choice == IDNO))
            enable = choice == IDYES;
        else if (choice != IDOK)
            return Result::Cancelled;
        if (owner != fly || visit != generation)
            return Result::Cancelled;
        auto result = startup::change(owner, before, enable);
        if (result == Result::Unsafe) {
            MessageBoxW(owner,
                        p.tr(L"请将 TrayLoom.exe 放入受保护的目录（例如 C:\\Program "
                             L"Files\\TrayLoom），退出当前程序并从新位置重新打开，再操作此开关。\n\n普通用户不能拥有或"
                             L"修改程序和安装目录。原启动项已保留。",
                             L"Put TrayLoom.exe in a protected folder such as C:\\Program Files\\TrayLoom. Exit this "
                             L"copy, reopen from that folder and try again.\n\nStandard users must not own or be able "
                             L"to modify the file or folder. Existing entries were kept."),
                        L"TrayLoom", MB_OK | MB_ICONINFORMATION);
        }
        return result;
    };
    auto result = perform();
    menuOpen = false;
    if (owner != fly || generation != visit)
        return;
    ui.logon = startup::inspect();
    switch (result) {
        case Result::Ok:
            ui.error = enable ? p.tr(L"已启用，下次登录生效", L"Enabled for your next sign-in")
                              : p.tr(L"已关闭登录启动", L"Sign-in startup disabled");
            break;
        case Result::NotAdmin:
            ui.error = p.tr(L"需使用当前账户的管理员权限", L"Use an administrator account");
            break;
        case Result::Changed:
            ui.error = p.tr(L"启动项已变化，请重新检查", L"Sign-in entries changed. Review and retry.");
            break;
        case Result::LegacyLeft:
            ui.error = p.tr(L"旧启动项未移除，请检查后重试", L"Old entry remains. Review and retry.");
            break;
        case Result::Failed:
            ui.error = p.tr(L"未能确认任务状态，请检查任务计划程序", L"Check the task in Task Scheduler");
            break;
        default:
            break;
    }
}
} // namespace trayloom
