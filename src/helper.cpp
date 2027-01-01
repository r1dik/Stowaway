// The short-lived second copy: pictures, right-click menus, opening things, looking for games.
// Icon and menu add-ons of other programs get loaded here and leave with it.
#include "common.h"
#include <shobjidl.h>
#include <commctrl.h>
#include <commoncontrols.h>
#include <wincodec.h>
#include <algorithm>

template <class T> struct Com {
    T* p = nullptr;
    ~Com() { if (p) p->Release(); }
    T** operator&() { return &p; }
    T* operator->() { return p; }
    explicit operator bool() const { return p != nullptr; }
};

static Job* job;
static Strs input() { return split(Str((wchar_t*)((BYTE*)job + job->inOff), job->inLen), '\n'); }
static void answer(int code) { AllowSetForegroundWindow(ASFW_ANY); PostMessageW(job->main, WM_JOB, job->id, code); }
static void output(const Str& s) {
    size_t n = std::min<size_t>(s.size(), job->outMax);
    memcpy((BYTE*)job + job->outOff, s.data(), n * sizeof(wchar_t));
    job->outLen = (DWORD)n;
}

// ---- pictures

static bool drawnPicture(const Str& path, Slot& s) { // a .png that a game brings along, read by Windows' own decoder: Explorer shows a paper with a picture on it when previews are off
    Com<IWICImagingFactory> w; Com<IWICBitmapDecoder> d; Com<IWICBitmapFrameDecode> f; Com<IWICBitmapScaler> z; Com<IWICFormatConverter> c; UINT x = 0, y = 0;
    if (FAILED(CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&w))) || FAILED(w->CreateDecoderFromFilename(path.c_str(), nullptr, GENERIC_READ, WICDecodeMetadataCacheOnDemand, &d)) || FAILED(d->GetFrame(0, &f)) || FAILED(f->GetSize(&x, &y)) || !x || !y || x > 4096 || y > 4096) return false;
    UINT most = std::max(x, y), px = (UINT)s.px, tw = std::max(1u, x * px / most), th = std::max(1u, y * px / most);
    if (FAILED(w->CreateFormatConverter(&c)) || FAILED(c->Initialize(f.p, GUID_WICPixelFormat32bppPBGRA, WICBitmapDitherTypeNone, nullptr, 0, WICBitmapPaletteTypeCustom))) return false;
    if (FAILED(w->CreateBitmapScaler(&z)) || FAILED(z->Initialize(c.p, tw, th, WICBitmapInterpolationModeFant)) || FAILED(z->CopyPixels(nullptr, tw * 4, tw * th * 4, (BYTE*)job + s.off))) return false;
    s.w = tw; s.h = th; return true;
}
static bool picture(const Str& path, Slot& s) {
    if (ends(path, L".png") && has(lower(path), L"\\content\\") && drawnPicture(path, s)) return true;
    Com<IShellItemImageFactory> f; HBITMAP bmp = nullptr;
    if (FAILED(SHCreateItemFromParsingName(path.c_str(), nullptr, IID_PPV_ARGS(&f)))) return false;
    DWORD at = GetFileAttributesW(path.c_str()); // a file that is only online keeps its plain icon, so nothing gets downloaded for a picture
    bool online = at != INVALID_FILE_ATTRIBUTES && at & (0x00400000 | FILE_ATTRIBUTE_OFFLINE);
    if (FAILED(f->GetImage({s.px, s.px}, online ? SIIGBF_ICONONLY : SIIGBF_RESIZETOFIT, &bmp)) || !bmp) return false;
    BITMAP b; bool ok = GetObjectW(bmp, sizeof b, &b) && b.bmWidth > 0 && b.bmHeight != 0 && b.bmWidth <= s.px && abs(b.bmHeight) <= s.px;
    uint32_t* px = (uint32_t*)((BYTE*)job + s.off);
    if (ok) {
        s.w = b.bmWidth; s.h = abs(b.bmHeight);
        BITMAPINFO i = {}; i.bmiHeader.biSize = sizeof i.bmiHeader; i.bmiHeader.biWidth = s.w; i.bmiHeader.biHeight = -s.h; i.bmiHeader.biPlanes = 1; i.bmiHeader.biBitCount = 32;
        HDC dc = GetDC(nullptr); ok = GetDIBits(dc, bmp, 0, s.h, px, &i, DIB_RGB_COLORS) == s.h; ReleaseDC(nullptr, dc);
    }
    DeleteObject(bmp);
    if (!ok) return false;
    bool any = false, straight = false; int n = s.w * s.h;
    for (int k = 0; k < n; k++) {
        uint32_t c = px[k], a = c >> 24;
        any |= a != 0; straight |= (c & 255) > a || (c >> 8 & 255) > a || (c >> 16 & 255) > a;
    }
    if (any && starts(path, L"shell:") && s.w == s.h && s.w > 1 && s.w * 5 < s.px * 4) { // apps come with a small picture only: as large as the others, then
        std::vector<uint32_t> was(px, px + n); int from = s.w, to = s.px; s.w = s.h = to;
        for (int y = 0; y < to; y++) for (int x = 0; x < to; x++) {
            int fx = x * (from - 1) * 256 / (to - 1), fy = y * (from - 1) * 256 / (to - 1), x0 = fx >> 8, y0 = fy >> 8, x1 = std::min(x0 + 1, from - 1), y1 = std::min(y0 + 1, from - 1); uint32_t o = 0; fx &= 255; fy &= 255;
            for (int k = 0; k < 32; k += 8) { auto at_ = [&](int u, int v) { return (int)(was[v * from + u] >> k & 255); }; o |= (uint32_t)((at_(x0, y0) * (256 - fx) + at_(x1, y0) * fx) * (256 - fy) + (at_(x0, y1) * (256 - fx) + at_(x1, y1) * fx) * fy + 32768 >> 16) << k; }
            px[y * to + x] = o;
        }
        n = to * to;
    }
    if (!any) for (int k = 0; k < n; k++) px[k] |= 0xFF000000;
    else if (straight) for (int k = 0; k < n; k++) {
        uint32_t c = px[k], a = c >> 24;
        px[k] = a << 24 | ((c >> 16 & 255) * a / 255) << 16 | ((c >> 8 & 255) * a / 255) << 8 | (c & 255) * a / 255;
    }
    return true;
}

