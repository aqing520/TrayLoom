#include "application.h"
#include "platform/process.h"

namespace trayloom {
void Application::processAction(int id) {
    if (!fly || menuOpen || ui.table || paused || !hasRanking(ui.page))
        return;
    auto live = [&]() -> const Frame* {
        auto frame = cache.get(ui.page);
        return frame && frame->visit == visit && frame->ranking == ui.page && !frame->rankWarming && !frame->paused
                   ? frame
                   : nullptr;
    };
    auto frame = live();
    if (!frame)
        return;
    auto selected = ui.selectedProcess;
    ui.selectedProcess = {};
    ui.focus = None;
    InvalidateRect(fly, nullptr, FALSE);
    if (id == EndProcess) {
        if (!selected.pid ||
            std::none_of(frame->top.begin(), frame->top.end(), [&](const Process& row) { return row.find(selected); }))
            return;
        auto result = endProcess(selected);
        if (result == EndResult::Requested || result == EndResult::Gone) {
            ++visit;
            request();
            return;
        }
        menuOpen = true;
        MessageBoxW(fly,
                    result == EndResult::Blocked
                        ? p.tr(L"无法结束此进程。它受保护、属于其他用户或权限不足。",
                               L"This process is protected, belongs to another user, or access was denied.")
                        : p.tr(L"无法结束此进程。", L"Could not end this process."),
                    L"TrayLoom", MB_OK | MB_ICONWARNING);
        menuOpen = false;
        return;
    }

    auto index = size_t(id - ProcessRow);
    if (index >= frame->top.size())
        return;
    // The nested menu loop can replace the frame. Keep the original PID mapping.
    const auto row = frame->top[index];
    if (row.members.empty() || row.members.front().id != ui.paintedRows[index] || row.find(selected))
        return;
    auto target = row.members.front().id;
    if (row.members.size() > 1) {
        int choice = choose(id, processOptions(row, ui.page, frame->networkRank, p));
        if (choice < 0 || size_t(choice) >= row.members.size())
            return;
        target = row.members[choice].id;
    }
    frame = live();
    if (frame && std::any_of(frame->top.begin(), frame->top.end(),
                             [&](const Process& current) { return current.find(target); })) {
        ui.selectedProcess = target;
        InvalidateRect(fly, nullptr, FALSE);
    }
}
} // namespace trayloom
