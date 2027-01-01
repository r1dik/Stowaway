// The space check: each game with its size, its drive and when it was last played. It runs in the
// short-lived second copy, so the boxes don't carry it along, and it only shows things.
#include "draw.h"
#include <commctrl.h>
#include <algorithm>
#include <math.h>

struct Row { Found f; wchar_t drive; long long size; }; // size: -1 still being counted, -2 can't be known
enum { WM_LOOKED = WM_APP + 1, WM_COUNTED, S_DRIVE = 20, S_LIST, S_SAYS, S_NOTE };
static std::vector<Row> rows; static std::vector<int> view;
static HWND wnd, drives, list, says, note; static int dpi = 96, by = 1; static bool backwards, done, steamKnows; static std::vector<wchar_t> letters;
static std::function<std::vector<Found>()> lookNow; static LONG stop;
static int S(double v) { return (int)floor(v * dpi / 96 + .5); }

static long long folderSize(const Str& dir, int deep = 0) { // -2 when a part of it can't be seen
    WIN32_FIND_DATAW d; HANDLE h = FindFirstFileExW((dir + L"\\*").c_str(), FindExInfoBasic, &d, FindExSearchNameMatch, nullptr, FIND_FIRST_EX_LARGE_FETCH);
    if (h == INVALID_HANDLE_VALUE) return -2;
    long long sum = 0;
    do {
        if (stop || deep > 60) { sum = -2; break; }
        if (!wcscmp(d.cFileName, L".") || !wcscmp(d.cFileName, L"..") || (d.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT && d.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY)) continue;
        if (!(d.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY)) { sum += (long long)((ULONGLONG)d.nFileSizeHigh << 32 | d.nFileSizeLow); continue; }
        long long in = folderSize(dir + L"\\" + d.cFileName, deep + 1); if (in < 0) { sum = -2; break; }
        sum += in;
    } while (FindNextFileW(h, &d));
    FindClose(h); return sum;
}
static DWORD WINAPI look(void*) {
    CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
    std::vector<Found>* v = new std::vector<Found>(lookNow()); Strs dirs; std::vector<int> need;
    for (size_t n = 0; n < v->size(); n++) if ((*v)[n].size <= 0) { need.push_back((int)n); dirs.push_back((*v)[n].dir); }
    PostMessageW(wnd, WM_LOOKED, 0, (LPARAM)v);
    SetThreadPriority(GetCurrentThread(), THREAD_MODE_BACKGROUND_BEGIN); // what no shop says is added up from the files, when nothing else needs the disk
    for (size_t n = 0; n < need.size() && !stop; n++) { long long s = dirs[n].empty() ? -2 : folderSize(dirs[n]); PostMessageW(wnd, WM_COUNTED, need[n], (LPARAM)new long long(s)); }
    CoUninitialize(); return 0;
}