static bool plainPicture(const Str& path, Slot& s) { // the ordinary one for its kind, when its own can't be had
    Str name = path.find(L"://") != Str::npos || starts(path, L"shell:") || baseName(path).empty() ? L"x.exe" : baseName(path);
    SHFILEINFOW i = {}; Com<IImageList> all; HICON icon = nullptr;
    if (!SHGetFileInfoW(name.c_str(), FILE_ATTRIBUTE_NORMAL, &i, sizeof i, SHGFI_SYSICONINDEX | SHGFI_USEFILEATTRIBUTES) || FAILED(SHGetImageList(s.px > 48 ? SHIL_JUMBO : SHIL_EXTRALARGE, IID_IImageList, (void**)&all)) || FAILED(all->GetIcon(i.iIcon, ILD_TRANSPARENT, &icon)) || !icon) return false;
    BITMAPINFO b = {}; b.bmiHeader.biSize = sizeof b.bmiHeader; b.bmiHeader.biWidth = s.px; b.bmiHeader.biHeight = -s.px; b.bmiHeader.biPlanes = 1; b.bmiHeader.biBitCount = 32; void* px = nullptr;
    HDC dc = CreateCompatibleDC(nullptr); HBITMAP bmp = CreateDIBSection(dc, &b, DIB_RGB_COLORS, &px, nullptr, 0); bool ok = false;
    if (bmp) { HGDIOBJ was = SelectObject(dc, bmp); ok = DrawIconEx(dc, 0, 0, icon, s.px, s.px, 0, nullptr, DI_NORMAL) != 0; GdiFlush(); if (ok) { memcpy((BYTE*)job + s.off, px, (size_t)s.px * s.px * 4); s.w = s.h = s.px; } SelectObject(dc, was); DeleteObject(bmp); }
    DeleteDC(dc); DestroyIcon(icon); return ok;
}
static void icons() {
    Strs in = input(); Slot* s = (Slot*)((BYTE*)job + job->slotOff);
    for (DWORD i = 0; i < job->slots && i < in.size(); i++) {
        if (s[i].state != 0) continue;
        InterlockedExchange(&s[i].state, 1);
        bool ok = picture(in[i], s[i]) || plainPicture(in[i], s[i]);
        InterlockedExchange(&s[i].state, ok ? 2 : 3);
    }
}

