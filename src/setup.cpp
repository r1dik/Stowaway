// Installing for this Windows account, starting with Windows, and taking it all away again.
#include "common.h"

static const wchar_t runKey[] = L"Software\\Microsoft\\Windows\\CurrentVersion\\Run";
static const wchar_t appKey[] = L"Software\\Microsoft\\Windows\\CurrentVersion\\Uninstall\\Stowaway";

static Str folder(REFKNOWNFOLDERID id) { PWSTR p = nullptr; Str s; if (SUCCEEDED(SHGetKnownFolderPath(id, KF_FLAG_CREATE, nullptr, &p))) s = p; CoTaskMemFree(p); return s; }
Str selfExe() { wchar_t p[2048]; GetModuleFileNameW(nullptr, p, 2048); return p; }
Str homeDir() {
#ifdef STOWAWAY_TEST
    if (!env(L"STOWAWAY_HOME").empty()) return env(L"STOWAWAY_HOME");
#endif
    return folder(FOLDERID_LocalAppData) + L"\\Stowaway";
}
static Str programDir() { return folder(FOLDERID_LocalAppData) + L"\\Programs\\Stowaway"; }
Str installedExe() { return programDir() + L"\\Stowaway.exe"; }
static Str startLink() { return folder(FOLDERID_Programs) + L"\\Stowaway.lnk"; }

bool startsWithWindows() { return !regText(HKEY_CURRENT_USER, runKey, L"Stowaway").empty(); }
void startWithWindows(bool on) {
    HKEY k; if (RegCreateKeyExW(HKEY_CURRENT_USER, runKey, 0, nullptr, 0, KEY_WRITE, nullptr, &k, nullptr)) return;
    Str v = L"\"" + (isFile(installedExe()) ? installedExe() : selfExe()) + L"\" /start";
    if (on) RegSetValueExW(k, L"Stowaway", 0, REG_SZ, (BYTE*)v.c_str(), (DWORD)(v.size() + 1) * 2); else RegDeleteValueW(k, L"Stowaway");
    RegCloseKey(k);
}

static bool run(const Str& exe, const Str& args) {
    Str cmd = L"\"" + exe + L"\" " + args; STARTUPINFOW s = {}; s.cb = sizeof s; PROCESS_INFORMATION i;
    if (!CreateProcessW(exe.c_str(), &cmd[0], nullptr, nullptr, FALSE, 0, nullptr, dirName(exe).c_str(), &s, &i)) return false;
    CloseHandle(i.hThread); CloseHandle(i.hProcess); return true;
}

bool install(bool startup) {
    Str to = installedExe(); std::string me;
    CreateDirectoryW((folder(FOLDERID_LocalAppData) + L"\\Programs").c_str(), nullptr); CreateDirectoryW(programDir().c_str(), nullptr);
    if (!readFile(selfExe(), me, 64 << 20)) return false;
    bool ok = false;
    for (int i = 0; i < 40 && !ok; i++) { // an older one may still be on its way out
        HANDLE f = CreateFileW(to.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, 0, nullptr); DWORD n = 0;
        if (f == INVALID_HANDLE_VALUE) { Sleep(100); if (i == 15) { DeleteFileW((to + L".old").c_str()); MoveFileW(to.c_str(), (to + L".old").c_str()); } continue; } // still in use: it can be moved aside all the same
        ok = WriteFile(f, me.data(), (DWORD)me.size(), &n, nullptr) && n == me.size(); CloseHandle(f);
        if (!ok) break;
    }
    if (!ok) return false;
    IShellLinkW* l = nullptr; IPersistFile* p = nullptr;
    if (SUCCEEDED(CoCreateInstance(CLSID_ShellLink, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&l)))) {
        l->SetPath(to.c_str()); l->SetWorkingDirectory(programDir().c_str()); l->SetDescription(L"Boxes for the desktop");
        if (SUCCEEDED(l->QueryInterface(IID_PPV_ARGS(&p)))) { p->Save(startLink().c_str(), TRUE); p->Release(); }
        l->Release();
    }
    HKEY k;
    if (!RegCreateKeyExW(HKEY_CURRENT_USER, appKey, 0, nullptr, 0, KEY_WRITE, nullptr, &k, nullptr)) {
        auto set = [&](const wchar_t* n, const Str& v) { RegSetValueExW(k, n, 0, REG_SZ, (BYTE*)v.c_str(), (DWORD)(v.size() + 1) * 2); };
        set(L"DisplayName", L"Stowaway"); set(L"DisplayVersion", VERSION); set(L"DisplayIcon", to); set(L"InstallLocation", programDir()); set(L"UninstallString", L"\"" + to + L"\" /remove");
        DWORD one = 1, kb = (DWORD)(me.size() / 1024);
        RegSetValueExW(k, L"NoModify", 0, REG_DWORD, (BYTE*)&one, 4); RegSetValueExW(k, L"NoRepair", 0, REG_DWORD, (BYTE*)&one, 4); RegSetValueExW(k, L"EstimatedSize", 0, REG_DWORD, (BYTE*)&kb, 4);
        RegCloseKey(k);
    }
    startWithWindows(startup);
    return true;
}