static Str bytes(long long n) { wchar_t t[40] = L""; StrFormatByteSizeW(n, t, 40); return t; }
static Str shopOf(const Row& r) { for (auto& s : shopNames) if (r.f.shop == s[0]) return r.f.shop == L"other" ? L"Other" : s[1]; return r.f.shop; }
static Str cell(const Row& r, int col) {
    switch (col) {
    case 0: return r.f.name;
    case 1: return r.size == -1 ? L"counting..." : r.size < 0 ? L"not known" : bytes(r.size);
    case 2: return r.drive ? Str(1, r.drive) + L":" : L"not known";
    case 3: return r.f.last ? agoText(r.f.last, nowSeconds()) : r.f.shop == L"steam" && steamKnows ? L"no play recorded" : L"not known";
    default: return shopOf(r);
    }
}
static void sortView() {
    view.clear(); int pick = (int)SendMessageW(drives, CB_GETCURSEL, 0, 0); wchar_t only = pick > 0 && pick <= (int)letters.size() ? letters[pick - 1] : 0;
    for (size_t n = 0; n < rows.size(); n++) if (!only || rows[n].drive == only) view.push_back((int)n);
    auto name = [](const Row& a, const Row& b) { return StrCmpLogicalW(a.f.name.c_str(), b.f.name.c_str()); };
    std::stable_sort(view.begin(), view.end(), [&](int x, int y) {
        const Row &a = rows[x], &b = rows[y]; long long d = 0;
        if (by == 1) { if ((a.size < 0) != (b.size < 0)) return b.size < 0; d = a.size < b.size ? 1 : a.size > b.size ? -1 : 0; } // the largest first; what isn't known always comes last
        if (by == 2) d = a.drive - b.drive;
        if (by == 3) { bool u = !a.f.last && !(a.f.shop == L"steam" && steamKnows), w = !b.f.last && !(b.f.shop == L"steam" && steamKnows); if (u != w) return w; d = a.f.last < b.f.last ? -1 : a.f.last > b.f.last ? 1 : 0; } // longest ago first
        if (by == 4) d = shopOf(a).compare(shopOf(b));
        if (by == 0) d = name(a, b);
        if (backwards) d = -d;
        return d ? d < 0 : name(a, b) < 0;
    });
    HWND head = ListView_GetHeader(list); for (int k = 0; k < 5; k++) { HDITEMW i = {}; i.mask = HDI_FORMAT; Header_GetItem(head, k, &i); i.fmt &= ~(HDF_SORTUP | HDF_SORTDOWN); if (k == by) i.fmt |= (k == 1) != backwards ? HDF_SORTDOWN : HDF_SORTUP; Header_SetItem(head, k, &i); }
    ListView_SetItemCountEx(list, (int)view.size(), LVSICF_NOSCROLL); InvalidateRect(list, nullptr, FALSE);
    long long sum = 0; int open = 0, unknown = 0; for (int n : view) { if (rows[n].size >= 0) sum += rows[n].size; else if (rows[n].size == -1) open++; else unknown++; }
    Str t = num((long long)view.size()) + (view.size() == 1 ? L" game, " : L" games, ") + bytes(sum) + (open ? L" so far, still counting " + num(open) : L"") + (unknown ? L" and " + num(unknown) + L" of a size that isn't known" : L"");
    SetWindowTextW(says, done ? t.c_str() : L"Looking through your games...");
}
static void fillDrives() {
    if (SendMessageW(drives, CB_GETDROPPEDSTATE, 0, 0)) return; // not while someone is choosing
    int was = std::max(0, (int)SendMessageW(drives, CB_GETCURSEL, 0, 0)); SendMessageW(drives, CB_RESETCONTENT, 0, 0); SendMessageW(drives, CB_ADDSTRING, 0, (LPARAM)L"All drives");
    for (wchar_t c : letters) {
        long long sum = 0; int n = 0; for (auto& r : rows) if (r.drive == c) { n++; if (r.size > 0) sum += r.size; }
        ULARGE_INTEGER free_ = {}; Str t = Str(1, c) + L":   " + bytes(sum) + L" in " + num(n) + (n == 1 ? L" game" : L" games"); if (GetDiskFreeSpaceExW((Str(1, c) + L":\\").c_str(), &free_, nullptr, nullptr)) t += L", " + bytes((long long)free_.QuadPart) + L" free";
        SendMessageW(drives, CB_ADDSTRING, 0, (LPARAM)t.c_str());
    }
    SendMessageW(drives, CB_SETCURSEL, was <= (int)letters.size() ? was : 0, 0);
}
static void place() {
    RECT r; GetClientRect(wnd, &r); int w = r.right, h = r.bottom, m = S(14);
    MoveWindow(drives, m, S(12), std::min(S(360), w - 2 * m), S(300), TRUE); MoveWindow(list, m, S(48), w - 2 * m, std::max(S(40), h - S(48) - S(58)), TRUE);
    MoveWindow(says, m, h - S(50), w - 2 * m, S(18), TRUE); MoveWindow(note, m, h - S(28), w - 2 * m, S(18), TRUE);
    int wide_[] = {0, 100, 56, 130, 70}, left = w - 2 * m - GetSystemMetricsForDpi(SM_CXVSCROLL, dpi) - S(6); for (int k = 1; k < 5; k++) { ListView_SetColumnWidth(list, k, S(wide_[k])); left -= S(wide_[k]); }
    ListView_SetColumnWidth(list, 0, std::max(S(120), left));
}
static void fonts() { for (HWND c : {drives, list, says, note}) SendMessageW(c, WM_SETFONT, (WPARAM)fontOf(S(12), FW_NORMAL), TRUE); }

static LRESULT CALLBACK spaceProc(HWND h, UINT m, WPARAM w, LPARAM l) {
    switch (m) {
    case WM_SIZE: if (list) place(); return 0;
    case WM_GETMINMAXINFO: ((MINMAXINFO*)l)->ptMinTrackSize = {S(480), S(300)}; return 0;
    case WM_DPICHANGED: { dpi = HIWORD(w); RECT* r = (RECT*)l; fonts(); SetWindowPos(h, nullptr, r->left, r->top, r->right - r->left, r->bottom - r->top, SWP_NOZORDER | SWP_NOACTIVATE); place(); return 0; }
    case WM_CTLCOLORSTATIC: SetBkMode((HDC)w, TRANSPARENT); if ((HWND)l == note) SetTextColor((HDC)w, GetSysColor(COLOR_GRAYTEXT)); return (LRESULT)GetSysColorBrush(COLOR_WINDOW);
    case WM_COMMAND: if (LOWORD(w) == IDCANCEL) DestroyWindow(h); if (LOWORD(w) == S_DRIVE && HIWORD(w) == CBN_SELCHANGE) sortView(); return 0;
    case WM_NOTIFY: {
        NMHDR* n = (NMHDR*)l; if (n->hwndFrom != list) break;
        if (n->code == LVN_GETDISPINFOW) { LVITEMW& i = ((NMLVDISPINFOW*)l)->item; if (i.mask & LVIF_TEXT && i.iItem >= 0 && i.iItem < (int)view.size()) lstrcpynW(i.pszText, cell(rows[view[i.iItem]], i.iSubItem).c_str(), i.cchTextMax); return 0; }
        if (n->code == LVN_COLUMNCLICK) { int c = ((NMLISTVIEW*)l)->iSubItem; backwards = c == by && !backwards; by = c; sortView(); if (!view.empty()) ListView_EnsureVisible(list, 0, FALSE); return 0; }
        break; }
    case WM_LOOKED: {
        std::vector<Found>* v = (std::vector<Found>*)l; rows.clear(); letters.clear();
        for (auto& f : *v) { wchar_t c = f.dir.size() > 1 && f.dir[1] == ':' ? (wchar_t)towupper(f.dir[0]) : 0; rows.push_back({f, c, f.size > 0 ? f.size : -1}); steamKnows |= f.shop == L"steam" && f.last; if (c && std::find(letters.begin(), letters.end(), c) == letters.end()) letters.push_back(c); }
        delete v; std::sort(letters.begin(), letters.end()); done = true; fillDrives(); sortView(); return 0; }
    case WM_COUNTED: { long long* s = (long long*)l; if (w < rows.size()) rows[w].size = *s; delete s; fillDrives(); sortView(); return 0; }
    case WM_DESTROY: InterlockedExchange(&stop, 1); PostQuitMessage(0); return 0;
    }
    return DefWindowProcW(h, m, w, l);
}