// ---- looking at the desktop and the shops

static bool readLink(const Str& lnk, Str& target, Str& args, Str* icon = nullptr) {
    Com<IShellLinkW> l; Com<IPersistFile> f;
    if (FAILED(CoCreateInstance(CLSID_ShellLink, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&l))) || FAILED(l->QueryInterface(IID_PPV_ARGS(&f))) || FAILED(f->Load(lnk.c_str(), STGM_READ | STGM_SHARE_DENY_NONE))) return false;
    wchar_t p[2048] = L"", e[4096] = L"";
    if (l->GetPath(p, 2048, nullptr, SLGP_RAWPATH) == S_OK && p[0]) { ExpandEnvironmentStringsW(p, e, 4096); target = e; }
    else {
        PIDLIST_ABSOLUTE id = nullptr; PWSTR n = nullptr;
        if (l->GetIDList(&id) == S_OK && id) {
            if (SUCCEEDED(SHGetNameFromIDList(id, SIGDN_DESKTOPABSOLUTEPARSING, &n))) { target = n; CoTaskMemFree(n); }
            CoTaskMemFree(id);
        }
    }
    if (SUCCEEDED(l->GetArguments(p, 2048))) args = p;
    int n = 0; if (icon && SUCCEEDED(l->GetIconLocation(p, 2048, &n))) { ExpandEnvironmentStringsW(p, e, 4096); *icon = e; }
    return true;
}
static Str readUrl(const Str& path, const wchar_t* key = L"URL=") {
    std::string t; if (!readFile(path, t, 1 << 16)) return L"";
    if (t.size() > 2 && t[0] == '\xFF' && t[1] == '\xFE') t = utf8(Str((wchar_t*)(t.data() + 2), t.size() / 2 - 1));
    for (auto& l : split(wide(t), '\n')) if (starts(l, key)) return trim(l.substr(wcslen(key)));
    return L"";
}
static void startMenu(const Str& dir, int deep, Strs& out) {
    WIN32_FIND_DATAW d; HANDLE h = FindFirstFileW((dir + L"\\*").c_str(), &d);
    if (h == INVALID_HANDLE_VALUE) return;
    do {
        Str n = d.cFileName, p = dir + L"\\" + n;
        if (d.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) { if (n != L"." && n != L".." && deep < 4) startMenu(p, deep + 1, out); }
        else if (ends(n, L".lnk") && out.size() < 2000) { Str t, a; if (readLink(p, t, a) && !t.empty()) out.push_back(p + L"\t" + t); }
    } while (FindNextFileW(h, &d));
    FindClose(h);
}
static Str knownFolder(REFKNOWNFOLDERID id) { PWSTR p = nullptr; Str s; if (SUCCEEDED(SHGetKnownFolderPath(id, 0, nullptr, &p))) s = p; CoTaskMemFree(p); return s; }