void beginRemove() { run(selfExe(), L"/remove"); }

// "/remove" asks, stops the boxes and tidies up. The last step, deleting the program itself, is done
// by a copy in the temp folder, since a running program can't delete itself.
int removeMain(const wchar_t* arg) {
    CoInitialize(nullptr);
    if (arg && *arg) {
        for (int i = 0; i < 50 && isFile(installedExe()); i++) { if (DeleteFileW(installedExe().c_str())) break; Sleep(200); }
        DeleteFileW((installedExe() + L".old").c_str()); RemoveDirectoryW(programDir().c_str());
        return 0;
    }
    bool quiet = false;
#ifdef STOWAWAY_TEST
    quiet = !env(L"STOWAWAY_QUIET").empty();
#endif
    int a = quiet ? IDYES : MessageBoxW(nullptr, L"Remove Stowaway?\n\nYour normal desktop comes back with everything on it. No file, game or folder of yours is touched.\n\nYes: remove it and forget the boxes.\nNo: remove it, but keep the boxes in case you come back.", L"Stowaway", MB_YESNOCANCEL | MB_ICONQUESTION | MB_SETFOREGROUND);
    if (a == IDCANCEL) return 0;
    for (int i = 0; i < 50; i++) { HWND w = FindWindowW(L"StowawayMain", nullptr); if (!w) break; if (i == 0) PostMessageW(w, WM_STOP, 0, 0); Sleep(100); }
    showDesktopIcons(true);
    startWithWindows(false);
    RegDeleteKeyW(HKEY_CURRENT_USER, appKey);
    DeleteFileW(startLink().c_str());
    if (a == IDYES) {
        Str h = homeDir(); WIN32_FIND_DATAW d; HANDLE f = FindFirstFileW((h + L"\\layout*.txt*").c_str(), &d);
        if (f != INVALID_HANDLE_VALUE) { do DeleteFileW((h + L"\\" + d.cFileName).c_str()); while (FindNextFileW(f, &d)); FindClose(f); }
        DeleteFileW((h + L"\\update\\Stowaway.exe").c_str()); RemoveDirectoryW((h + L"\\update").c_str());
        RemoveDirectoryW(h.c_str());
    }
    if (isFile(installedExe())) {
        wchar_t t[MAX_PATH]; GetTempPathW(MAX_PATH, t); Str copy = Str(t) + L"stowaway-removing.exe";
        if (CopyFileW(selfExe().c_str(), copy.c_str(), FALSE)) run(copy, L"/remove last");
    }
    if (!quiet) MessageBoxW(nullptr, L"Stowaway is gone, and your normal desktop is back.", L"Stowaway", MB_OK | MB_ICONINFORMATION | MB_SETFOREGROUND);
    return 0;
}

void darkMenus() { // follow Windows' dark mode; there is no documented call for menus
    if (HMODULE u = LoadLibraryExW(L"uxtheme.dll", nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32)) {
        typedef int (WINAPI* Mode)(int); typedef LONG (WINAPI* Ver)(OSVERSIONINFOW*);
        OSVERSIONINFOW v = {}; v.dwOSVersionInfoSize = sizeof v;
        Ver ver = (Ver)(void*)GetProcAddress(GetModuleHandleW(L"ntdll.dll"), "RtlGetVersion");
        Mode mode = (Mode)(void*)GetProcAddress(u, MAKEINTRESOURCEA(135));
        if (ver && !ver(&v) && v.dwBuildNumber >= 18362 && mode) mode(1);
    }
}

// ---- the desktop itself

static BOOL CALLBACK holdsView(HWND h, LPARAM l) {
    if (HWND v = FindWindowExW(h, nullptr, L"SHELLDLL_DefView", nullptr)) {
        wchar_t c[16]; GetClassNameW(h, c, 16);
        if (!wcscmp(c, L"WorkerW") || !wcscmp(c, L"Progman")) { Desk* d = (Desk*)l; d->top = h; d->view = v; return FALSE; }
    }
    return TRUE;
}
Desk findDesk() {
    Desk d = {}; EnumWindows(holdsView, (LPARAM)&d);
    if (d.view) d.list = FindWindowExW(d.view, nullptr, L"SysListView32", nullptr);
    else d.top = FindWindowW(L"Progman", nullptr);
    if (d.top) d.tid = GetWindowThreadProcessId(d.top, &d.pid);
    return d;
}
void showDesktopIcons(bool on) {
    Desk d = findDesk(); if (!d.list) return;
    if (on && regNum(HKEY_CURRENT_USER, L"Software\\Microsoft\\Windows\\CurrentVersion\\Explorer\\Advanced", L"HideIcons", 0)) return; // they were off before us
    ShowWindowAsync(d.list, on ? SW_SHOWNA : SW_HIDE);
}