void spaceWindow(POINT at, std::function<std::vector<Found>()> games) {
    lookNow = games; HINSTANCE inst = GetModuleHandleW(nullptr); INITCOMMONCONTROLSEX x = {sizeof x, ICC_LISTVIEW_CLASSES}; InitCommonControlsEx(&x);
    WNDCLASSW c = {}; c.hInstance = inst; c.lpfnWndProc = spaceProc; c.lpszClassName = L"StowawaySpace"; c.hCursor = LoadCursor(nullptr, IDC_ARROW); c.hbrBackground = (HBRUSH)(COLOR_WINDOW + 1); c.hIcon = LoadIconW(inst, MAKEINTRESOURCEW(1)); RegisterClassW(&c);
    MONITORINFO mi = {sizeof mi}; HMONITOR mon = MonitorFromPoint(at, MONITOR_DEFAULTTONEAREST); GetMonitorInfoW(mon, &mi);
    wnd = CreateWindowExW(0, L"StowawaySpace", L"Space check", WS_OVERLAPPEDWINDOW, mi.rcWork.left, mi.rcWork.top, 100, 100, nullptr, nullptr, inst, nullptr); if (!wnd) return;
    dpi = GetDpiForWindow(wnd); int w = std::min<int>(S(680), mi.rcWork.right - mi.rcWork.left), h = std::min<int>(S(560), mi.rcWork.bottom - mi.rcWork.top);
    auto make = [&](const wchar_t* k, const wchar_t* t, DWORD s, int id, DWORD ex = 0) { return CreateWindowExW(ex, k, t, WS_CHILD | WS_VISIBLE | s, 0, 0, 10, 10, wnd, (HMENU)(INT_PTR)id, inst, nullptr); };
    drives = make(L"COMBOBOX", L"", CBS_DROPDOWNLIST | WS_VSCROLL | WS_TABSTOP, S_DRIVE); says = make(L"STATIC", L"", SS_LEFT | SS_NOPREFIX, S_SAYS); note = make(L"STATIC", L"This only shows things. To remove a game, use the shop it came from.", SS_LEFT | SS_NOPREFIX, S_NOTE);
    HWND v = make(WC_LISTVIEWW, L"", LVS_REPORT | LVS_OWNERDATA | LVS_SINGLESEL | LVS_SHOWSELALWAYS | WS_TABSTOP, S_LIST, WS_EX_CLIENTEDGE); ListView_SetExtendedListViewStyle(v, LVS_EX_FULLROWSELECT | LVS_EX_DOUBLEBUFFER | LVS_EX_LABELTIP);
    const wchar_t* heads[] = {L"Game", L"Size", L"Drive", L"Last played", L"From"}; for (int k = 0; k < 5; k++) { LVCOLUMNW i = {}; i.mask = LVCF_TEXT | LVCF_WIDTH | LVCF_FMT; i.fmt = k == 1 ? LVCFMT_RIGHT : LVCFMT_LEFT; i.cx = 80; i.pszText = (wchar_t*)heads[k]; SendMessageW(v, LVM_INSERTCOLUMNW, k, (LPARAM)&i); }
    list = v; fonts(); fillDrives(); sortView();
    SetWindowPos(wnd, nullptr, (mi.rcWork.left + mi.rcWork.right - w) / 2, (mi.rcWork.top + mi.rcWork.bottom - h) / 2, w, h, SWP_NOZORDER); place();
    ShowWindow(wnd, SW_SHOW); SetForegroundWindow(wnd); SetFocus(list);
    CloseHandle(CreateThread(nullptr, 0, look, nullptr, 0, nullptr));
    MSG m; while (GetMessageW(&m, nullptr, 0, 0) > 0) if (!IsDialogMessageW(wnd, &m)) { TranslateMessage(&m); DispatchMessageW(&m); }
}