static void scan() {
    if (job->flags & 2) SetPriorityClass(GetCurrentProcess(), PROCESS_MODE_BACKGROUND_BEGIN); // disk and processor both come last
    std::vector<Found> known; Strs desk, links;
    for (auto& l : input()) {
        Strs f = split(l, '\t');
        if (f[0] == L"known" && f.size() > 2) known.push_back({unescape(f[1]), L"", L"", L"", unescape(f[2]), L"", {}});
        if (f[0] == L"desk" && f.size() > 2) desk.push_back(l);
        if (f[0] == L"link" && f.size() > 1) links.push_back(f[1]);
    }
    Strs menu;
    if (!(job->flags & 1)) { startMenu(knownFolder(FOLDERID_Programs), 0, menu); startMenu(knownFolder(FOLDERID_CommonPrograms), 0, menu); }
    std::vector<Found> games = findGames(menu, known);
    Strs played = playedGames();
    Str out;
    for (auto& g : games) { Str tags; for (auto& t : g.tags) tags += (tags.empty() ? L"" : L"|") + t; out += L"game\t" + escape(g.key) + L"\t" + g.shop + L"\t" + escape(g.name) + L"\t" + escape(g.run) + L"\t" + escape(g.icon) + L"\t" + escape(g.dir) + L"\t" + tags + L"\t" + num(g.last) + L"\n"; }
    Strs others;
    for (auto& l : desk) {
        Strs f = split(l, '\t'); Str path = unescape(f[2]), target, args, icon; bool folder = false;
        if (ends(path, L".lnk")) { readLink(path, target, args, &icon); folder = target.size() > 2 && target[1] == ':' && isDir(target); }
        else if (ends(path, L".url")) { target = readUrl(path); icon = readUrl(path, L"IconFile="); }
        else { target = path; folder = isDir(path); }
        Sorted s = sortOf(path, target, args, folder, games, played, icon);
        if (s.key.empty() && (ends(path, L".lnk") || ends(path, L".url"))) { // for the report: what kind of thing it points at, not where
            Str n = baseName(path), low = lower(target), to; n = plain(n.substr(0, n.size() - 4)); size_t colon = target.find(':');
            if (target.empty()) to = L"nothing that can be read"; else if (starts(low, L"http")) to = L"a web page"; else if (target.size() > 2 && target[1] == ':') to = isDir(target) ? L"a folder" : baseName(target) + (has(low, L"\\windowsapps\\") ? L" of a Windows app" : L""); else if (target.find('!') != Str::npos) to = L"the app " + target.substr(target.find_last_of('\\') + 1); else if (colon != Str::npos && colon) to = L"an address of the kind " + target.substr(0, std::min<size_t>(80, target.find('?'))); else to = L"something else (" + target.substr(0, 40) + L")";
            for (auto& g : games) if (!n.empty() && plain(g.name) == n) to += L"; A GAME FROM " + g.shop + L" HAS THE SAME NAME";
            others.push_back(L"  " + baseName(path) + L": " + to);
        }
        out += L"desk\t" + f[1] + L"\t" + s.kind + L"\t" + escape(s.key) + L"\t" + num(s.dead) + L"\t" + s.shop + L"\t" + escape(s.play) + L"\n";
    }
    for (auto& l : links) out += L"link\t" + l + L"\t" + num(isGone(unescape(l))) + L"\n";
    if (!others.empty()) seen.notes.push_back(L"Shortcuts that belong to no game found here:"); seen.notes.insert(seen.notes.end(), others.begin(), others.end());
    for (auto& n : seen.notes) out += L"note\t" + escape(n) + L"\n";
    output(out + L"end\n");
}

static void space() {
    std::vector<Found> known; std::vector<std::pair<Str, long long>> last;
    for (auto& l : input()) { Strs f = split(l, '\t'); if (f[0] == L"known" && f.size() > 2) known.push_back({unescape(f[1]), L"", L"", L"", unescape(f[2]), L"", {}}); if (f[0] == L"last" && f.size() > 2) last.push_back({unescape(f[1]), _wtoi64(f[2].c_str())}); }
    spaceWindow({job->x, job->y}, [known, last] {
        Strs menu; startMenu(knownFolder(FOLDERID_Programs), 0, menu); startMenu(knownFolder(FOLDERID_CommonPrograms), 0, menu);
        std::vector<Found> v = findGames(menu, known); auto times = playedTimes();
        for (auto& g : v) { for (auto& x : last) if (x.first == g.key) g.last = std::max(g.last, x.second); for (auto& p : times) if (!g.dir.empty() && inside(p.exe, g.dir)) g.last = std::max(g.last, p.at); }
        return v;
    });
}

// ---- the right-click menu that Windows itself makes

