#include "paths.h"
#include "release_name.h"
#include <aclapi.h>
#include <sddl.h>
#include <shlobj.h>
#include <memory>

namespace trayloom {
namespace {
using std::wstring;
wstring known(REFKNOWNFOLDERID folder) {
    PWSTR raw{};
    if (FAILED(SHGetKnownFolderPath(folder, KF_FLAG_DONT_VERIFY, nullptr, &raw)))
        return {};
    wstring path(raw);
    CoTaskMemFree(raw);
    return path;
}

bool inProgramFiles(const wstring& exe) {
    auto root = known(FOLDERID_ProgramFiles);
    return !root.empty() && exe.size() > root.size() + 1 && exe[root.size()] == L'\\' &&
           !_wcsnicmp(exe.c_str(), root.c_str(), root.size());
}

bool trusted(PSID sid) {
    if (!sid || !IsValidSid(sid))
        return false;
    if (IsWellKnownSid(sid, WinBuiltinAdministratorsSid) || IsWellKnownSid(sid, WinLocalSystemSid))
        return true;
    // Windows Modules Installer owns Program Files on a standard Windows installation.
    PSID installer{};
    if (!ConvertStringSidToSidW(L"S-1-5-80-956008885-3418522649-1831038044-1853292631-2271478464", &installer))
        return false;
    bool match = EqualSid(sid, installer) != FALSE;
    LocalFree(installer);
    return match;
}

bool safeComponent(const wstring& path, bool directory, bool root) {
    DWORD attrs = GetFileAttributesW(path.c_str());
    if (attrs == INVALID_FILE_ATTRIBUTES || (attrs & FILE_ATTRIBUTE_REPARSE_POINT) ||
        bool(attrs & FILE_ATTRIBUTE_DIRECTORY) != directory)
        return false;
    PSID owner{};
    PACL acl{};
    PSECURITY_DESCRIPTOR sd{};
    if (GetNamedSecurityInfoW(path.c_str(), SE_FILE_OBJECT, OWNER_SECURITY_INFORMATION | DACL_SECURITY_INFORMATION,
                              &owner, nullptr, &acl, nullptr, &sd) != ERROR_SUCCESS)
        return false;
    std::unique_ptr<void, decltype(&LocalFree)> cleanup(sd, LocalFree);
    if (!trusted(owner) || !acl || !IsValidAcl(acl))
        return false;
    // Creating unrelated siblings at the volume root cannot replace an existing protected subtree.
    DWORD unsafe = WRITE_DAC | WRITE_OWNER | DELETE | FILE_DELETE_CHILD | GENERIC_WRITE | GENERIC_ALL |
                   FILE_WRITE_ATTRIBUTES | FILE_WRITE_EA;
    if (!root)
        unsafe |= FILE_WRITE_DATA | FILE_APPEND_DATA;
    for (DWORD i = 0; i < acl->AceCount; ++i) {
        void* raw{};
        if (!GetAce(acl, i, &raw))
            return false;
        auto ace = static_cast<ACCESS_ALLOWED_ACE*>(raw);
        if ((ace->Header.AceFlags & INHERIT_ONLY_ACE) || ace->Header.AceType == ACCESS_DENIED_ACE_TYPE)
            continue;
        if (ace->Header.AceType != ACCESS_ALLOWED_ACE_TYPE || ((ace->Mask & unsafe) && !trusted(&ace->SidStart)))
            return false;
    }
    return true;
}
} // namespace

wstring executablePath() {
    wstring path(32768, L'\0');
    DWORD n = GetModuleFileNameW(nullptr, path.data(), DWORD(path.size()));
    if (!n || n >= path.size())
        return {};
    path.resize(n);
    return path;
}

bool protectedExecutable(const wstring& path) {
    if (!inProgramFiles(path) || path.size() >= MAX_PATH || path[1] != L':' || path[2] != L'\\' ||
        path.find_first_of(L"%/\":", 3) != wstring::npos || GetDriveTypeW(path.substr(0, 3).c_str()) != DRIVE_FIXED ||
        !update::executableName(std::wstring_view(path).substr(path.rfind(L'\\') + 1)) ||
        !safeComponent(path.substr(0, 3), true, true))
        return false;
    for (size_t start = 3; start < path.size();) {
        auto end = path.find(L'\\', start);
        auto component = path.substr(start, end - start);
        if (component.empty() || component.back() == L'.' || component.back() == L' ')
            return false;
        if (end == wstring::npos)
            return safeComponent(path, false, false);
        if (!safeComponent(path.substr(0, end), true, false))
            return false;
        start = end + 1;
    }
    return false;
}

wstring dataPath(const wchar_t* filename) {
    auto path = executablePath();
    if (path.empty())
        return {};
    if (!inProgramFiles(path))
        return path.substr(0, path.rfind(L'\\') + 1) + filename;
    UserFileAccess access;
    if (!access)
        return {};
    auto base = known(FOLDERID_LocalAppData);
    if (base.empty())
        return {};
    base += L"\\TrayLoom";
    if (!CreateDirectoryW(base.c_str(), nullptr) && GetLastError() != ERROR_ALREADY_EXISTS)
        return {};
    return base + L"\\" + filename;
}

namespace {
// A UAC linked token may only allow identification. Build a restricted
// token locally so user-controlled files are never opened as administrator.
bool impersonateUser(HANDLE token) {
    BYTE admin[SECURITY_MAX_SID_SIZE], medium[SECURITY_MAX_SID_SIZE];
    DWORD size = sizeof admin;
    if (!CreateWellKnownSid(WinBuiltinAdministratorsSid, nullptr, admin, &size))
        return false;
    size = sizeof medium;
    if (!CreateWellKnownSid(WinMediumLabelSid, nullptr, medium, &size))
        return false;
    SID_AND_ATTRIBUTES deny{admin, 0};
    HANDLE filtered{};
    if (!CreateRestrictedToken(token, DISABLE_MAX_PRIVILEGE | LUA_TOKEN, 1, &deny, 0, nullptr, 0, nullptr, &filtered))
        return false;
    TOKEN_MANDATORY_LABEL label{{medium, SE_GROUP_INTEGRITY}};
    bool ok = SetTokenInformation(filtered, TokenIntegrityLevel, &label, sizeof(label) + size) &&
              ImpersonateLoggedOnUser(filtered);
    CloseHandle(filtered);
    return ok;
}
} // namespace

UserFileAccess::UserFileAccess() {
    HANDLE token{};
    if (!OpenProcessToken(GetCurrentProcess(), TOKEN_QUERY | TOKEN_DUPLICATE | TOKEN_ADJUST_DEFAULT | TOKEN_IMPERSONATE,
                          &token))
        return;
    DWORD bytes{};
    TOKEN_ELEVATION elevation{};
    if (GetTokenInformation(token, TokenElevation, &elevation, sizeof(elevation), &bytes)) {
        if (!elevation.TokenIsElevated)
            ready = true;
        else
            ready = impersonating = impersonateUser(token);
    }
    CloseHandle(token);
}
UserFileAccess::~UserFileAccess() {
    if (impersonating && !RevertToSelf())
        std::terminate();
}
} // namespace trayloom