static IContextMenu2* cm2; static IContextMenu3* cm3;
static LRESULT CALLBACK helperProc(HWND h, UINT m, WPARAM w, LPARAM l) {
    if (cm3 && (m == WM_INITMENUPOPUP || m == WM_DRAWITEM || m == WM_MEASUREITEM || m == WM_MENUCHAR)) { LRESULT r = 0; if (SUCCEEDED(cm3->HandleMenuMsg2(m, w, l, &r))) return m == WM_MENUCHAR ? r : 0; }
    else if (cm2 && (m == WM_INITMENUPOPUP || m == WM_DRAWITEM || m == WM_MEASUREITEM)) { cm2->HandleMenuMsg(m, w, l); return 0; }
    return DefWindowProcW(h, m, w, l);
}
static HWND helperWindow() {
    WNDCLASSW c = {}; c.lpfnWndProc = helperProc; c.hInstance = GetModuleHandleW(nullptr); c.lpszClassName = L"StowawayHelper"; c.hCursor = LoadCursor(nullptr, IDC_ARROW);
    RegisterClassW(&c);
    return CreateWindowExW(WS_EX_TOOLWINDOW, c.lpszClassName, L"Stowaway", WS_POPUP, job->x, job->y, 1, 1, nullptr, nullptr, c.hInstance, nullptr);
}
static BOOL CALLBACK anyWindow(HWND h, LPARAM l) {
    DWORD pid; GetWindowThreadProcessId(h, &pid);
    if (pid == GetCurrentProcessId() && IsWindowVisible(h)) { *(bool*)l = true; return FALSE; }
    return TRUE;
}
static LONG busy_, usual; static IUnknown* hold; // Windows' own way to say that something still runs in here, like copying files
static void countWork() { if (!hold && SUCCEEDED(SHCreateThreadRef(&busy_, &hold))) { SHSetThreadRef(hold); SHSetInstanceExplorer(hold); } usual = busy_; }
static ULONGLONG moved() { IO_COUNTERS c = {}; GetProcessIoCounters(GetCurrentProcess(), &c); return c.ReadTransferCount + c.WriteTransferCount + c.OtherTransferCount; }
static void pumpUntilQuiet(int least) { // a Properties window lives as long as this process does
    DWORD quiet = GetTickCount(), live = quiet; ULONGLONG was = moved();
    for (;;) {
        MSG m; while (PeekMessageW(&m, nullptr, 0, 0, PM_REMOVE)) { TranslateMessage(&m); DispatchMessageW(&m); }
        DWORD now = GetTickCount(); if (ULONGLONG n = moved(); n != was) { was = n; live = now; }
        bool any = busy_ > usual && now - live < 20000; // some add-ons never say that they are done
        if (!any) EnumWindows(anyWindow, (LPARAM)&any);
        if (any) quiet = now;
        if (now - quiet > (DWORD)least) return;
        MsgWaitForMultipleObjects(0, nullptr, FALSE, 200, QS_ALLINPUT);
    }
}

static void menu() {
    HWND w = helperWindow(); countWork();
    std::vector<PIDLIST_ABSOLUTE> ids; Strs boxes; bool link = false, loose = false;
    for (auto& l : input()) {
        Strs f = split(l, '\t');
        if (f[0] == L"path" && f.size() > 1) { PIDLIST_ABSOLUTE p = nullptr; if (SUCCEEDED(SHParseDisplayName(unescape(f[1]).c_str(), nullptr, &p, 0, nullptr))) ids.push_back(p); }
        if (f[0] == L"box" && f.size() > 2) boxes.push_back(f[1] + L"\t" + unescape(f[2]));
        if (f[0] == L"link") link = true;
        if (f[0] == L"loose") loose = true;
    }
    Com<IContextMenu> cm;
    if (!ids.empty()) {
        Com<IShellFolder> parent; LPCITEMIDLIST child = nullptr; bool together = true;
        for (size_t i = 1; i < ids.size(); i++) { PIDLIST_ABSOLUTE a = ILClone(ids[0]), b = ILClone(ids[i]); ILRemoveLastID(a); ILRemoveLastID(b); together &= !!ILIsEqual(a, b); CoTaskMemFree(a); CoTaskMemFree(b); }
        if (together && SUCCEEDED(SHBindToParent(ids[0], IID_PPV_ARGS(&parent), &child))) {
            std::vector<LPCITEMIDLIST> kids; for (auto p : ids) kids.push_back(ILFindLastID(p));
            parent->GetUIObjectOf(w, (UINT)kids.size(), kids.data(), IID_IContextMenu, nullptr, (void**)&cm);
        } else {
            Com<IShellItemArray> all;
            if (SUCCEEDED(SHCreateShellItemArrayFromIDLists((UINT)ids.size(), (LPCITEMIDLIST*)ids.data(), &all))) all->BindToHandler(nullptr, BHID_SFUIObject, IID_PPV_ARGS(&cm));
        }
    }
    HMENU m = CreatePopupMenu(), to = CreatePopupMenu();
    if (cm) {
        cm->QueryInterface(IID_PPV_ARGS(&cm2)); cm->QueryInterface(IID_PPV_ARGS(&cm3));
        cm->QueryContextMenu(m, 0, 1, 0x6FFF, CMF_NORMAL | CMF_CANRENAME | CMF_ITEMMENU | (GetKeyState(VK_SHIFT) < 0 ? CMF_EXTENDEDVERBS : 0));
    }
    int at = 0;
    for (auto& b : boxes) { Strs f = split(b, '\t'); Str t; for (wchar_t c : f[1]) { t += c; if (c == '&') t += c; } AppendMenuW(to, MF_STRING, 0x7000 + AskMoveTo + _wtoi(f[0].c_str()), t.c_str()); }
    // Our own lines go right under Open.
    if (GetMenuItemCount(m)) at = 1;
    if (loose) { AppendMenuW(to, MF_SEPARATOR, 0, nullptr); AppendMenuW(to, MF_STRING, 0x7000 + AskLoose, L"No box, loose on the desktop"); }
    InsertMenuW(m, at++, MF_BYPOSITION | MF_POPUP | MF_STRING, (UINT_PTR)to, L"Move to box");
    if (link) { InsertMenuW(m, at++, MF_BYPOSITION | MF_STRING, 0x7000 + AskTakeOut, L"Take out of this box (the real one stays where it is)"); InsertMenuW(m, at++, MF_BYPOSITION | MF_STRING, 0x7000 + AskRename, L"Change the name shown here"); }
    InsertMenuW(m, at++, MF_BYPOSITION | MF_SEPARATOR, 0, nullptr);
    SetForegroundWindow(w);
    int cmd = TrackPopupMenuEx(m, TPM_RETURNCMD | TPM_RIGHTBUTTON, job->x, job->y, w, nullptr);
    if (cmd >= 0x7000) answer(cmd - 0x7000);
    else if (cmd > 0 && cm) {
        wchar_t verb[80] = L"";
        cm->GetCommandString(cmd - 1, GCS_VERBW, nullptr, (LPSTR)verb, 80);
        if (same(verb, L"rename")) answer(AskRename);
        else {
            answer(same(verb, L"open") || same(verb, L"runas") ? AskOpened : 0);
            CMINVOKECOMMANDINFOEX i = {}; i.cbSize = sizeof i; i.fMask = CMIC_MASK_UNICODE | CMIC_MASK_PTINVOKE | CMIC_MASK_NOASYNC; i.hwnd = w; i.nShow = SW_SHOWNORMAL;
            i.lpVerb = MAKEINTRESOURCEA(cmd - 1); i.lpVerbW = MAKEINTRESOURCEW(cmd - 1); i.ptInvoke = {job->x, job->y};
            if (GetKeyState(VK_SHIFT) < 0) i.fMask |= CMIC_MASK_SHIFT_DOWN;
            if (GetKeyState(VK_CONTROL) < 0) i.fMask |= CMIC_MASK_CONTROL_DOWN;
            usual = busy_; cm->InvokeCommand((CMINVOKECOMMANDINFO*)&i); OleFlushClipboard();
            pumpUntilQuiet(3000);
            OleFlushClipboard(); // what Copy and Cut put there has to outlive this process
        }
    } else answer(0);
}

static void open() {
    HWND w = helperWindow(); countWork();
    for (auto& path : input()) {
        if (path.empty()) continue;
        SHELLEXECUTEINFOW e = {}; e.cbSize = sizeof e; e.hwnd = w; e.nShow = SW_SHOWNORMAL; e.fMask = SEE_MASK_NOASYNC;
        Str dir = path.size() > 2 && path[1] == ':' ? dirName(path) : L"";
        PIDLIST_ABSOLUTE id = nullptr;
        if (starts(path, L"::{") && SUCCEEDED(SHParseDisplayName(path.c_str(), nullptr, &id, 0, nullptr))) { e.fMask |= SEE_MASK_INVOKEIDLIST; e.lpIDList = id; }
        else { e.lpFile = path.c_str(); if (!dir.empty()) e.lpDirectory = dir.c_str(); }
        ShellExecuteExW(&e);
        CoTaskMemFree(id);
    }
    pumpUntilQuiet(500);
}

static void rename() { // through Windows, so Ctrl+Z in Explorer undoes it
    Strs in = input(); if (in.size() < 2) return;
    Com<IFileOperation> op; Com<IShellItem> it;
    if (FAILED(CoCreateInstance(CLSID_FileOperation, nullptr, CLSCTX_ALL, IID_PPV_ARGS(&op))) || FAILED(SHCreateItemFromParsingName(in[0].c_str(), nullptr, IID_PPV_ARGS(&it)))) return;
    op->SetOperationFlags(FOF_ALLOWUNDO | FOFX_ADDUNDORECORD);
    if (SUCCEEDED(op->RenameItem(it.p, in[1].c_str(), nullptr))) op->PerformOperations();
}

static void pick() {
    HWND w = helperWindow(); SetForegroundWindow(w);
    Com<IFileOpenDialog> d; Com<IShellItem> it; PWSTR p = nullptr;
    if (FAILED(CoCreateInstance(CLSID_FileOpenDialog, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&d)))) return;
    d->SetOptions(FOS_PICKFOLDERS | FOS_FORCEFILESYSTEM); d->SetTitle(L"Which folder should the box show?");
    if (d->Show(w) == S_OK && d->GetResult(&it) == S_OK && it->GetDisplayName(SIGDN_FILESYSPATH, &p) == S_OK) output(p);
    CoTaskMemFree(p);
}

int helperMain(const wchar_t* arg) {
    HANDLE map = (HANDLE)(ULONG_PTR)_wcstoui64(arg, nullptr, 10);
    job = (Job*)MapViewOfFile(map, FILE_MAP_ALL_ACCESS, 0, 0, 0);
    if (!job || job->magic != 0x42425543) return 2;
    SetHandleInformation(map, HANDLE_FLAG_INHERIT, 0);
    SetErrorMode(SEM_FAILCRITICALERRORS | SEM_NOGPFAULTERRORBOX);
    if (FAILED(OleInitialize(nullptr))) return 3;
    if (job->kind == JobMenu) darkMenus();
    switch (job->kind) {
        case JobIcons: icons(); break;
        case JobScan: scan(); break;
        case JobMenu: menu(); break;
        case JobOpen: open(); break;
        case JobRename: rename(); break;
        case JobPick: pick(); break;
        case JobUpdate: checkForUpdate(helperWindow()); break;
        case JobSpace: space(); break;
        case JobNews: output(newsText()); break;
    }
    // Leaving without OleUninitialize on purpose: add-ons that misbehave while closing can't hold things up.
    ExitProcess(0);
}

// The guard does nothing but wait. If the boxes ever stop without saying goodbye, it brings
// Windows' own icons back, so nobody is left with an empty desktop.
int guardMain(const wchar_t* arg) {
    HANDLE p = (HANDLE)(ULONG_PTR)_wcstoui64(arg, nullptr, 10);
    SetHandleInformation(p, HANDLE_FLAG_INHERIT, 0);
    ULONGLONG start = GetTickCount64(); DWORD code = 1;
    SetProcessWorkingSetSize(GetCurrentProcess(), (SIZE_T)-1, (SIZE_T)-1);
    WaitForSingleObject(p, INFINITE);
    GetExitCodeProcess(p, &code);
    if (code == 0) return 0;
    showDesktopIcons(true);
    if (GetTickCount64() - start > 60000) {
        Str cmd = L"\"" + selfExe() + L"\" /start"; STARTUPINFOW s = {}; s.cb = sizeof s; PROCESS_INFORMATION i;
        if (CreateProcessW(nullptr, &cmd[0], nullptr, nullptr, FALSE, 0, nullptr, nullptr, &s, &i)) { CloseHandle(i.hThread); CloseHandle(i.hProcess); }
    }
    return 0;
}
