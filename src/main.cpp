// The boxes themselves. One process, one thread, no timers while nothing happens.
#include "draw.h"
#include <algorithm>
#include <math.h>
#include <ole2.h>
#include <shobjidl.h>
#include <shellscalingapi.h>

enum { T_SAVE = 1, T_DESK, T_SHOP, T_SCREENS, T_FIND, T_FADE, T_OPEN, T_SHUT, T_ICONS, T_LIFT, T_LOOK, T_UP, T_EARLY, T_FOLD, T_TRAY, T_PLAYED, T_NEWS };
static const double TITLE = 30, PAD = 8, REACH = 8;
static const uint32_t palette[] = {0x6C8CFF, 0x35C7B0, 0xF2B134, 0xF2726B, 0xA889F5, 0x72C86B, 0xEC7FB4, 0xA6ADBB};
static const wchar_t* const colorNames[] = {L"Blue", L"Teal", L"Amber", L"Coral", L"Violet", L"Green", L"Pink", L"Grey"};

#ifdef STOWAWAY_TEST
enum { SHOPWAIT = 1500 };
#else
enum { SHOPWAIT = 15000 }; // a shop writes its lists many times while it installs something
#endif

static Layout L;
static std::vector<Mon> mons;
static HWND mainWnd;
static HINSTANCE inst;
static Desk desk;
static bool hidden, iconsAway, wereHidden, looked, ending;
static int fade = 255, fadeTo = 255;
static UINT taskbarMade;
static Str userDesk, sharedDesk;
static bool showExt = false, showHiddenFiles = false;

static int D(const Box& b, double v) { return (int)floor(v * b.dpi / 96 + .5); }
static void arrange();
static void paint(Box& b);
static void changed() { SetTimer(mainWnd, T_SAVE, 1000, nullptr); }
static Str layoutPath() { return homeDir() + L"\\layout.txt"; }

static int localDay() { FILETIME t, l; GetSystemTimeAsFileTime(&t); SYSTEMTIME s, z; FileTimeToSystemTime(&t, &s); SystemTimeToTzSpecificLocalTime(nullptr, &s, &z); SystemTimeToFileTime(&z, &l); return (int)((((ULONGLONG)l.dwHighDateTime << 32) | l.dwLowDateTime) / 864000000000ULL); }
static bool filed; // the layout on the disk has boxes that were put somewhere
static void keepCopy() { // the first time each day: how the layout was before anything changed, kept for a week of use
    int d = localDay(); if (L.copied == d || !filed) return;
    if (CopyFileW(layoutPath().c_str(), (homeDir() + L"\\layout-" + num(d % 7) + L".txt").c_str(), FALSE)) L.copied = d;
}
static void save() {
    KillTimer(mainWnd, T_SAVE); keepCopy();
    if (saveText(layoutPath(), writeLayout(L))) { filed = false; for (auto b : L.boxes) filed |= !b->mon.empty(); }
}
struct Kept { Str path; FILETIME at; int why; }; // why: 1 before going back to an earlier one, 2 before starting over
static std::vector<Kept> keptLayouts() { // the newest first
    std::vector<Kept> v; WIN32_FIND_DATAW d; Str h = homeDir() + L"\\"; HANDLE f = FindFirstFileW((h + L"layout-*.txt").c_str(), &d); if (f == INVALID_HANDLE_VALUE) return v;
    do if (!same(d.cFileName, L"layout-damaged.txt")) v.push_back({h + d.cFileName, d.ftLastWriteTime, starts(d.cFileName, L"layout-back-") ? 1 : same(d.cFileName, L"layout-before.txt") ? 2 : 0}); while (FindNextFileW(f, &d));
    FindClose(f); std::sort(v.begin(), v.end(), [](const Kept& a, const Kept& b) { return CompareFileTime(&a.at, &b.at) > 0; }); return v;
}
static void load() {
    std::string t; Str h = homeDir(); CreateDirectoryW(h.c_str(), nullptr);
    for (int k = 0; k < 20 && isFile(layoutPath()) && !readFile(layoutPath(), t); k++) Sleep(100); // someone else is reading it, like a virus scanner
    if (readFile(layoutPath(), t) && readLayout(wide(t), L)) {
        for (auto b : L.boxes) filed |= !b->mon.empty();
        if (filed) CopyFileW(layoutPath().c_str(), (h + L"\\layout-last.txt").c_str(), FALSE); // in case a layout is ever spoiled
        keepCopy(); return;
    }
    if (isFile(layoutPath())) CopyFileW(layoutPath().c_str(), (h + L"\\layout-damaged.txt").c_str(), FALSE);
    for (auto& k : keptLayouts()) if (!k.why && readFile(k.path, t) && readLayout(wide(t), L)) return;
    L.clear(); L.rest();
}

// ---- items

static Str pathOf(const Item& i) {
    if (i.kind == 'D') return userDesk + L"\\" + i.id;
    if (i.kind == 'P') return sharedDesk + L"\\" + i.id;
    return i.kind == 'G' ? i.run : i.id;
}
static bool plainLink(const Str& n) { return ends(n, L".lnk") || ends(n, L".url") || ends(n, L".appref-ms"); }
static Str labelOf(const Item& i) {
    if (!i.name.empty()) return i.name;
    Str n = baseName(i.id); size_t dot = n.find_last_of('.');
    if (!i.folder && dot != Str::npos && dot > 0 && (plainLink(n) || !showExt)) n.resize(dot);
    return n;
}
static Str keyOf(const Item& i) { return Str(1, i.kind) + lower(i.id); }
static bool find(const Str& key, Box** box, int* at) {
    for (auto b : L.boxes) if (b->kind != 'F') for (size_t n = 0; n < b->items.size(); n++) if (keyOf(b->items[n]) == key) { *box = b; *at = (int)n; return true; }
    return false;
}
static int cellW(); static void byUse(); static void played();
static int colsOf(const Box& b) { return std::max(1, std::max(1, (int)(b.rc.right - b.rc.left) - 2 * (b.kind == 'O' ? 0 : D(b, PAD))) / D(b, cellW())); }
static std::vector<int> shown(const Box& b) { return orderOf(b, b.recent ? colsOf(b) : 0); } // the ones that are really there, in order

// ---- work for the other process

struct Running { DWORD id; HANDLE map, proc; Job* job; std::function<void(Running&)> done; ULONGLONG limit; };
static std::vector<Running> jobs;
static DWORD nextJob = 1;
static bool drag_();
struct Asked { DWORD id; int box; Strs keys; };
static std::vector<Asked> asked; // menus that are open

static DWORD startJob(DWORD kind, const Str& in, const std::vector<int>& slots, DWORD outMax, POINT at, DWORD flags, DWORD limitMs, std::function<void(Running&)> done) {
    size_t slotOff = (sizeof(Job) + 15) & ~15u, inOff = slotOff + slots.size() * sizeof(Slot), outOff = inOff + in.size() * 2, size = (outOff + outMax * 2 + 63) & ~63u;
    std::vector<DWORD> offs; for (int p : slots) { offs.push_back((DWORD)size); size += (size_t)p * p * 4; }
    SECURITY_ATTRIBUTES sa = {sizeof sa, nullptr, TRUE};
    HANDLE map = CreateFileMappingW(INVALID_HANDLE_VALUE, &sa, PAGE_READWRITE, 0, (DWORD)size, nullptr);
    Job* j = map ? (Job*)MapViewOfFile(map, FILE_MAP_ALL_ACCESS, 0, 0, 0) : nullptr;
    if (!j) { if (map) CloseHandle(map); return 0; }
    DWORD id = nextJob++;
    *j = {0x42425543, kind, (DWORD)size, id, mainWnd, at.x, at.y, flags, (DWORD)inOff, (DWORD)in.size(), (DWORD)outOff, outMax, 0, (DWORD)slots.size(), (DWORD)slotOff};
    memcpy((BYTE*)j + inOff, in.data(), in.size() * 2);
    for (size_t i = 0; i < slots.size(); i++) ((Slot*)((BYTE*)j + slotOff))[i] = {slots[i], 0, 0, 0, offs[i]};
    Str cmd = L"\"" + selfExe() + L"\" /helper " + num((long long)(ULONG_PTR)map);
    STARTUPINFOW s = {}; s.cb = sizeof s; PROCESS_INFORMATION p = {};
    AllowSetForegroundWindow(ASFW_ANY);
    if (!CreateProcessW(nullptr, &cmd[0], nullptr, nullptr, TRUE, 0, nullptr, nullptr, &s, &p)) { UnmapViewOfFile(j); CloseHandle(map); return 0; }
    CloseHandle(p.hThread);
    SetHandleInformation(map, HANDLE_FLAG_INHERIT, 0);
    if (!done) { UnmapViewOfFile(j); CloseHandle(map); CloseHandle(p.hProcess); return id; }
    jobs.push_back({id, map, p.hProcess, j, done, limitMs ? GetTickCount64() + limitMs : 0});
    return id;
}
static void finish(size_t n) {
    Running r = jobs[n]; jobs.erase(jobs.begin() + n);
    r.done(r);
    UnmapViewOfFile(r.job); CloseHandle(r.map); CloseHandle(r.proc);
}

// ---- pictures of the items

static bool drawing;
static void askIcons() {
    if (drawing || ending) return;
    Str in; std::vector<int> slots; struct Want { int box; Str key; }; std::vector<Want> want; size_t bytes = 0;
    for (auto b : L.boxes) for (auto& i : b->items) {
        int px = D(*b, L.icon);
        if (!i.here || i.askedPx == px || want.size() >= 60 || bytes > (6 << 20)) continue;
        i.askedPx = px; bytes += px * px * 4;
        want.push_back({b->id, keyOf(i)}); slots.push_back(px);
        in += (in.empty() && want.size() == 1 ? L"" : L"\n") + (i.kind == 'G' && !i.icon.empty() ? i.icon : pathOf(i));
    }
    if (want.empty()) return;
    drawing = startJob(JobIcons, in, slots, 0, {}, 0, 20000, [want](Running& r) {
        drawing = false; Slot* s = (Slot*)((BYTE*)r.job + r.job->slotOff); bool left = false; size_t got = 0;
        for (size_t n = 0; n < want.size(); n++) got += s[n].state != 0;
        for (size_t n = 0; n < want.size(); n++) {
            Box* b = L.byId(want[n].box); if (!b) { Box* o; int at; if (!find(want[n].key, &o, &at)) continue; b = o; }
            for (auto& i : b->items) if (keyOf(i) == want[n].key) {
                if (s[n].state == 2 && s[n].w > 0 && s[n].h > 0 && s[n].w <= s[n].px && s[n].h <= s[n].px) { i.w = s[n].w; i.h = s[n].h; uint32_t* p = (uint32_t*)((BYTE*)r.job + s[n].off); i.px.assign(p, p + i.w * i.h); }
                else if (s[n].state == 0 && got) { i.askedPx = 0; left = true; } // the one before it got stuck; try the rest again
            }
        }
        for (auto b : L.boxes) paint(*b);
        (void)left; SetTimer(mainWnd, T_ICONS, 50, nullptr); // there may be more
    }) != 0;
}

// ---- what is on the desktop, and which games there are

static const wchar_t* const special[][3] = { // Windows' own icons, shown when Windows would show them
    {L"::{645FF040-5081-101B-9F08-00AA002F954E}", L"Recycle Bin", L"on"}, {L"::{20D04FE0-3AEA-1069-A2D8-08002B30309D}", L"This PC", L""},
    {L"::{59031A47-3F72-44A7-89C5-5595FE6B30EE}", L"My files", L""}, {L"::{F02C1A0D-BE21-4350-88B0-7367FC96EF3C}", L"Network", L""}, {L"::{5399E694-6CE5-4D6C-8FCE-1D8870FDCBA0}", L"Control Panel", L""}};
static const wchar_t advanced[] = L"Software\\Microsoft\\Windows\\CurrentVersion\\Explorer\\Advanced";

struct Entry { Str name; bool folder; };
static bool listFolder(const Str& dir, std::vector<Entry>& out) {
    WIN32_FIND_DATAW d; HANDLE h = FindFirstFileExW((dir + L"\\*").c_str(), FindExInfoBasic, &d, FindExSearchNameMatch, nullptr, 0);
    if (h == INVALID_HANDLE_VALUE) return GetLastError() == ERROR_FILE_NOT_FOUND;
    do {
        Str n = d.cFileName;
        if (n == L"." || n == L".." || (d.dwFileAttributes & FILE_ATTRIBUTE_SYSTEM && d.dwFileAttributes & FILE_ATTRIBUTE_HIDDEN) || (d.dwFileAttributes & FILE_ATTRIBUTE_HIDDEN && !showHiddenFiles)) continue;
        out.push_back({n, (d.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) != 0});
    } while (FindNextFileW(h, &d));
    bool ok = GetLastError() == ERROR_NO_MORE_FILES; FindClose(h);
    return ok;
}
static bool listDesk(std::vector<std::pair<Str, Sorted>>& out) {
    std::vector<Entry> a, b;
    if (!listFolder(userDesk, a)) return false;
    if (!sharedDesk.empty()) listFolder(sharedDesk, b);
    auto add = [&](wchar_t k, const Entry& e) { out.push_back({Str(1, k) + L"\t" + e.name, {}}); out.back().second.kind = L""; };
    for (auto& s : special) if (!regNum(HKEY_CURRENT_USER, L"Software\\Microsoft\\Windows\\CurrentVersion\\Explorer\\HideDesktopIcons\\NewStartPanel", s[0] + 2, s[2][0] ? 0 : 1)) add('S', {s[0], false});
    for (auto& e : a) add('D', e);
    for (auto& e : b) add('P', e);
    // Folders are known already, without asking the helper.
    for (auto x : L.boxes) if (x->kind != 'F') for (auto& i : x->items) {
        for (auto& e : a) if (i.kind == 'D' && same(e.name, i.id)) i.folder = e.folder;
        for (auto& e : b) if (i.kind == 'P' && same(e.name, i.id)) i.folder = e.folder;
        if (i.kind == 'S') for (auto& s : special) if (same(i.id, s[0]) && i.name.empty()) i.name = s[1];
    }
    return true;
}

static RECT monRect(int m) { return mons[m].work; }
static int mainMon() { for (size_t i = 0; i < mons.size(); i++) if (mons[i].primary) return (int)i; return 0; }
static int cellW() { return L.icon + 38; }
static int cellH() { return L.icon + 48; }

static void fit(Box& b) { // just large enough for its icons
    int n = (int)shown(b).size(), cols = b.w > 60 && !b.mon.empty() ? std::max(1, (int)((b.w - 2 * PAD) / cellW())) : n > 15 ? 6 : n > 8 ? 5 : 4;
    int rows = std::max(1, (n + cols - 1) / cols);
    if (b.mon.empty()) rows = std::min(rows, 4);
    b.w = cols * cellW() + 2 * PAD; b.h = rows * cellH() + TITLE + 2 * PAD - 2;
}
static bool counted;        // the first look is done, so it's known how much goes in each box
static void settle() { // finds a free spot for boxes that have no place yet
    bool any = false; if (!counted) return;
    for (auto b : L.boxes) any |= b->mon.empty();
    if (!any || mons.empty()) return;
    int m = mainMon(); std::vector<RECT> taken;
    placeAll(L, mons, TITLE);
    for (auto b : L.boxes) if (!b->mon.empty() && b->wnd) taken.push_back(b->rc);
    for (auto b : L.boxes) if (b->mon.empty()) {
        if (b->kind != 'O') fit(*b);
        const Mon& at = mons[m]; double s = at.dpi / 96.0;
        RECT r = freeSpot(taken, monRect(m), (int)(b->w * s + .5), (int)(b->h * s + .5), (int)(12 * s));
        keepPlace(*b, r, at, false); taken.push_back(r);
    }
    changed();
}

static bool scanning, scanAgain;
static std::vector<std::pair<Str, int>> kinds; static Strs kindMenu, lookNotes; // lookNotes: what the last look at the shops could read, for the report
static bool lookFailed;
static void readFolderBoxes();
static bool early; // the first look takes long, so the boxes were shown before it was done
static int newKind; // a box for a kind of game that was just made and has nothing in it yet
static void scan(bool now_) { // now_: someone is waiting for it, so not in the background
    std::vector<std::pair<Str, Sorted>> now;
    showExt = !regNum(HKEY_CURRENT_USER, advanced, L"HideFileExt", 1); showHiddenFiles = regNum(HKEY_CURRENT_USER, advanced, L"Hidden", 2) == 1;
    if (!listDesk(now)) { SetTimer(mainWnd, T_DESK, 5000, nullptr); return; } // not there right now; keep what is known
    if (looked) { sortDesktop(L, now, {}, false, today()); listDesk(now = {}); arrange(); } // show new files at once, sort them in a moment
    if (scanning) { scanAgain = true; return; }
    Str in;
    for (auto& n : now) { Item i; i.kind = n.first[0]; i.id = n.first.substr(2); if (i.kind == 'S') in += L"desk\t" + escape(n.first) + L"\t" + escape(i.id) + L"\n"; else in += L"desk\t" + escape(n.first) + L"\t" + escape(pathOf(i)) + L"\n"; }
    for (auto b : L.boxes) if (b->kind != 'F') for (auto& i : b->items) if (i.kind == 'L') in += L"link\t" + escape(i.id) + L"\n"; // looked at by the helper: a drive may have to wake up first
    for (auto b : L.boxes) for (auto& i : b->items) if (i.kind == 'G' && !i.icon.empty()) in += L"known\t" + escape(i.id) + L"\t" + escape(i.icon) + L"\n";
    scanning = startJob(JobScan, in, {}, 1 << 21, {}, (looked && !now_ ? 2 : 0), 300000, [now](Running& r) { // a drive that was asleep takes its time
        scanning = false; Strs notes;
        Str out((wchar_t*)((BYTE*)r.job + r.job->outOff), r.job->outLen); auto then = now; std::vector<Found> games; bool whole = false;
        for (auto& line : split(out, '\n')) {
            Strs f = split(line, '\t');
            if (f[0] == L"end") whole = true;
            if (f[0] == L"link" && f.size() > 2) { Str id = unescape(f[1]); for (auto b : L.boxes) for (auto& i : b->items) if (i.kind == 'L' && i.id == id) i.dead = f[2] == L"1"; }
            if (f[0] == L"note" && f.size() > 1) notes.push_back(unescape(f[1]));
            if (f[0] == L"game" && f.size() > 6) games.push_back({unescape(f[1]), f[2], unescape(f[3]), unescape(f[4]), unescape(f[5]), unescape(f[6]), f.size() > 7 && !f[7].empty() ? split(f[7], '|') : Strs(), {}, f.size() > 8 ? _wtoi64(f[8].c_str()) : 0});
            if (f[0] == L"desk" && f.size() > 5) { Str t = unescape(f[1]); for (auto& n : then) if (n.first == t) n.second = {f[2], unescape(f[3]), f[4] == L"1", f[5], f.size() > 6 ? unescape(f[6]) : L""}; }
        }
        if (whole) { // how many games there are of each kind, for the menu
            kinds.clear(); lookNotes = notes;
            for (auto& g : games) for (auto& t : g.tags) { bool have = false; for (auto& k : kinds) if (k.first == t) { k.second++; have = true; } if (!have) kinds.push_back({t, 1}); }
        }
        lookFailed = !whole;
        sortDesktop(L, then, games, whole, today());
        if (early) { early = false; for (auto b : L.boxes) if (b->kind != 'O') b->mon.clear(); } // now it is known how much goes in each
        looked = counted = true;
        if (Box* b = L.byId(newKind)) if (!shown(*b).empty()) b->mon.clear(); // now its size is known
        if (whole) newKind = 0;
        std::vector<std::pair<Str, Sorted>> names; listDesk(names);
        settle(); arrange(); played(); changed();
        if (scanAgain) { scanAgain = false; SetTimer(mainWnd, T_DESK, 200, nullptr); }
    }) != 0;
    if (!scanning && !looked) { sortDesktop(L, now, {}, false, today()); looked = counted = true; settle(); arrange(); }
}

static void readFolderBox(Box& b) {
    std::vector<Entry> e; bool ok = listFolder(b.path, e); if (!ok) e.clear();
    std::sort(e.begin(), e.end(), [](const Entry& a, const Entry& c) { return a.folder != c.folder ? a.folder : StrCmpLogicalW(a.name.c_str(), c.name.c_str()) < 0; });
    if (e.size() > 600) e.resize(600);
    std::vector<Item> old = std::move(b.items); b.items.clear();
    for (auto& x : e) {
        Item i; i.kind = 'L'; i.id = b.path + (b.path.back() == '\\' ? L"" : L"\\") + x.name; i.folder = x.folder;
        for (auto& o : old) if (o.id == i.id) { i = std::move(o); break; }
        b.items.push_back(std::move(i));
    }
}
static void readFolderBoxes() { for (auto b : L.boxes) if (b->kind == 'F') readFolderBox(*b); }

// ---- watching folders: Windows says when something changes, nothing is polled

enum { W_DESK, W_SHARED, W_FOLDER, W_SHOP };
struct Watch { OVERLAPPED ov; HANDLE dir; int kind; Str path; bool gone; alignas(8) BYTE buf[4096]; };
static std::vector<Watch*> watches;
static void CALLBACK noticed(DWORD err, DWORD n, OVERLAPPED* o);
static bool watchOn(Watch* w) { return ReadDirectoryChangesW(w->dir, w->buf, sizeof w->buf, FALSE, w->kind == W_SHOP ? FILE_NOTIFY_CHANGE_FILE_NAME | FILE_NOTIFY_CHANGE_DIR_NAME : FILE_NOTIFY_CHANGE_FILE_NAME | FILE_NOTIFY_CHANGE_DIR_NAME | FILE_NOTIFY_CHANGE_LAST_WRITE, nullptr, &w->ov, noticed); }
static void renamed(wchar_t kind, const Str& from, const Str& to) {
    Box* b; int at; Item i; i.kind = kind; i.id = to;
    if (find(keyOf(i), &b, &at)) return;
    i.id = from;
    if (find(keyOf(i), &b, &at)) { b->items[at].id = to; b->items[at].askedPx = 0; changed(); }
}
static void CALLBACK noticed(DWORD err, DWORD n, OVERLAPPED* o) {
    Watch* w = (Watch*)o;
    if (w->gone) { CloseHandle(w->dir); delete w; return; }
    if (err) { w->gone = true; watches.erase(std::find(watches.begin(), watches.end(), w)); CloseHandle(w->dir); int k = w->kind; delete w; if (k == W_FOLDER) SetTimer(mainWnd, T_FOLD, 5000, nullptr); SetTimer(mainWnd, k == W_SHOP ? T_SHOP : T_DESK, 5000, nullptr); return; }
    bool shop = !n; Str from;
    for (BYTE* p = w->buf; n;) {
        FILE_NOTIFY_INFORMATION* f = (FILE_NOTIFY_INFORMATION*)p; Str name(f->FileName, f->FileNameLength / 2);
        if (w->kind == W_SHOP) shop |= ends(name, L".acf") || ends(name, L".item") || name.find('.') == Str::npos;
        else {
            wchar_t kind = w->kind == W_DESK ? 'D' : 'P';
            if (f->Action == FILE_ACTION_RENAMED_OLD_NAME) from = name;
            else if (f->Action == FILE_ACTION_RENAMED_NEW_NAME && !from.empty() && w->kind != W_FOLDER) { renamed(kind, from, name); from.clear(); }
            else if (f->Action == FILE_ACTION_MODIFIED) { // its picture may have changed
                Item i; i.kind = w->kind == W_FOLDER ? 'L' : kind; i.id = w->kind == W_FOLDER ? w->path + L"\\" + name : name;
                for (auto b : L.boxes) for (auto& x : b->items) if (x.kind == i.kind && same(x.id, i.id) && !x.folder) x.askedPx = 0;
            }
        }
        if (!f->NextEntryOffset) break;
        p += f->NextEntryOffset;
    }
    if (w->kind != W_SHOP) SetTimer(mainWnd, w->kind == W_FOLDER ? T_FOLD : T_DESK, 300, nullptr);
    else if (shop) SetTimer(mainWnd, T_SHOP, SHOPWAIT, nullptr);
    watchOn(w);
}
static void watch() { // keeps the set of watched folders in step with the boxes and the shops
    struct Need { int kind; Str path; }; std::vector<Need> need = {{W_DESK, userDesk}};
    if (!sharedDesk.empty()) need.push_back({W_SHARED, sharedDesk});
    for (auto b : L.boxes) if (b->kind == 'F') need.push_back({W_FOLDER, b->path});
    if (L.games) {
        for (auto& l : steamLibraries()) need.push_back({W_SHOP, l + L"\\steamapps"});
        need.push_back({W_SHOP, epicFolder()});
        for (auto& x : xboxFolders()) need.push_back({W_SHOP, x});
    }
    for (size_t n = watches.size(); n--;) {
        bool wanted = false; for (auto& x : need) wanted |= x.kind == watches[n]->kind && same(x.path, watches[n]->path);
        if (!wanted) { watches[n]->gone = true; CancelIo(watches[n]->dir); watches.erase(watches.begin() + n); }
    }
    for (auto& x : need) {
        bool have = false; for (auto w : watches) have |= x.kind == w->kind && same(x.path, w->path);
        if (have || !isDir(x.path)) continue;
        HANDLE h = CreateFileW(x.path.c_str(), FILE_LIST_DIRECTORY, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr, OPEN_EXISTING, FILE_FLAG_BACKUP_SEMANTICS | FILE_FLAG_OVERLAPPED, nullptr);
        if (h == INVALID_HANDLE_VALUE) continue;
        Watch* w = new Watch(); w->dir = h; w->kind = x.kind; w->path = x.path;
        if (x.kind == W_FOLDER) SetTimer(mainWnd, T_FOLD, 100, nullptr);
        if (watchOn(w)) watches.push_back(w); else { CloseHandle(h); delete w; }
    }
}
enum { REGS = 3, REGALL = 5 };
static HKEY regKeys[REGALL]; static HANDLE regEvents[REGALL]; // Windows' lists of installed programs; then Steam's note on what runs now, and Windows' own on games
static void watchReg(int n) { RegNotifyChangeKeyValue(regKeys[n], n != 3, (n < REGS ? REG_NOTIFY_CHANGE_NAME : REG_NOTIFY_CHANGE_NAME | REG_NOTIFY_CHANGE_LAST_SET) | REG_NOTIFY_THREAD_AGNOSTIC, regEvents[n], TRUE); }
static bool anyRecent() { for (auto b : L.boxes) if (b->recent) return true; return false; }
static void watchPlayed() { // only while a box shows what was played last
    static const wchar_t* const at[] = {L"Software\\Valve\\Steam", L"System\\GameConfigStore\\Children"};
    if (anyRecent()) for (int n = REGS; n < REGALL; n++) if (!regKeys[n] && !RegOpenKeyExW(HKEY_CURRENT_USER, at[n - REGS], 0, KEY_NOTIFY, &regKeys[n])) watchReg(n);
}
static void played() { // looks at what has run as a game since the last time
    if (!anyRecent()) return;
    std::vector<Played> v = playedTimes(); DWORD steam = regNum(HKEY_CURRENT_USER, L"Software\\Valve\\Steam", L"RunningAppID", 0);
    if (steam) v.push_back({L"", L"steam:" + num(steam), nowSeconds()});
    if (notePlayed(L, v)) changed();
    byUse();
}

// ---- the desktop below

static bool isDesk(HWND h) {
    if (!h) return false;
    h = GetAncestor(h, GA_ROOT); if (h == desk.top) return true;
    wchar_t c[16] = L""; GetClassNameW(h, c, 16); DWORD pid; GetWindowThreadProcessId(h, &pid);
    return pid == desk.pid && (!wcscmp(c, L"Progman") || !wcscmp(c, L"WorkerW"));
}
static DoubleClick twice;
static bool rawOn;
static bool gameInFront(HWND h) { // something that fills a whole screen and isn't a browser: most likely a game, which gets the mouse to itself
    if (!h || isDesk(h)) return false;
    DWORD pid; GetWindowThreadProcessId(h, &pid); if (pid == desk.pid || pid == GetCurrentProcessId()) return false;
    MONITORINFO m; m.cbSize = sizeof m; RECT r; if (!GetWindowRect(h, &r) || !GetMonitorInfoW(MonitorFromWindow(h, MONITOR_DEFAULTTONEAREST), &m)) return false;
    if (r.left > m.rcMonitor.left || r.top > m.rcMonitor.top || r.right < m.rcMonitor.right || r.bottom < m.rcMonitor.bottom) return false;
    if (IsZoomed(h) && (GetWindowLongW(h, GWL_STYLE) & WS_CAPTION) == WS_CAPTION) return false; // only maximized, with a taskbar that hides
    wchar_t c[32] = L""; GetClassNameW(h, c, 32); return wcsncmp(c, L"Chrome_WidgetWin", 16) != 0;
}
static void listen(bool on) { // to the mouse, for the double click; not while a game has the screen
    if (on == rawOn) return;
    RAWINPUTDEVICE r = {1, 2, (DWORD)(on ? RIDEV_INPUTSINK : RIDEV_REMOVE), on ? mainWnd : nullptr};
    if (RegisterRawInputDevices(&r, 1, sizeof r)) rawOn = on;
}
// ---- the key that brings the boxes up over the windows. Windows itself watches for it (no hook), and a
// game that fills the screen gets it back.
static bool keyHeld, keyTaken; static HWND keyWnd; // taken: Windows or another program has it already
static void holdKey(bool on) {
    on = on && L.key && !keyWnd && !ending; if (on == keyHeld) return;
    if (!on) { UnregisterHotKey(mainWnd, 1); keyHeld = false; return; }
    keyHeld = RegisterHotKey(mainWnd, 1, (UINT)(L.key >> 8) | MOD_NOREPEAT, L.key & 255) != 0; keyTaken = !keyHeld;
}
static void gameUp(bool game) { listen(!game); holdKey(!game); }

static bool called, calledHidden; static HWND calledFrom; // up over the windows; whether they were hidden before, and what was in front
static void putBack(bool focus);
static bool oursOnTop(HWND h) { // a window that belongs to using the boxes: not a reason to put them back
    DWORD pid = 0; if (h) GetWindowThreadProcessId(h, &pid);
    return !h || pid == GetCurrentProcessId() || !asked.empty() || drag_();
}
static void setHidden(bool h);
static int monAt(POINT p);
static void trace(const wchar_t* what, DWORD t);
static HWND under(POINT p) { // what a click there really lands on, looking through windows that let clicks through
    HWND h = WindowFromPoint(p), top = h ? GetAncestor(h, GA_ROOT) : nullptr;
    if (!top || isDesk(top) || !(GetWindowLongW(top, GWL_EXSTYLE) & WS_EX_TRANSPARENT)) return h;
    for (HWND w = GetWindow(top, GW_HWNDNEXT); w; w = GetWindow(w, GW_HWNDNEXT)) {
        RECT r; if (IsWindowVisible(w) && !IsIconic(w) && !(GetWindowLongW(w, GWL_EXSTYLE) & WS_EX_TRANSPARENT) && GetWindowRect(w, &r) && PtInRect(&r, p)) return w;
    }
    return h;
}
static Str classOf(HWND h) { wchar_t c[60] = L"nothing"; if (h) GetClassNameW(h, c, 60); return c; }
static Strs clicks; static unsigned moves, presses; // the last few clicks, only kept in memory, for the report
static void deskPressed(DWORD t, POINT p) {
    HWND h = under(p); bool desk_ = isDesk(h), was = twice.one; long gap = (long)(t - twice.at), dx = p.x - twice.p.x, dy = p.y - twice.p.y; bool done = false;
    if (called && !oursOnTop(h)) putBack(false);
    if (!desk_) twice.one = false;
    else { // a hand moves a little between two clicks, the more so the finer the screen
        int far_ = std::max(GetSystemMetrics(SM_CXDOUBLECLK), MulDiv(12, mons.empty() ? 96 : mons[monAt(p)].dpi, 96));
        done = twice.press(t, p, std::max<UINT>(GetDoubleClickTime(), 400), far_, far_); if (done) setHidden(!hidden);
    }
    presses++; if (clicks.size() >= 16) clicks.erase(clicks.begin());
    clicks.push_back(Str(desk_ ? L"on the desktop" : L"not on the desktop") + L" (" + classOf(h) + L" in " + classOf(h ? GetAncestor(h, GA_ROOT) : nullptr) + L"; in front: " + classOf(GetForegroundWindow()) + L")" + (was ? L", " + num(gap) + L" ms and " + num(dx) + L"," + num(dy) + L" from the one before" : L"") + (done ? L": double click" : L""));
}
static HWINEVENTHOOK hookFront, hookShow;
static void aboveDesk(); static void lookAgain();
static void CALLBACK explorerSaid(HWINEVENTHOOK, DWORD e, HWND h, LONG obj, LONG, DWORD, DWORD t) {
    if (e == EVENT_SYSTEM_FOREGROUND && isDesk(h)) {
        aboveDesk(); lookAgain();
        gameUp(false);
        // Most likely by a click, which is then the first of two. With one of these keys down it's Win+D or Alt+Tab.
        bool keys = false; for (int k : {VK_LWIN, VK_RWIN, VK_MENU, VK_TAB}) keys |= GetAsyncKeyState(k) < 0;
        POINT p; GetCursorPos(&p); if (!keys && isDesk(WindowFromPoint(p))) twice.front(t, p);
        trace(L"front", t);
    }
    else if (e == EVENT_SYSTEM_FOREGROUND) gameUp(gameInFront(h));
    if (e == EVENT_SYSTEM_FOREGROUND && called && !oursOnTop(GetForegroundWindow())) putBack(false); // a click elsewhere, or another program opened
    if (e == EVENT_OBJECT_SHOW && obj == OBJID_WINDOW && h == desk.list && iconsAway) ShowWindowAsync(h, SW_HIDE);
    else if (e == EVENT_OBJECT_SHOW && obj == OBJID_WINDOW && GetAncestor(h, GA_ROOT) == h) { wchar_t c[16] = L""; GetClassNameW(h, c, 16); if (!wcscmp(c, L"WorkerW")) SetTimer(mainWnd, T_FIND, 800, nullptr); } // a live wallpaper rearranged the desktop
}
static bool takeDesk() {
    desk = findDesk();
    if (hookFront) UnhookWinEvent(hookFront);
    if (hookShow) UnhookWinEvent(hookShow);
    hookFront = hookShow = nullptr;
    if (!desk.top) return false;
    hookFront = SetWinEventHook(EVENT_SYSTEM_FOREGROUND, EVENT_SYSTEM_FOREGROUND, nullptr, explorerSaid, 0, 0, WINEVENT_OUTOFCONTEXT);
    hookShow = SetWinEventHook(EVENT_OBJECT_SHOW, EVENT_OBJECT_SHOW, nullptr, explorerSaid, desk.pid, desk.tid, WINEVENT_OUTOFCONTEXT);
    gameUp(gameInFront(GetForegroundWindow()));
    if (!desk.list) return false;
    iconsAway = true; ShowWindowAsync(desk.list, SW_HIDE);
    return true;
}

// ---- boxes on the screen

static bool inMenu; // one of our own menus is open
static bool allowOrder;
static void order(HWND w, HWND after) { allowOrder = true; SetWindowPos(w, after, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE | SWP_NOOWNERZORDER); allowOrder = false; }

// Win+D doesn't always minimize the windows: Windows can also lift the desktop over them, and over
// the boxes. Then the boxes go along, and back down when the desktop does. It looks only for as long
// as the desktop is up there.
static bool lifted;
static bool overOthers(HWND at) { // the desktop stands in front of someone's ordinary window
    for (HWND w = GetWindow(at, GW_HWNDNEXT); w; w = GetWindow(w, GW_HWNDNEXT)) {
        DWORD pid; GetWindowThreadProcessId(w, &pid); RECT r;
        if (pid != desk.pid && pid != GetCurrentProcessId() && IsWindowVisible(w) && !IsIconic(w) && GetWindowRect(w, &r) && r.right - r.left > 40 && r.bottom - r.top > 40 && GetWindowTextLengthW(w)) return true;
    }
    return false;
}
static void aboveDesk() {
    if (called) return;
    HWND at = desk.view ? GetAncestor(desk.view, GA_ROOT) : desk.top; if (!at) return;
    bool top = GetWindowLongW(at, GWL_EXSTYLE) & WS_EX_TOPMOST;
    if (lifted && !top && !overOthers(at)) {
        lifted = false; KillTimer(mainWnd, T_LIFT);
        for (auto b : L.boxes) if (b->wnd) { order(b->wnd, HWND_NOTOPMOST); order(b->wnd, HWND_BOTTOM); }
    }
    for (auto b : L.boxes) if (b->wnd && IsWindowVisible(b->wnd)) {
        bool under = false; for (HWND w = GetWindow(b->wnd, GW_HWNDPREV); w && !under; w = GetWindow(w, GW_HWNDPREV)) under = w == at;
        if (!under) continue;
        HWND over = GetWindow(at, GW_HWNDPREV); order(b->wnd, top ? HWND_TOPMOST : over ? over : HWND_TOP);
        if (!lifted && (top || overOthers(at))) { lifted = true; SetTimer(mainWnd, T_LIFT, 150, nullptr); }
    }
}
static int looks; // Windows takes a moment to lift the desktop after it says that it's in front
static void lookAgain() { looks = 6; SetTimer(mainWnd, T_LOOK, 90, nullptr); }

static BOOL CALLBACK addMon(HMONITOR m, HDC, RECT*, LPARAM) {
    MONITORINFOEXW i; i.cbSize = sizeof i; UINT x = 96, y = 96;
    if (!GetMonitorInfoW(m, (MONITORINFO*)&i)) return TRUE;
    DISPLAY_DEVICEW d = {}; d.cb = sizeof d; Str id = i.szDevice;
    if (EnumDisplayDevicesW(i.szDevice, 0, &d, EDD_GET_DEVICE_INTERFACE_NAME) && d.DeviceID[0]) id = d.DeviceID;
    GetDpiForMonitor(m, MDT_EFFECTIVE_DPI, &x, &y);
    mons.push_back({id, i.rcWork, (int)x, (i.dwFlags & MONITORINFOF_PRIMARY) != 0});
    return TRUE;
}
static void readScreens() {
    std::vector<Mon> before = mons; mons.clear();
#ifdef STOWAWAY_TEST // several screens on a machine that has one: "name,left,top,right,bottom,dpi" on each line
    std::string t;
    if (readFile(homeDir() + L"\\screens.txt", t)) {
        for (auto& l : split(wide(t), '\n')) { Strs f = split(trim(l), ','); if (f.size() > 5) mons.push_back({f[0], {_wtoi(f[1].c_str()), _wtoi(f[2].c_str()), _wtoi(f[3].c_str()), _wtoi(f[4].c_str())}, _wtoi(f[5].c_str()), mons.empty()}); }
        return;
    }
#endif
    EnumDisplayMonitors(nullptr, nullptr, addMon, 0);
    if (mons.empty()) mons = before; // all of them off: nothing to draw on, and nothing to forget
}
static int monAt(POINT p) {
    int best = 0; double near_ = 1e18;
    for (size_t i = 0; i < mons.size(); i++) {
        RECT r = mons[i].work; double dx = p.x < r.left ? r.left - p.x : p.x > r.right ? p.x - r.right : 0, dy = p.y < r.top ? r.top - p.y : p.y > r.bottom ? p.y - r.bottom : 0;
        if (dx * dx + dy * dy < near_) { near_ = dx * dx + dy * dy; best = (int)i; }
    }
    return best;
}

struct Grid { int icon, title, pad, cw, ch, cols, x0, y0, view, all; };
static Grid gridOf(const Box& b) {
    Grid g; int w = b.rc.right - b.rc.left, h = b.rc.bottom - b.rc.top; int n = (int)shown(b).size();
    g.icon = D(b, L.icon); g.title = b.kind == 'O' ? 0 : D(b, TITLE); g.pad = b.kind == 'O' ? 0 : D(b, PAD); g.ch = D(b, cellH());
    int room = std::max(1, w - 2 * g.pad); g.cols = colsOf(b);
    g.cw = room / g.cols; g.x0 = g.pad + (room - g.cw * g.cols) / 2; g.y0 = g.title + g.pad / 2;
    g.view = std::max(0, h - g.y0 - g.pad / 2); g.all = (n + g.cols - 1) / g.cols * g.ch;
    return g;
}
static RECT cellOf(const Box& b, const Grid& g, int n) { int x = g.x0 + n % g.cols * g.cw, y = g.y0 + n / g.cols * g.ch - b.scroll; return {x, y, x + g.cw, y + g.ch}; }
static bool closed(const Box& b) { return b.rolled && !b.open; }

static std::vector<int> playable(const Box& b) { std::vector<int> v; if (b.kind != 'F' && b.kind != 'O') for (size_t n = 0; n < b.items.size(); n++) if (b.items[n].here && !b.items[n].dead && !b.items[n].play.empty()) v.push_back((int)n); return v; }
static bool hasDice(const Box& b) { return playable(b).size() > 1; } // something to choose from
static int buttons(const Box& b) { return hasDice(b) ? 77 : 56; } // what the bar keeps free for them
static std::vector<RECT> tabRects(const Box& b, const std::vector<Box*>& all) { // where the names stand in the bar, each as wide as it needs if that fits
    std::vector<int> want; int sum = 0, keep = 56; for (auto x : all) keep = std::max(keep, buttons(*x)); int right = b.rc.right - b.rc.left - D(b, keep), left = D(b, 6), room = std::max(right - left, D(b, 40));
    HDC dc = GetDC(nullptr); HGDIOBJ o = SelectObject(dc, fontOf(D(b, 13), FW_SEMIBOLD));
    for (auto x : all) { SIZE s = {}; GetTextExtentPoint32W(dc, x->title.c_str(), (int)x->title.size(), &s); want.push_back(s.cx + D(b, 26)); sum += want.back(); }
    SelectObject(dc, o); ReleaseDC(nullptr, dc);
    std::vector<RECT> v; int x = left; for (size_t n = 0; n < all.size(); n++) { int w = sum <= room ? want[n] : room / (int)all.size(); v.push_back({x, 0, x + w, D(b, TITLE)}); x += w; }
    return v;
}
static Box* tabAt(const Box& b, POINT p) { // which name of the bar this is on; nothing for a box without tabs
    if (!b.tab || p.y < 0 || p.y >= D(b, TITLE)) return nullptr;
    auto all = tabsOf(L, b); auto r = tabRects(b, all); for (size_t n = 0; n < all.size(); n++) if (PtInRect(&r[n], p)) return all[n];
    return nullptr;
}
static Box* dropBox, *dropTab; static int dropAt = -1;
static bool visible(const Box& b) {
    if (b.mon.empty() || !b.front || (b.kind == 'O' && shown(b).empty())) return false;
    return !hidden || b.keep || fade > 0;
}

static void drawItem(Canvas& c, const Box& b, const Item& i, RECT r, bool hot, RECT clip, int alpha) {
    uint32_t tint = palette[b.color % 8]; RECT in = {r.left + D(b, 2), r.top + D(b, 2), r.right - D(b, 2), r.bottom - D(b, 2)};
    if (in.top < clip.top || in.bottom > clip.bottom) { RECT k; if (IntersectRect(&k, &in, &clip)) { if (i.sel) c.round(k, 0, tint, 70); else if (hot) c.round(k, 0, 0xFFFFFF, 26); } }
    else { if (i.sel) { c.round(in, D(b, 7), tint, 70); c.ring(in, D(b, 7), tint, 170, std::max(1, D(b, 1))); } else if (hot) c.round(in, D(b, 7), 0xFFFFFF, 26); }
    int icon = D(b, L.icon), x = (r.left + r.right - icon) / 2, y = r.top + D(b, 7);
    if (!i.px.empty()) c.image(x + (icon - i.w) / 2, y + (icon - i.h) / 2, i.px.data(), i.w, i.h, i.dead ? alpha * 110 / 255 : alpha, i.dead, clip);
    else { RECT q = {x + icon / 8, y + icon / 8, x + icon - icon / 8, y + icon - icon / 8}, k; if (IntersectRect(&k, &q, &clip) && EqualRect(&k, &q)) c.round(q, icon / 6.0, 0xFFFFFF, 22); }
    HFONT f = fontOf(D(b, 12), FW_NORMAL); RECT t = {r.left + D(b, 4), y + icon + D(b, 3), r.right - D(b, 4), r.bottom - D(b, 2)};
    int two = textHeight(f) * 2; if (t.bottom - t.top > two) t.bottom = t.top + two;
    c.text(labelOf(i), t, f, DT_CENTER | DT_WORDBREAK | DT_END_ELLIPSIS | DT_EDITCONTROL, 0xFFFFFF, i.dead ? 130 : 240, true, clip);
}

static const wchar_t* emptyKind() { // why a box for a kind of game has nothing in it
    if (scanning) return L"Looking through your games...";
    if (lookFailed) return L"Your games couldn't be read just now";
    return kinds.empty() ? L"Steam's notes on your games couldn't be read" : L"None of your Steam games is of this kind";
}
static void paint(Box& b) {
    if (!b.wnd || !visible(b)) return;
    int w = b.rc.right - b.rc.left, h = b.rc.bottom - b.rc.top; Canvas c(w, h); if (!c.px) return;
    Grid g = gridOf(b); RECT all = {0, 0, w, h}; std::vector<int> list = shown(b);
    b.scroll = std::max(0, std::min(b.scroll, g.all - g.view));
    uint32_t tint = palette[b.color % 8];
    if (b.kind != 'O') {
        double rad = D(b, 11);
        c.round(all, rad, 0x12151C, (called ? std::max(L.see, 90) : L.see) * 255 / 100); // over other windows it has to stand out
        c.round({0, 0, w, g.title}, rad, 0xFFFFFF, 14, closed(b) ? 15 : 3);
        c.ring(all, rad, dropBox == &b ? tint : 0xFFFFFF, dropBox == &b ? 220 : 34, std::max(1, D(b, 1)));
        int m = g.title / 2;
        auto tabs = tabsOf(L, b); if (tabs.size() < 2) c.round({D(b, 10), m - D(b, 7), D(b, 14), m + D(b, 7)}, D(b, 2), tint, 255);
        int right = w - D(b, 10);
        if (b.over) {
            for (int k = 0; k < 3; k++) { int x = w - D(b, 25) + k * D(b, 5); c.round({x, m - D(b, 1), x + D(b, 3), m - D(b, 1) + D(b, 3)}, D(b, 3) / 2.0, 0xFFFFFF, b.hotPart == 1 ? 255 : 150); }
            int x = w - D(b, 46), s = D(b, 4); // an arrow: down to unroll, up to roll up
            for (int k = -s; k <= s; k++) { int y = m + (b.rolled ? s / 2 - abs(k) : abs(k) - s / 2); for (int j = 0; j < std::max(2, D(b, 1.6)); j++) c.blend(x + k, y + j, 0xFFFFFF, b.hotPart == 2 ? 255 : 150); }
            if (hasDice(b)) { // a dice: picks a game
                int s = D(b, 13), a = b.hotPart == 4 ? 255 : 150, l = w - D(b, 67) - s / 2, t = m - s / 2, p = std::max(2, D(b, 2.6)); c.round({l, t, l + s, t + s}, D(b, 3), 0xFFFFFF, a);
                for (int k = 0; k < 5; k++) { int x = k == 4 ? l + (s - p) / 2 : k & 1 ? l + s - p - D(b, 2) : l + D(b, 2), y = k == 4 ? t + (s - p) / 2 : k & 2 ? t + s - p - D(b, 2) : t + D(b, 2); c.round({x, y, x + p, y + p}, p / 2.0, 0x12151C, 255); }
            }
            right = w - D(b, buttons(b));
        } else if (closed(b) && !list.empty()) {
            c.text(num((long long)list.size()), {w - D(b, 50), 0, w - D(b, 12), g.title}, fontOf(D(b, 11), FW_NORMAL), DT_RIGHT | DT_VCENTER | DT_SINGLELINE, 0xFFFFFF, 130, false, all);
            right = w - D(b, 40);
        }
        if (tabs.size() > 1) {
            auto r = tabRects(b, tabs);
            for (size_t n = 0; n < tabs.size(); n++) {
                bool on = tabs[n] == &b; uint32_t own = palette[tabs[n]->color % 8]; RECT q = {r[n].left + D(b, 1), D(b, 4), r[n].right - D(b, 1), g.title - D(b, 3)};
                if (on) c.round(q, D(b, 6), 0xFFFFFF, 30);
                if (dropTab == tabs[n]) c.ring(q, D(b, 6), own, 230, std::max(1, D(b, 1)));
                c.round({q.left + D(b, 6), m - D(b, 5), q.left + D(b, 9), m + D(b, 5)}, D(b, 1.5), own, on ? 255 : 150);
                c.text(tabs[n]->title, {q.left + D(b, 14), 0, q.right - D(b, 5), g.title}, fontOf(D(b, 13), FW_SEMIBOLD), DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS, 0xFFFFFF, on ? 240 : 150, false, all);
            }
        } else c.text(b.title, {D(b, 22), 0, right, g.title}, fontOf(D(b, 13), FW_SEMIBOLD), DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS, 0xFFFFFF, 235, false, all);
    }
    if (!closed(b)) {
        RECT clip = b.kind == 'O' ? all : RECT{0, g.title, w, h - D(b, 2)};
        if (int top = b.recent ? topRow(b, g.cols) : 0) { // a band behind what was played last
            RECT r = cellOf(b, g, 0), k; r.right = cellOf(b, g, top - 1).right; if (IntersectRect(&k, &r, &clip)) c.round(k, EqualRect(&k, &r) ? D(b, 7) : 0, tint, 34);
        }
        for (size_t n = 0; n < list.size(); n++) { RECT r = cellOf(b, g, (int)n); if (r.bottom > clip.top && r.top < clip.bottom) drawItem(c, b, b.items[list[n]], r, b.hot == (int)n, clip, 255); }
        if (list.empty() && b.kind != 'O') c.text(b.kind == 'F' ? (isDir(b.path) ? L"This folder is empty" : L"This folder isn't there right now") : starts(b.role, L"tag:") ? emptyKind() : L"Drag things here", {g.pad, g.title, w - g.pad, h}, fontOf(D(b, 12), FW_NORMAL), starts(b.role, L"tag:") ? DT_CENTER | DT_WORDBREAK : DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS, 0xFFFFFF, 110, false, clip);
        if (dropBox == &b && dropAt >= 0 && b.kind != 'F') {
            int n = std::min(dropAt, (int)list.size()); RECT r = cellOf(b, g, n); if (n && n % g.cols == 0) { r = cellOf(b, g, n - 1); r.left = r.right; }
            RECT bar = {std::max<int>(D(b, 2), r.left - D(b, 1)), std::max<int>(r.top + D(b, 6), clip.top), 0, std::min<int>(r.bottom - D(b, 6), clip.bottom)}; bar.right = bar.left + D(b, 3);
            c.round(bar, D(b, 1.5), tint, 255);
        }
        if (g.all > g.view && b.kind != 'O') { // how far down it is
            int len = std::max(D(b, 24), g.view * g.view / g.all), y = g.y0 + (int)((double)(g.view - len) * b.scroll / (g.all - g.view));
            c.round({w - D(b, 5), y, w - D(b, 2), y + len}, D(b, 1.5), 0xFFFFFF, b.over ? 120 : 60);
        }
    }
    c.floor(); // so the round corners can be grabbed too
    c.show(b.wnd, {b.rc.left, b.rc.top}, hidden && b.keep ? 255 : fade);
}

static LRESULT CALLBACK boxProc(HWND h, UINT m, WPARAM w, LPARAM l);
struct Target;
static IDropTarget* newTarget(int box);
static void makeWindow(Box& b) {
    b.wnd = CreateWindowExW(WS_EX_LAYERED | WS_EX_TOOLWINDOW, L"StowawayBox", b.title.c_str(), WS_POPUP, b.rc.left, b.rc.top, b.rc.right - b.rc.left, b.rc.bottom - b.rc.top, desk.top, nullptr, inst, (void*)(INT_PTR)b.id);
    if (!b.wnd) return;
    if (IDropTarget* t = newTarget(b.id)) { RegisterDragDrop(b.wnd, t); t->Release(); }
    order(b.wnd, called ? HWND_TOPMOST : HWND_BOTTOM);
}
static void put(Box& b) {
    if (b.mon.empty()) return;
    if (!b.wnd) makeWindow(b);
    if (!b.wnd) return;
    bool v = visible(b);
    SetWindowPos(b.wnd, nullptr, b.rc.left, b.rc.top, b.rc.right - b.rc.left, b.rc.bottom - b.rc.top, SWP_NOZORDER | SWP_NOACTIVATE | SWP_NOOWNERZORDER);
    if (v) paint(b);
    if (v != (IsWindowVisible(b.wnd) != 0)) ShowWindow(b.wnd, v ? SW_SHOWNOACTIVATE : SW_HIDE);
}
static void byUse() { // the most used come first, but never while the mouse is on that box
    for (auto b : L.boxes) if (!b->over) { bool a = b->byUse && sortByUse(*b), c = b->recent && rankPlayed(*b); if (a || c) { b->hot = b->focus = -1; paint(*b); changed(); } }
}
static bool movingBox();
static void arrange() {
    if (mons.empty() || ending || movingBox()) return; // not under the user's hands; letting go does it
    for (size_t n = L.boxes.size(); n--;) { // a loose icon that was moved elsewhere leaves nothing behind
        Box* b = L.boxes[n]; if (b->kind == 'O' && b->items.empty()) { if (b->wnd) DestroyWindow(b->wnd); L.boxes.erase(L.boxes.begin() + n); delete b; }
    }
    for (auto b : L.boxes) if (b->kind == 'O') { b->w = cellW(); b->h = cellH(); }
    tidy(L); byUse();
    settle();
    placeAll(L, mons, TITLE);
    for (auto b : L.boxes) put(*b);
    askIcons();
}
static void closeGone(const std::vector<HWND>& before) { // windows of boxes that no longer exist
    for (HWND w : before) { bool used = false; for (auto b : L.boxes) used |= b->wnd == w; if (!used && w) DestroyWindow(w); }
}
static std::vector<HWND> windows() { std::vector<HWND> v; for (auto b : L.boxes) v.push_back(b->wnd); return v; }

static void setHidden(bool h) {
    if (h == hidden) return;
    hidden = h; BOOL moving = TRUE; SystemParametersInfoW(SPI_GETCLIENTAREAANIMATION, 0, &moving, 0);
    fadeTo = h ? 0 : 255;
    if (!h && fade == 0) fade = moving ? 32 : 255;
    if (!moving) fade = fadeTo; else SetTimer(mainWnd, T_FADE, 12, nullptr);
    for (auto b : L.boxes) put(*b);
}
static Box* firstBox() { // the one that gets the keys: Games if it shows, or the first that does
    Box* b = L.byRole(L"games"); if (b && b->wnd && IsWindowVisible(b->wnd)) return b;
    for (auto x : L.boxes) if (x->wnd && IsWindowVisible(x->wnd)) return x;
    return nullptr;
}
static void findStart(); static void findEnd();
static void callUp() {
    if (called) { putBack(true); return; }
    HWND f = GetForegroundWindow(); if (gameInFront(f) || inMenu || drag_() || ending) return;
    calledFrom = f; calledHidden = hidden; called = true; lifted = false; KillTimer(mainWnd, T_LIFT);
    if (hidden) setHidden(false);
    for (auto b : L.boxes) if (b->wnd) order(b->wnd, HWND_TOPMOST);
    for (auto b : L.boxes) paint(*b);
    Box* b = firstBox(); SetForegroundWindow(b ? b->wnd : mainWnd); findStart();
}
static void putBack(bool focus) { // behind the windows again, and hidden if they were
    if (!called) return;
    called = false; KillTimer(mainWnd, T_UP); findEnd();
    for (auto b : L.boxes) if (b->wnd) { order(b->wnd, HWND_NOTOPMOST); order(b->wnd, HWND_BOTTOM); }
    for (auto b : L.boxes) for (auto& i : b->items) i.sel = false;
    if (calledHidden) setHidden(true); else for (auto b : L.boxes) paint(*b);
    if (focus && calledFrom && IsWindow(calledFrom)) SetForegroundWindow(calledFrom);
    calledFrom = nullptr; aboveDesk(); lookAgain();
}
static void fadeStep() {
    fade = fadeTo > fade ? std::min(fadeTo, fade + 37) : std::max(fadeTo, fade - 37);
    if (fade == fadeTo) { KillTimer(mainWnd, T_FADE); for (auto b : L.boxes) put(*b); return; }
    BLENDFUNCTION f = {AC_SRC_OVER, 0, (BYTE)fade, AC_SRC_ALPHA};
    for (auto b : L.boxes) if (b->wnd && !b->keep && IsWindowVisible(b->wnd) && !UpdateLayeredWindow(b->wnd, nullptr, nullptr, nullptr, nullptr, nullptr, 0, &f, ULW_ALPHA)) paint(*b);
}

// ---- moving items around

static void moveItems(const Strs& keys, Box* to, int at) { // at counts what is shown
    std::vector<int> list = shown(*to); if (at >= 0 && to->recent) at = std::max(at, topRow(*to, colsOf(*to))); int real = at < 0 || at >= (int)list.size() ? (int)to->items.size() : list[at]; // the row of what was played last arranges itself
    std::vector<Item> got; Strs was; bool inside_ = true, handled = false; for (auto& i : to->items) was.push_back(keyOf(i));
    std::vector<char> hands; for (auto& i : to->items) hands.push_back(i.hand);
    for (auto& k : keys) {
        Box* b; int n; if (!find(k, &b, &n)) continue;
        inside_ &= b == to;
        got.push_back(std::move(b->items[n])); b->items.erase(b->items.begin() + n);
        if (b == to && n < real) real--;
    }
    for (auto& i : got) { i.hand = true; i.sel = false; if (!inside_) i.rank = 0; if (i.askedPx != D(*to, L.icon)) i.askedPx = 0; }
    to->items.insert(to->items.begin() + std::min<size_t>(real, to->items.size()), std::make_move_iterator(got.begin()), std::make_move_iterator(got.end()));
    if (inside_) { handled = true; for (size_t n = 0; n < was.size(); n++) handled &= keyOf(to->items[n]) == was[n]; } // let go where it was: nothing was moved by hand
    if (handled) for (size_t n = 0; n < was.size(); n++) to->items[n].hand = hands[n];
    changed();
}
static void loosen(const Strs& keys, POINT p) { // puts icons on the bare desktop, each on its own
    int m = monAt(p), step = 0; std::vector<RECT> others;
    for (auto b : L.boxes) if (b->wnd && !(b->kind == 'O' && b->items.size() == 1 && std::find(keys.begin(), keys.end(), keyOf(b->items[0])) != keys.end())) others.push_back(b->rc);
    for (auto& k : keys) {
        Box* b; int n; if (!find(k, &b, &n)) continue;
        if (b->kind != 'O' || b->items.size() != 1) { b = L.add('O', L""); moveItems({k}, b, 0); }
        b->items[0].hand = true; b->w = cellW(); b->h = cellH(); b->dpi = mons[m].dpi;
        int w = D(*b, b->w), h = D(*b, b->h); RECT r = {p.x - w / 2, p.y - h / 3 + step, p.x - w / 2 + w, p.y - h / 3 + step + h};
        snapMove(r, mons[m].work, others, D(*b, REACH)); others.push_back(r); step += h;
        keepPlace(*b, r, mons[m], true);
    }
    changed();
}
static Str labelFor(const Str& path) { Str n = baseName(path); if (plainLink(n) || ends(n, L".exe")) n = n.substr(0, n.find_last_of('.')); return n; }
static Str adopt(const Str& path, const Str& label) { // the item for something dropped here; makes it if need be, never touches the real thing
    Item i; Str dir = dirName(path);
    if (same(dir, userDesk)) { i.kind = 'D'; i.id = baseName(path); }
    else if (same(dir, sharedDesk)) { i.kind = 'P'; i.id = baseName(path); }
    else { i.kind = 'L'; i.id = path; i.name = label.empty() ? labelFor(path) : label; for (auto& s : special) if (same(path, s[0])) { i.kind = 'S'; } }
    i.hand = true; i.seen = today(); i.folder = isDir(path);
    Box* b; int n; if (!find(keyOf(i), &b, &n)) { L.rest()->items.push_back(i); }
    return keyOf(i);
}

// ---- dragging, both ways

static struct { bool on; int box; Strs keys; bool toDesk; POINT at; HWND ghost; } drag;
static bool drag_() { return drag.on; }
static UINT cfIdList, cfOurs;

struct Source final : IDropSource {
    LONG refs = 1;
    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID r, void** p) override { if (r == IID_IUnknown || r == IID_IDropSource) { *p = this; AddRef(); return S_OK; } *p = nullptr; return E_NOINTERFACE; }
    ULONG STDMETHODCALLTYPE AddRef() override { return ++refs; }
    ULONG STDMETHODCALLTYPE Release() override { if (--refs) return refs; delete this; return 0; }
    HRESULT STDMETHODCALLTYPE QueryContinueDrag(BOOL esc, DWORD keys) override {
        if (esc || keys & MK_RBUTTON) return DRAGDROP_S_CANCEL;
        if (keys & MK_LBUTTON) return S_OK;
        GetCursorPos(&drag.at); // let go over the bare desktop: ours to handle, so Windows makes no copies there
        if (isDesk(WindowFromPoint(drag.at))) { drag.toDesk = true; return DRAGDROP_S_CANCEL; }
        return DRAGDROP_S_DROP;
    }
    HRESULT STDMETHODCALLTYPE GiveFeedback(DWORD) override {
        POINT p; GetCursorPos(&p);
        if (drag.ghost) { RECT r; GetWindowRect(drag.ghost, &r); SetWindowPos(drag.ghost, HWND_TOPMOST, p.x - (r.right - r.left) / 2, p.y - (r.bottom - r.top) / 3, 0, 0, SWP_NOSIZE | SWP_NOACTIVATE); }
        HWND h = WindowFromPoint(p); wchar_t c[16] = L""; if (h) GetClassNameW(h, c, 16);
        if (isDesk(h) || !wcscmp(c, L"StowawayBox")) { SetCursor(LoadCursor(nullptr, IDC_ARROW)); return S_OK; }
        return DRAGDROP_S_USEDEFAULTCURSORS;
    }
};
struct Data final : IDataObject {
    LONG refs = 1; Strs files;
    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID r, void** p) override { if (r == IID_IUnknown || r == IID_IDataObject) { *p = this; AddRef(); return S_OK; } *p = nullptr; return E_NOINTERFACE; }
    ULONG STDMETHODCALLTYPE AddRef() override { return ++refs; }
    ULONG STDMETHODCALLTYPE Release() override { if (--refs) return refs; delete this; return 0; }
    bool can(FORMATETC* f) { return f->tymed & TYMED_HGLOBAL && f->dwAspect == DVASPECT_CONTENT && ((f->cfFormat == CF_HDROP && !files.empty()) || f->cfFormat == cfOurs); }
    HRESULT STDMETHODCALLTYPE QueryGetData(FORMATETC* f) override { return can(f) ? S_OK : DV_E_FORMATETC; }
    HRESULT STDMETHODCALLTYPE GetData(FORMATETC* f, STGMEDIUM* m) override {
        if (!can(f)) return DV_E_FORMATETC;
        size_t n = 1; for (auto& s : files) n += s.size() + 1;
        HGLOBAL g = GlobalAlloc(GHND, sizeof(DROPFILES) + n * 2); if (!g) return E_OUTOFMEMORY;
        DROPFILES* d = (DROPFILES*)GlobalLock(g); d->pFiles = sizeof *d; d->fWide = TRUE; wchar_t* p = (wchar_t*)(d + 1);
        for (auto& s : files) { memcpy(p, s.c_str(), s.size() * 2); p += s.size() + 1; }
        GlobalUnlock(g); m->tymed = TYMED_HGLOBAL; m->hGlobal = g; m->pUnkForRelease = nullptr; return S_OK;
    }
    HRESULT STDMETHODCALLTYPE GetDataHere(FORMATETC*, STGMEDIUM*) override { return E_NOTIMPL; }
    HRESULT STDMETHODCALLTYPE GetCanonicalFormatEtc(FORMATETC*, FORMATETC* o) override { o->ptd = nullptr; return E_NOTIMPL; }
    HRESULT STDMETHODCALLTYPE SetData(FORMATETC*, STGMEDIUM*, BOOL) override { return E_NOTIMPL; }
    HRESULT STDMETHODCALLTYPE EnumFormatEtc(DWORD dir, IEnumFORMATETC** e) override {
        if (dir != DATADIR_GET) return E_NOTIMPL;
        FORMATETC f[] = {{(CLIPFORMAT)cfOurs, nullptr, DVASPECT_CONTENT, -1, TYMED_HGLOBAL}, {CF_HDROP, nullptr, DVASPECT_CONTENT, -1, TYMED_HGLOBAL}};
        return SHCreateStdEnumFmtEtc(files.empty() ? 1 : 2, f, e);
    }
    HRESULT STDMETHODCALLTYPE DAdvise(FORMATETC*, DWORD, IAdviseSink*, DWORD*) override { return OLE_E_ADVISENOTSUPPORTED; }
    HRESULT STDMETHODCALLTYPE DUnadvise(DWORD) override { return OLE_E_ADVISENOTSUPPORTED; }
    HRESULT STDMETHODCALLTYPE EnumDAdvise(IEnumSTATDATA**) override { return OLE_E_ADVISENOTSUPPORTED; }
};

struct Target final : IDropTarget {
    LONG refs = 1; int box; bool good = false;
    explicit Target(int b) : box(b) {}
    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID r, void** p) override { if (r == IID_IUnknown || r == IID_IDropTarget) { *p = this; AddRef(); return S_OK; } *p = nullptr; return E_NOINTERFACE; }
    ULONG STDMETHODCALLTYPE AddRef() override { return ++refs; }
    ULONG STDMETHODCALLTYPE Release() override { if (--refs) return refs; delete this; return 0; }
    static bool offers(IDataObject* d, UINT cf) { FORMATETC f = {(CLIPFORMAT)cf, nullptr, DVASPECT_CONTENT, -1, TYMED_HGLOBAL}; return d->QueryGetData(&f) == S_OK; }
    // Never says "move": a program that hears that would delete its original.
    DWORD effect(DWORD allowed) { return !good ? DROPEFFECT_NONE : allowed & DROPEFFECT_LINK ? DROPEFFECT_LINK : allowed & DROPEFFECT_COPY ? DROPEFFECT_COPY : DROPEFFECT_NONE; }
    HRESULT STDMETHODCALLTYPE DragEnter(IDataObject* d, DWORD k, POINTL p, DWORD* e) override {
        Box* b = L.byId(box); good = b && (b->kind != 'F' || b->tab) && (drag.on || offers(d, CF_HDROP) || offers(d, cfIdList));
        return DragOver(k, p, e);
    }
    HRESULT STDMETHODCALLTYPE DragOver(DWORD, POINTL p, DWORD* e) override {
        Box* b = L.byId(box); *e = b ? effect(*e) : DROPEFFECT_NONE;
        if (!b) return S_OK;
        if (b->rolled && !b->open) { b->open = true; placeAll(L, mons, TITLE); put(*b); }
        if (b->kind == 'F') { Box* t = tabAt(*b, {p.x - b->rc.left, p.y - b->rc.top}); if (!t || t->kind == 'F') { *e = DROPEFFECT_NONE; if (dropTab) { dropTab = nullptr; paint(*b); } return S_OK; } }
        Grid g = gridOf(*b); int x = p.x - b->rc.left, y = p.y - b->rc.top, n = (int)shown(*b).size(), at = -1, was = b->scroll;
        if (*e && b->kind != 'O') {
            if (y > g.title && y < g.y0 + D(*b, 18)) b->scroll -= D(*b, 6); else if (y > b->rc.bottom - b->rc.top - D(*b, 22)) b->scroll += D(*b, 6);
            b->scroll = std::max(0, std::min(b->scroll, g.all - g.view));
            int col = std::max(0, std::min(g.cols, (x - g.x0 + g.cw / 2) / g.cw)), row = std::max(0, (y - g.y0 + b->scroll) / g.ch);
            at = std::min(n, std::max(row * g.cols + col, b->recent ? topRow(*b, g.cols) : 0));
        }
        Box* tab = *e ? tabAt(*b, {x, y}) : nullptr; if (tab && tab->kind == 'F') tab = nullptr;
        if (tab != dropTab) { dropTab = tab; paint(*b); }
        if (dropBox != b || dropAt != at || was != b->scroll) { Box* old = dropBox; dropBox = *e ? b : nullptr; dropAt = at; if (old && old != b) paint(*old); paint(*b); }
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE DragLeave() override {
        Box* b = L.byId(box); dropBox = dropTab = nullptr; dropAt = -1;
        if (b) { paint(*b); if (b->open) SetTimer(b->wnd, T_SHUT, 400, nullptr); }
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE Drop(IDataObject* d, DWORD k, POINTL p, DWORD* e) override {
        DragOver(k, p, e); Box* b = L.byId(box); int at = dropAt; if (dropTab && dropTab != b) { b = dropTab; at = -1; } dropBox = dropTab = nullptr; dropAt = -1;
        if (!b || !*e) return S_OK;
        Strs keys;
        if (drag.on) {
            Box* from = L.byId(drag.box);
            if (from && from->kind == 'F') { for (auto& i : from->items) if (std::find(drag.keys.begin(), drag.keys.end(), keyOf(i)) != drag.keys.end()) keys.push_back(adopt(i.id, L"")); }
            else keys = drag.keys;
        } else keys = take(d);
        if (b->kind == 'O') { // dropped on a loose icon: next to it
            POINT q = {b->rc.right + (b->rc.right - b->rc.left) / 2, b->rc.top + (b->rc.bottom - b->rc.top) / 3}; loosen(keys, q);
        } else moveItems(keys, b, at);
        if (b->open) SetTimer(b->wnd, T_SHUT, 700, nullptr);
        PostMessageW(mainWnd, WM_LATER, 0, 0);
        return S_OK;
    }
    static Strs take(IDataObject* d) {
        Strs keys; FORMATETC f = {CF_HDROP, nullptr, DVASPECT_CONTENT, -1, TYMED_HGLOBAL}; STGMEDIUM m = {};
        if (d->GetData(&f, &m) == S_OK) {
            HDROP h = (HDROP)m.hGlobal; UINT n = DragQueryFileW(h, 0xFFFFFFFF, nullptr, 0);
            for (UINT i = 0; i < n && i < 500; i++) { Str s(DragQueryFileW(h, i, nullptr, 0), 0); DragQueryFileW(h, i, &s[0], (UINT)s.size() + 1); if (!s.empty()) keys.push_back(adopt(s, L"")); }
            ReleaseStgMedium(&m); return keys;
        }
        f.cfFormat = (CLIPFORMAT)cfIdList; // things that are no files, like an app from the Start menu
        if (d->GetData(&f, &m) == S_OK) {
            CIDA* c = (CIDA*)GlobalLock(m.hGlobal);
            for (UINT i = 0; c && i < c->cidl && i < 500; i++) {
                PIDLIST_ABSOLUTE id = ILCombine((LPCITEMIDLIST)((BYTE*)c + c->aoffset[0]), (LPCITEMIDLIST)((BYTE*)c + c->aoffset[i + 1])); PWSTR path = nullptr, name = nullptr;
                if (id && SUCCEEDED(SHGetNameFromIDList(id, SIGDN_DESKTOPABSOLUTEPARSING, &path)) && SUCCEEDED(SHGetNameFromIDList(id, SIGDN_NORMALDISPLAY, &name))) keys.push_back(adopt(path, name));
                CoTaskMemFree(path); CoTaskMemFree(name); CoTaskMemFree(id);
            }
            GlobalUnlock(m.hGlobal); ReleaseStgMedium(&m);
        }
        return keys;
    }
};
static IDropTarget* newTarget(int box) { return new Target(box); }

static void dragItems(Box& b) {
    std::vector<int> list = shown(b); drag = {}; drag.on = true; drag.box = b.id; Data* d = new Data; Source* s = new Source; bool ours = true; const Item* first = nullptr; int count = 0;
    for (int n : list) {
        Item& i = b.items[n]; if (!i.sel) continue;
        if (!first) first = &i;
        count++; drag.keys.push_back(keyOf(i));
        if (i.kind != 'G' && i.kind != 'S' && i.id.compare(0, 2, L"::")) d->files.push_back(pathOf(i));
        ours &= i.kind == 'D';
    }
    if (!first) { d->Release(); s->Release(); drag.on = false; return; }
    int w = D(b, cellW()), h = D(b, cellH()); Canvas c(w, h); RECT r = {0, 0, w, h};
    drawItem(c, b, *first, r, false, r, 255);
    if (count > 1) { RECT q = {w - D(b, 34), D(b, 2), w - D(b, 8), D(b, 22)}; c.round(q, D(b, 10), palette[b.color % 8], 255); c.text(num(count), q, fontOf(D(b, 12), FW_SEMIBOLD), DT_CENTER | DT_VCENTER | DT_SINGLELINE, 0x101318, 255, false, r); }
    POINT p; GetCursorPos(&p);
    drag.ghost = CreateWindowExW(WS_EX_LAYERED | WS_EX_TRANSPARENT | WS_EX_TOPMOST | WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE, L"StowawayGhost", L"", WS_POPUP, p.x - w / 2, p.y - h / 3, w, h, nullptr, nullptr, inst, nullptr);
    c.show(drag.ghost, {p.x - w / 2, p.y - h / 3}, 190); ShowWindow(drag.ghost, SW_SHOWNOACTIVATE);
    // A link of ours may be copied or linked elsewhere, never moved: the real one isn't ours to move.
    DWORD e = 0, allowed = d->files.empty() ? DROPEFFECT_LINK : ours ? DROPEFFECT_COPY | DROPEFFECT_LINK | DROPEFFECT_MOVE : DROPEFFECT_COPY | DROPEFFECT_LINK;
    int id = b.id; bool folderBox = b.kind == 'F';
    DoDragDrop(d, s, allowed, &e);
    DestroyWindow(drag.ghost); drag.ghost = nullptr;
    if (drag.toDesk) {
        Strs keys = drag.keys;
        if (folderBox) { keys.clear(); if (Box* f = L.byId(id)) for (auto& i : std::vector<Item>(f->items)) if (i.sel) keys.push_back(adopt(i.id, L"")); }
        loosen(keys, drag.at);
    }
    drag.on = false; d->Release(); s->Release();
    if (Box* f = L.byId(id)) for (auto& i : f->items) i.sel = false;
    PostMessageW(mainWnd, WM_LATER, 0, 0);
}

// ---- typing a new name

static struct { HWND wnd; std::function<void(const Str&)> done; WNDPROC old; } typing;
static LRESULT CALLBACK editProc(HWND h, UINT m, WPARAM w, LPARAM l) {
    auto end = [&](bool ok) {
        if (!typing.wnd) return;
        wchar_t t[260]; GetWindowTextW(h, t, 260); auto done = typing.done; typing.wnd = nullptr; typing.done = nullptr; DestroyWindow(h);
        if (ok && !trim(t).empty()) done(trim(t));
    };
    if (m == WM_KEYDOWN && w == VK_RETURN) { end(true); return 0; }
    if (m == WM_KEYDOWN && w == VK_ESCAPE) { end(false); return 0; }
    if (m == WM_CHAR && (w == '\r' || w == 27)) return 0;
    if (m == WM_KILLFOCUS) { end(true); return 0; }
    return CallWindowProcW(typing.old, h, m, w, l);
}
static void type(RECT r, int dpi, const Str& text, std::function<void(const Str&)> done) {
    if (typing.wnd) SendMessageW(typing.wnd, WM_KEYDOWN, VK_ESCAPE, 0);
    typing.done = done;
    typing.wnd = CreateWindowExW(WS_EX_TOPMOST | WS_EX_TOOLWINDOW, L"EDIT", text.c_str(), WS_POPUP | WS_BORDER | WS_VISIBLE | ES_AUTOHSCROLL, r.left, r.top, r.right - r.left, r.bottom - r.top, mainWnd, nullptr, inst, nullptr);
    typing.old = (WNDPROC)SetWindowLongPtrW(typing.wnd, GWLP_WNDPROC, (LONG_PTR)editProc);
    SendMessageW(typing.wnd, WM_SETFONT, (WPARAM)fontOf(MulDiv(13, dpi, 96), FW_NORMAL), TRUE); SendMessageW(typing.wnd, EM_SETLIMITTEXT, 200, 0); SendMessageW(typing.wnd, EM_SETSEL, 0, -1);
    SetForegroundWindow(typing.wnd); SetFocus(typing.wnd);
}
static void renameBox(Box& b) {
    int id = b.id; RECT r = {b.rc.left + D(b, 18), b.rc.top + D(b, 4), b.rc.right - D(b, 10), b.rc.top + D(b, 27)};
    if (b.tab) { auto all = tabsOf(L, b); auto t = tabRects(b, all); for (size_t n = 0; n < all.size(); n++) if (all[n] == &b) { r.left = b.rc.left + t[n].left + D(b, 10); r.right = std::max<LONG>(b.rc.left + t[n].right, r.left + D(b, 140)); } }
    type(r, b.dpi, b.title, [id](const Str& t) { if (Box* x = L.byId(id)) { x->title = t; SetWindowTextW(x->wnd, t.c_str()); paint(*x); changed(); } });
}
static void renameItem(const Str& key) {
    Box* b; int at; if (!find(key, &b, &at)) return;
    Grid g = gridOf(*b); std::vector<int> list = shown(*b); int n = (int)(std::find(list.begin(), list.end(), at) - list.begin()); RECT c = cellOf(*b, g, n);
    RECT r = {b->rc.left + c.left, b->rc.top + c.top + D(*b, L.icon + 10), b->rc.left + c.right, b->rc.top + c.top + D(*b, L.icon + 33)}; int wide_ = D(*b, 150); if (r.right - r.left < wide_) r.right = r.left + wide_;
    Item& i = b->items[at]; Str label = labelOf(i);
    type(r, b->dpi, label, [key, label](const Str& t) {
        Box* b; int at; if (t == label || !find(key, &b, &at)) return;
        Item& i = b->items[at];
        if (i.kind == 'L' || i.kind == 'G') { i.name = t; paint(*b); changed(); return; }
        if (t.find_first_of(L"\\/:*?\"<>|") != Str::npos) { MessageBeep(MB_ICONWARNING); return; }
        Str full = baseName(i.id), tail = full.size() > label.size() && !i.folder ? full.substr(label.size()) : L"";
        startJob(JobRename, pathOf(i) + L"\n" + t + tail, {}, 0, {}, 0, 0, nullptr);
    });
}

// ---- opening and menus

static void openItems(const std::vector<Item*>& v) {
    for (auto i : v) { i->used++; if (!i->play.empty()) i->last = nowSeconds(); }
    putBack(false); changed(); Str in; for (auto i : v) in += (in.empty() ? L"" : L"\n") + pathOf(*i);
    if (!in.empty()) startJob(JobOpen, in, {}, 0, {}, 0, 0, nullptr);
}
static void openSelected(Box& b) { std::vector<Item*> v; for (auto& i : b.items) if (i.sel && i.here) v.push_back(&i); if (v.size() <= 15) openItems(v); }

static Str menuText(const Str& s) { Str t; for (wchar_t c : s) { t += c; if (c == '&') t += c; } return t; }
static int track(HMENU m, POINT p) {
    SetForegroundWindow(mainWnd);
    inMenu = true; int c = TrackPopupMenuEx(m, TPM_RETURNCMD | TPM_RIGHTBUTTON, p.x, p.y, mainWnd, nullptr); inMenu = false;
    PostMessageW(mainWnd, WM_NULL, 0, 0); DestroyMenu(m); return c;
}
static void line(HMENU m, int id, const wchar_t* t, bool tick = false, bool grey = false) { AppendMenuW(m, id ? MF_STRING | (tick ? MF_CHECKED : 0) | (grey ? MF_GRAYED : 0) : MF_SEPARATOR, id, t); }
static void sub(HMENU m, HMENU s, const wchar_t* t) { AppendMenuW(m, MF_POPUP | MF_STRING, (UINT_PTR)s, t); }

static void doAsked(int boxId, const Strs& keys, int code) {
    if (!code) return;
    if (code == AskRename && !keys.empty()) { renameItem(keys[0]); return; }
    if (code == AskOpened) { for (auto& k : keys) { Box* b; int n; if (find(k, &b, &n)) { Item& i = b->items[n]; i.used++; if (!i.play.empty()) i.last = nowSeconds(); } } putBack(false); changed(); byUse(); return; }
    Box* from = L.byId(boxId); Strs use = keys;
    if (from && from->kind == 'F' && code != AskTakeOut) { use.clear(); for (auto& i : std::vector<Item>(from->items)) if (std::find(keys.begin(), keys.end(), keyOf(i)) != keys.end()) use.push_back(adopt(i.id, L"")); }
    if (code == AskTakeOut) for (auto& k : keys) { Box* b; int n; if (!find(k, &b, &n)) continue; if (b->items[n].kind == 'G') L.gone.push_back(b->items[n].id); if (b->items[n].kind == 'G' || b->items[n].kind == 'L') b->items.erase(b->items.begin() + n); }
    if (code == AskLoose) { POINT p; GetCursorPos(&p); int m = from ? monAt({(from->rc.left + from->rc.right) / 2, from->rc.top}) : monAt(p); std::vector<RECT> t; for (auto b : L.boxes) if (b->wnd) t.push_back(b->rc); double s = mons[m].dpi / 96.0; RECT r = freeSpot(t, mons[m].work, (int)(cellW() * s), (int)(cellH() * s), (int)(8 * s)); loosen(use, {(r.left + r.right) / 2, r.top + (r.bottom - r.top) / 3}); }
    if (code >= AskMoveTo) if (Box* to = L.byId(code - AskMoveTo)) moveItems(use, to, -1);
    changed(); arrange();
}

static void itemMenu(Box& b, POINT p) {
    Strs keys; std::vector<Item*> v; bool games = false, links = b.kind != 'F'; Str in;
    for (auto& i : b.items) if (i.sel && i.here) { keys.push_back(keyOf(i)); v.push_back(&i); games |= i.kind == 'G'; links &= i.kind == 'L'; in += L"path\t" + escape(pathOf(i)) + L"\n"; }
    if (v.empty()) return;
    std::vector<Box*> to; for (auto x : L.boxes) if (x != &b && (x->kind == 'N' || x->kind == 'R')) to.push_back(x);
    if (games) {
        HMENU m = CreatePopupMenu(), t = CreatePopupMenu(); bool one = v.size() == 1;
        line(m, 1, one ? L"Play" : L"Open"); SetMenuDefaultItem(m, 1, FALSE);
        if (one && !v[0]->dir.empty()) line(m, 2, L"Open its folder");
        for (auto x : to) line(t, 100 + x->id, menuText(x->title).c_str());
        if (b.kind != 'O') { line(t, 0, L""); line(t, 3, L"No box, loose on the desktop"); }
        sub(m, t, L"Move to box"); if (one) line(m, 4, L"Change the name shown here");
        line(m, 0, L""); line(m, 5, one ? L"Don't show this game" : L"Don't show these games");
        int id = b.id, c = track(m, p);
        v.clear(); for (auto& k : keys) { Box* now; int n; if (find(k, &now, &n)) v.push_back(&now->items[n]); } // the desktop may have changed while the menu was open
        if (c == 1) openItems(v);
        if (c == 2 && !v.empty()) startJob(JobOpen, v[0]->dir, {}, 0, {}, 0, 0, nullptr);
        if (c > 2) doAsked(id, keys, c == 3 ? AskLoose : c == 4 ? AskRename : c == 5 ? AskTakeOut : c);
        return;
    }
    if (links) in += L"link\n";
    if (b.kind != 'O') in += L"loose\n";
    for (auto x : to) in += L"box\t" + num(x->id) + L"\t" + escape(x->title) + L"\n";
    if (DWORD id = startJob(JobMenu, in, {}, 0, p, 0, 0, [](Running& r) { for (size_t n = asked.size(); n--;) if (asked[n].id == r.id) asked.erase(asked.begin() + n); })) { asked.push_back({id, b.id, keys}); if (asked.size() > 8) asked.erase(asked.begin()); }
}

static void newBox(POINT p, wchar_t kind, const Str& path) {
    int m = monAt(p); double s = mons[m].dpi / 96.0; std::vector<RECT> t; for (auto b : L.boxes) if (b->wnd) t.push_back(b->rc);
    Box* b = L.add(kind, kind == 'F' ? (baseName(path).empty() ? path : baseName(path)) : L"New box"); b->path = path; b->color = b->id % 8;
    b->w = 4 * cellW() + 2 * PAD; b->h = 2 * cellH() + TITLE + 2 * PAD - 2;
    RECT r = freeSpot(t, mons[m].work, (int)(b->w * s + .5), (int)(b->h * s + .5), (int)(12 * s)); keepPlace(*b, r, mons[m], false);
    if (kind == 'F') { readFolderBox(*b); watch(); }
    if (hidden) setHidden(false);
    int id = b->id; arrange(); changed();
    if (kind != 'F') if (Box* x = L.byId(id)) renameBox(*x);
}
static void folderBox(POINT p) {
    startJob(JobPick, L"", {}, 2048, p, 0, 0, [p](Running& r) { Str f((wchar_t*)((BYTE*)r.job + r.job->outOff), r.job->outLen); if (!f.empty()) newBox(p, 'F', f); });
}
static void quit(bool normal) {
    if (ending) return;
    ending = true; save();
    NOTIFYICONDATAW n = {}; n.cbSize = sizeof n; n.hWnd = mainWnd; n.uID = 1; Shell_NotifyIconW(NIM_DELETE, &n);
    if (iconsAway && desk.list) {
        iconsAway = false; bool off = regNum(HKEY_CURRENT_USER, advanced, L"HideIcons", 0) != 0;
        if (off && !wereHidden && normal) SendMessageTimeoutW(desk.view, WM_COMMAND, 0x7402, 0, SMTO_ABORTIFHUNG, 2000, nullptr); // "Show desktop icons" got switched off meanwhile
        else if (!off) ShowWindowAsync(desk.list, SW_SHOWNA);
    }
    for (auto b : L.boxes) if (b->wnd) DestroyWindow(b->wnd);
    ExitProcess(0);
}

enum { M_HIDE = 1, M_NEW, M_FOLDER, M_ONE, M_SPLIT, M_NOGAMES, M_BACK, M_SORT, M_LOCK, M_SINGLE, M_START, M_ABOUT, M_QUIT, M_REMOVE, M_REPORT, M_KEY, M_UPDATE, M_JOIN, M_RULES, M_SPACE, M_NEWS, M_MIX, M_ICON = 30, M_SEE = 40, B_NAME = 60, B_ROLL, B_KEEP, B_SORT, B_FIT, B_REMOVE, B_OPEN, B_USE, B_SPLIT, B_RECENT, B_COLOR = 80, M_KIND = 200, M_KINDS = 300, M_EARLIER = 400, B_JOIN = 1000 };
static const int iconSizes[] = {32, 48, 64, 96}, sees[] = {25, 45, 62, 80, 100};
static bool updating, spacing; static void report(); static void keyWindow(); static void rulesWindow(); static void mixWindow(int from); static void diceClose(); static void news(bool now); static bool marked(); static void addTray();
static HWND rulesWnd, mixWnd;

static void setKind(const Str& t, bool on, int from) { // a box for one kind of game, or for two at once
    auto w = windows(); tagBox(L, t, on, from); closeGone(w); if (Box* b = L.byRole(L"tag:" + t)) newKind = shown(*b).empty() ? b->id : 0;
    arrange(); changed(); scan(true); for (auto b : L.boxes) if (starts(b->role, L"tag:")) paint(*b);
}

// ---- going back to an earlier layout

struct Early { Str path, text; }; static std::vector<Early> earlier;
static Str dayText(FILETIME f) { // "Today, 5:12 AM", "Wednesday, December 30, 11:40 PM"
    SYSTEMTIME u, t; FileTimeToSystemTime(&f, &u); SystemTimeToTzSpecificLocalTime(nullptr, &u, &t); FILETIME l; SystemTimeToFileTime(&t, &l); int d = localDay() - (int)((((ULONGLONG)l.dwHighDateTime << 32) | l.dwLowDateTime) / 864000000000ULL);
    wchar_t day[80] = L"", time[40] = L""; GetDateFormatEx(L"en-US", 0, &t, L"dddd, MMMM d", day, 80, nullptr); GetTimeFormatEx(LOCALE_NAME_USER_DEFAULT, TIME_NOSECONDS, &t, nullptr, time, 40);
    return (d == 0 ? L"Today" : d == 1 ? L"Yesterday" : Str(day)) + L", " + time;
}
static void findEarlier() { // only the ones that look different, from now and from each other
    earlier.clear(); Strs looks = {lookOf(L)};
    for (auto& k : keptLayouts()) {
        std::string t; Layout l; if (!readFile(k.path, t) || !readLayout(wide(t), l)) continue;
        int placed = 0; for (auto b : l.boxes) placed += !b->mon.empty() && b->kind != 'O'; Str s = lookOf(l); if (!placed || std::find(looks.begin(), looks.end(), s) != looks.end()) continue;
        looks.push_back(s); earlier.push_back({k.path, dayText(k.at) + (k.why == 1 ? L", before you went back" : k.why == 2 ? L", before you started over" : L"") + L"\t" + num(placed) + (placed == 1 ? L" box" : L" boxes")});
    }
}
static void goBackTo(const Str& path) {
    std::string t; Layout then; if (!readFile(path, t) || !readLayout(wide(t), then)) { MessageBoxW(mainWnd, L"That layout can't be read any more. Nothing was changed.", L"Stowaway", MB_OK | MB_ICONWARNING); return; }
    putBack(false); diceClose(); if (rulesWnd) DestroyWindow(rulesWnd); if (mixWnd) DestroyWindow(mixWnd);
    // How it is now is kept first, so that going back can be undone too.
    bool have = false; Str s = lookOf(L), old; FILETIME oldest = {~0u, ~0u}; for (auto& k : keptLayouts()) { std::string x; Layout l; have |= readFile(k.path, x) && readLayout(wide(x), l) && lookOf(l) == s; }
    for (int n = 0; n < 3; n++) { Str p = homeDir() + L"\\layout-back-" + num(n) + L".txt"; WIN32_FILE_ATTRIBUTE_DATA a; if (same(p, path)) continue; if (!GetFileAttributesExW(p.c_str(), GetFileExInfoStandard, &a)) { old = p; break; } if (CompareFileTime(&a.ftLastWriteTime, &oldest) < 0) { oldest = a.ftLastWriteTime; old = p; } }
    if (!have && !saveText(old, writeLayout(L))) { MessageBoxW(mainWnd, L"The present layout couldn't be saved first, so nothing was changed.", L"Stowaway", MB_OK | MB_ICONWARNING); return; }
    auto w = windows(); std::vector<std::pair<int, HWND>> was; for (auto b : L.boxes) was.push_back({b->id, b->wnd});
    dropBox = dropTab = nullptr; newKind = 0; goBack(L, then);
    for (auto b : L.boxes) for (auto& x : was) if (x.first == b->id && x.second) { b->wnd = x.second; x.second = nullptr; SetWindowTextW(b->wnd, b->title.c_str()); break; }
    for (auto b : then.boxes) b->wnd = nullptr;
    closeGone(w); dropFonts(); readFolderBoxes(); watch(); changed(); arrange(); scan(true); played(); watchPlayed(); setHidden(false); SetTimer(mainWnd, T_ICONS, 100, nullptr);
}
static void doMenu(int c, POINT p, int from = 0) { // from: the box whose menu it was
    if (c == M_REPORT) report();
    if (c == M_HIDE) { if (called) { putBack(true); setHidden(true); } else setHidden(!hidden); }
    if (c == M_KEY) keyWindow();
    if (c == M_RULES) rulesWindow();
    if (c == M_JOIN) { L.join = !L.join; changed(); }
    if (c == M_UPDATE && !updating) updating = startJob(JobUpdate, L"", {}, 0, p, 0, 0, [](Running&) { updating = false; }) != 0;
    if (c == M_SPACE) {
        if (spacing) { if (HWND w = FindWindowW(L"StowawaySpace", nullptr)) { if (IsIconic(w)) ShowWindow(w, SW_RESTORE); SetForegroundWindow(w); } return; }
        putBack(false); Str in; for (auto b : L.boxes) for (auto& i : b->items) { if (i.kind == 'G' && !i.icon.empty()) in += L"known\t" + escape(i.id) + L"\t" + escape(i.icon) + L"\n"; if (!i.key.empty() && i.last) in += L"last\t" + escape(i.key) + L"\t" + num(i.last) + L"\n"; }
        spacing = startJob(JobSpace, in, {}, 0, p, 0, 0, [](Running&) { spacing = false; }) != 0;
    }
    if (c == M_NEW) newBox(p, 'N', L"");
    if (c == M_FOLDER) folderBox(p);
    if (c == M_ONE || c == M_SPLIT) { auto w = windows(); splitGames(L, c == M_SPLIT, today()); closeGone(w); arrange(); changed(); watch(); scan(true); }
    if (c >= M_KIND && c < M_KINDS && c - M_KIND < (int)kindMenu.size()) { Str t = kindMenu[c - M_KIND]; setKind(t, !L.byRole(L"tag:" + t), from); }
    if (c >= M_EARLIER && c < M_EARLIER + 50 && c - M_EARLIER < (int)earlier.size()) goBackTo(Str(earlier[c - M_EARLIER].path));
    if (c == M_MIX) mixWindow(from);
    if (c == M_NEWS) { L.news = !L.news; addTray(); changed(); news(false); }
    if (c == M_NOGAMES) { L.games = false; changed(); watch(); scan(true); }
    if (c == M_BACK) { L.gone.erase(std::remove_if(L.gone.begin(), L.gone.end(), [](const Str& g) { return !starts(g, L"box:"); }), L.gone.end()); scan(true); }
    if (c == M_SORT) { L.sort = !L.sort; changed(); if (L.sort) scan(false); }
    if (c == M_LOCK) { L.lock = !L.lock; changed(); }
    if (c == M_SINGLE) { L.single = !L.single; changed(); }
    if (c == M_START) startWithWindows(!startsWithWindows());
    if (c == M_QUIT) quit(true);
    if (c == M_REMOVE) beginRemove();
    if (c == M_ABOUT) MessageBoxW(mainWnd, L"Stowaway " VERSION L"\n\nDouble-click an empty part of the desktop to hide the boxes, and again to show them.\nDouble-click a box's name to roll it up.\nCtrl and the mouse wheel over a box changes the icon size.\nThe key in this menu brings the boxes up over your windows. Then type a few letters to find something and press Enter to open it.\nRight-click a box's name to join it with another box, as tabs, or to split it off again. There you can also keep the games you played last on top.\n\"Go back to an earlier layout\" in this menu puts the boxes back as they were on another day.\nThe dice at the top of a box with games picks one for you.\n\nYour files stay in the folders they were in. A box only remembers which icons it shows, and something you drag in from elsewhere is a link to the real one. Stowaway goes online only to ask GitHub for its newest version: once a day for the mark on its icon, which you can turn off in this menu, and when you pick \"Check for updates\". Nothing is installed until you say so.\n\nFor your normal desktop, pick \"Put my normal desktop back\" in this menu. To take Stowaway off this PC, pick \"Remove Stowaway\".", L"Stowaway", MB_OK | MB_ICONINFORMATION);
    if (c >= M_ICON && c < M_ICON + 4) { L.icon = iconSizes[c - M_ICON]; dropFonts(); arrange(); changed(); }
    if (c >= M_SEE && c < M_SEE + 5) { L.see = sees[c - M_SEE]; for (auto b : L.boxes) paint(*b); changed(); }
}
static void commonMenu(HMENU m, bool tray = false) {
    HMENU g = CreatePopupMenu(), i = CreatePopupMenu(), s = CreatePopupMenu();
    line(g, M_ONE, L"All in one Games box", L.games && !L.split); line(g, M_SPLIT, L"A box for each shop", L.games && L.split); line(g, M_NOGAMES, L"Don't add my games", !L.games);
    // Kinds of game: first who you can play with, then the tags most of the games have.
    HMENU k = CreatePopupMenu(), kt = CreatePopupMenu(); kindMenu.clear(); int nt = 0;
    auto count = [](const Str& t) { for (auto& x : kinds) if (x.first == t) return x.second; return 0; };
    auto add = [&](HMENU to, const Str& t) { bool on = L.byRole(L"tag:" + t) != nullptr; kindMenu.push_back(t); line(to, M_KIND + (int)kindMenu.size() - 1, (menuText(t) + L"\t" + num(count(t))).c_str(), on); };
    for (auto& f : featureNames()) if (count(f) || L.byRole(L"tag:" + f)) add(k, f);
    auto by = kinds; std::stable_sort(by.begin(), by.end(), [](const std::pair<Str, int>& a, const std::pair<Str, int>& b) { return a.second > b.second; });
    auto isFeature = [](const Str& t) { for (auto& f : featureNames()) if (f == t) return true; return false; };
    std::vector<Str> top; for (auto& x : by) if (!isFeature(x.first) && ((nt++ < 40) || L.byRole(L"tag:" + x.first))) top.push_back(x.first);
    std::sort(top.begin(), top.end(), [](const Str& a, const Str& b) { return StrCmpLogicalW(a.c_str(), b.c_str()) < 0; });
    int row = 0; for (auto& t : top) { if (row && row % 20 == 0) { kindMenu.push_back(t); AppendMenuW(kt, MF_STRING | MF_MENUBARBREAK | (L.byRole(L"tag:" + t) ? MF_CHECKED : 0), M_KIND + (int)kindMenu.size() - 1, (menuText(t) + L"\t" + num(count(t))).c_str()); } else add(kt, t); row++; }
    if (!kindMenu.empty()) { bool mixed = false; for (auto b : L.boxes) if (starts(b->role, L"tag:") && b->role.find('|') != Str::npos) { if (!mixed) line(k, 0, L""); mixed = true; kindMenu.push_back(b->role.substr(4)); line(k, M_KIND + (int)kindMenu.size() - 1, (menuText(kindName(b->role.substr(4))) + L"\t" + num((long long)shown(*b).size())).c_str(), true); }
        line(k, 0, L""); if (!top.empty()) sub(k, kt, L"More kinds"); line(k, M_MIX, L"Two kinds at once..."); line(g, 0, L""); sub(g, k, L"A box for a kind of game"); }
    else { line(g, 0, L""); line(g, 0xFFFF, scanning ? L"A box for a kind of game (still looking)" : L"A box for a kind of game (Steam's notes couldn't be read)", false, true); DestroyMenu(k); DestroyMenu(kt); }
    bool some = false; for (auto& x : L.gone) some |= !starts(x, L"box:");
    line(g, 0, L""); line(g, M_BACK, L"Bring back games I took out", false, !some); if (tray) { line(g, 0, L""); line(g, M_SPACE, L"Space check..."); }
    const wchar_t* in[] = {L"Small", L"Medium", L"Large", L"Extra large"}; for (int k = 0; k < 4; k++) line(i, M_ICON + k, in[k], L.icon == iconSizes[k]);
    const wchar_t* sn[] = {L"Barely there", L"Light", L"Medium", L"Dark", L"Solid"}; for (int k = 0; k < 5; k++) line(s, M_SEE + k, sn[k], L.see == sees[k]);
    line(m, M_NEW, L"New box"); line(m, M_FOLDER, L"New box that shows a folder...");
    line(m, 0, L""); sub(m, g, L"Games"); sub(m, i, L"Icon size"); sub(m, s, L"Box background");
    line(m, M_SORT, L"Sort new icons by themselves", L.sort); line(m, M_RULES, L"Your own sorting rules...", !L.rules.empty()); line(m, M_LOCK, L"Lock the boxes in place", L.lock); line(m, M_JOIN, L"Dropping a box on another's name joins them", L.join); line(m, M_SINGLE, L"Open with one click", L.single);
    line(m, M_KEY, (L"Key to bring the boxes up...\t" + keyName(L.key) + (L.key && keyTaken ? L" (taken)" : L"")).c_str());
}
static void trayMenu() {
    HMENU m = CreatePopupMenu(); POINT p; GetCursorPos(&p);
    line(m, M_HIDE, hidden ? L"Show the boxes" : L"Hide the boxes"); SetMenuDefaultItem(m, M_HIDE, FALSE); line(m, 0, L"");
    commonMenu(m, true);
    line(m, 0, L""); line(m, M_START, L"Start with Windows", startsWithWindows()); line(m, M_ABOUT, L"How it works"); line(m, M_UPDATE, (L"Check for updates" + (marked() ? L" (" + L.newest + L" is out)" : Str())).c_str(), false, updating); line(m, M_NEWS, L"Show a mark when an update is out", L.news); line(m, M_REPORT, L"Save a report of what it sees"); line(m, 0, L"");
    findEarlier(); HMENU e = CreatePopupMenu(); for (size_t n = 0; n < earlier.size(); n++) line(e, M_EARLIER + (int)n, menuText(earlier[n].text).c_str());
    if (earlier.empty()) { DestroyMenu(e); line(m, 0xFFFF, L"Go back to an earlier layout (none that differs yet)", false, true); } else sub(m, e, L"Go back to an earlier layout");
    line(m, M_QUIT, L"Put my normal desktop back"); line(m, M_REMOVE, L"Remove Stowaway...");
    doMenu(track(m, p), p);
}
static void joined(Box& b) { // it shows now, in the place of the others, as high as they were
    for (auto x : tabsOf(L, b)) if (x != &b && x->wnd && b.wnd) { order(b.wnd, x->wnd); break; }
    arrange(); changed();
}
static void pickTab(Box& b) {
    if (b.front) return;
    Box* was = nullptr; for (auto x : tabsOf(L, b)) if (x->front) was = x;
    if (was) { was->over = false; was->hot = -1; was->hotPart = 0; for (auto& i : was->items) i.sel = false; }
    showTab(L, b); if (was && was->wnd && b.wnd) order(b.wnd, was->wnd);
    placeAll(L, mons, TITLE); put(b); if (was) put(*was);
    if (b.open) SetTimer(b.wnd, T_SHUT, 700, nullptr);
    SetFocus(b.wnd); askIcons(); changed();
}
static void boxMenu(Box& b, POINT p) {
    HMENU m = CreatePopupMenu(), c = CreatePopupMenu(), all = CreatePopupMenu(), j = CreatePopupMenu(); int id = b.id, others = 0;
    line(m, B_NAME, L"Rename"); for (int k = 0; k < 8; k++) line(c, B_COLOR + k, colorNames[k], b.color % 8 == k); sub(m, c, L"Color");
    if (b.kind == 'F') line(m, B_OPEN, L"Open this folder");
    line(m, B_ROLL, b.rolled ? L"Keep it open" : L"Roll up"); line(m, B_KEEP, L"Stay when the others are hidden", b.keep);
    if (b.kind != 'F') { line(m, B_SORT, L"Sort by name"); line(m, B_USE, L"Most used first", b.byUse); bool game = b.recent; for (auto& i : b.items) game |= !i.play.empty(); if (game) line(m, B_RECENT, L"Recently played on top", b.recent); }
    line(m, B_FIT, L"Fit to its icons");
    for (auto x : L.boxes) if (x != &b && x->kind != 'O' && !(b.tab && x->tab == b.tab)) { line(j, B_JOIN + x->id, menuText(x->title).c_str()); others++; }
    if (others) sub(m, j, L"Join with"); else DestroyMenu(j);
    if (b.tab) line(m, B_SPLIT, L"Split off (a box of its own again)");
    line(m, B_REMOVE, b.kind == 'R' ? L"This box can't be removed: it holds what no other box does" : b.kind == 'F' ? L"Remove this box (the folder stays)" : starts(b.role, L"tag:") ? (b.role.find('|') != Str::npos ? L"Remove this box (its games go back to their other boxes)" : L"Remove this box (its games go back to Games)") : L"Remove this box (its icons go to Everything else)", false, b.kind == 'R');
    line(m, 0, L""); commonMenu(all); sub(m, all, L"All boxes"); line(m, M_NEW, L"New box"); line(m, M_HIDE, L"Hide the boxes");
    int k = track(m, p); Box* x = L.byId(id);
    if (!x || !k) return;
    if (k >= B_JOIN) { if (Box* to = L.byId(k - B_JOIN)) { joinBox(L, *x, *to); joined(*x); } return; }
    if (k == B_SPLIT) { // next to where it was, as large as it was
        int m = monAt({(x->rc.left + x->rc.right) / 2, (x->rc.top + x->rc.bottom) / 2}); double s = mons[m].dpi / 96.0; RECT at = x->rc; splitBox(L, *x); std::vector<RECT> t = {at}; for (auto o : L.boxes) if (o != x && o->front && !o->mon.empty()) t.push_back(o->rc);
        keepPlace(*x, freeSpot(t, mons[m].work, (int)(x->w * s + .5), (int)(x->h * s + .5), (int)(12 * s)), mons[m], false); arrange(); changed(); return;
    }
    if (k < B_NAME || k >= M_KIND) { doMenu(k, p, id); return; }
    if (k == B_NAME) { renameBox(*x); return; }
    if (k >= B_COLOR && k < B_COLOR + 8) x->color = k - B_COLOR;
    if (k == B_USE) { x->byUse = !x->byUse; if (x->byUse) sortByUse(*x); }
    if (k == B_RECENT) { x->recent = !x->recent; x->scroll = 0; x->hot = x->focus = -1; if (x->recent) { played(); rankPlayed(*x); watchPlayed(); } }
    if (k == B_OPEN) startJob(JobOpen, x->path, {}, 0, {}, 0, 0, nullptr);
    if (k == B_ROLL) { x->rolled = !x->rolled; x->open = false; }
    if (k == B_KEEP) x->keep = !x->keep;
    if (k == B_FIT) { fit(*x); if (x->rolled) x->rolled = false; }
    if (k == B_SORT) { x->byUse = false; std::stable_sort(x->items.begin(), x->items.end(), [](const Item& a, const Item& c) { return a.folder != c.folder ? a.folder : StrCmpLogicalW(labelOf(a).c_str(), labelOf(c).c_str()) < 0; }); }
    if (k == B_REMOVE) { HWND w = x->wnd; if (x->kind == 'F') { L.boxes.erase(std::find(L.boxes.begin(), L.boxes.end(), x)); delete x; } else if (starts(x->role, L"tag:")) tagBox(L, x->role.substr(4), false); else L.remove(x); DestroyWindow(w); watch(); scan(true); }
    arrange(); changed();
}

// ---- the mouse and keys on a box

static struct { int id, edges; bool down, moving; POINT from; RECT rc; int item; bool wasSel; int tab, over; } grab; // tab: the name it was taken by; over: the box it would join
static bool movingBox() { return grab.down && grab.moving; }
static int edgesAt(const Box& b, POINT p) {
    if (L.lock || b.kind == 'O') return 0;
    int w = b.rc.right - b.rc.left, h = b.rc.bottom - b.rc.top, k = D(b, 6), c = D(b, 14), e = 0;
    if (p.x < k) e |= EL;
    if (p.x >= w - k) e |= ER;
    if (closed(b)) return e;
    if (p.y < k / 2) e |= ET;
    if (p.y >= h - k) e |= EB;
    if (e & (ET | EB)) { if (p.x < c) e |= EL; if (p.x >= w - c) e |= ER; }
    if (e & (EL | ER)) { if (p.y >= h - c) e |= EB; }
    return e;
}
static int itemAt(const Box& b, POINT p) {
    if (closed(b)) return -1;
    Grid g = gridOf(b); if (p.y < g.title || p.x < g.x0 || p.x >= g.x0 + g.cw * g.cols) return -1;
    int n = (p.y - g.y0 + b.scroll) / g.ch * g.cols + (p.x - g.x0) / g.cw;
    if (p.y < g.y0 || n < 0 || n >= (int)shown(b).size()) return -1;
    return n;
}
static int partAt(const Box& b, POINT p) { // 1 the dots, 2 the arrow, 4 the dice, 3 the rest of the name bar
    if (b.kind == 'O' || p.y >= D(b, TITLE)) return 0;
    int w = b.rc.right - b.rc.left;
    return p.x >= w - D(b, 32) ? 1 : p.x >= w - D(b, 56) ? 2 : p.x >= w - D(b, 77) && hasDice(b) ? 4 : 3;
}
static void unselect(Box* but) { for (auto b : L.boxes) if (b != but) { bool any = false; for (auto& i : b->items) { any |= i.sel; i.sel = false; } if (any) paint(*b); } }
static void raise(Box& b) { for (auto o : L.boxes) { RECT k; if (o != &b && o->wnd && IntersectRect(&k, &o->rc, &b.rc)) order(o->wnd, b.wnd); } }
static void openRolled(Box& b, bool open) { if (!b.rolled || b.open == open) return; b.open = open; b.scroll = 0; placeAll(L, mons, TITLE); put(b); if (open) raise(b); }
static void roll(Box& b) { b.rolled = !b.rolled; b.open = false; placeAll(L, mons, TITLE); put(b); changed(); }

static void moveBox(Box& b, POINT p) {
    std::vector<RECT> others; for (auto o : L.boxes) if (o != &b && o->wnd && IsWindowVisible(o->wnd)) others.push_back(o->rc);
    int dx = p.x - grab.from.x, dy = p.y - grab.from.y, m = monAt(p); RECT r = grab.rc;
    if (grab.edges) {
        m = monAt({(b.rc.left + b.rc.right) / 2, (b.rc.top + b.rc.bottom) / 2});
        if (grab.edges & EL) r.left += dx;
        if (grab.edges & ER) r.right += dx;
        if (grab.edges & ET) r.top += dy;
        if (grab.edges & EB) r.bottom += dy;
        snapSize(r, grab.edges, mons[m].work, others, D(b, REACH), D(b, cellW() + 2 * PAD), D(b, closed(b) ? TITLE : TITLE + 40));
        b.rc = r; put(b); return;
    }
    if (mons[m].dpi != b.dpi) { // another screen with another scale: keep the same spot under the pointer
        double s = (double)mons[m].dpi / b.dpi; b.dpi = mons[m].dpi;
        LONG w = (LONG)((grab.rc.right - grab.rc.left) * s + .5), h = (LONG)((grab.rc.bottom - grab.rc.top) * s + .5), gx = (LONG)((grab.from.x - grab.rc.left) * s), gy = (LONG)((grab.from.y - grab.rc.top) * s);
        grab.rc = {grab.from.x - gx, grab.from.y - gy, grab.from.x - gx + w, grab.from.y - gy + h}; r = grab.rc;
    }
    OffsetRect(&r, dx, dy);
    if (GetKeyState(VK_CONTROL) >= 0) snapMove(r, mons[m].work, others, D(b, REACH));
    bool size = r.right - r.left != b.rc.right - b.rc.left; b.rc = r;
    Box* on = nullptr; if (L.join) for (auto o : L.boxes) if (o != &b && o->kind != 'O' && o->wnd && IsWindowVisible(o->wnd) && PtInRect(&o->rc, p) && p.y < o->rc.top + D(*o, TITLE)) on = o;
    if ((on ? on->id : 0) != grab.over) { Box* old = L.byId(grab.over); grab.over = on ? on->id : 0; dropBox = on; if (old) paint(*old); if (on) paint(*on); }
    if (size) { put(b); askIcons(); } else SetWindowPos(b.wnd, nullptr, r.left, r.top, 0, 0, SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE | SWP_NOOWNERZORDER);
}
static void dropBoxHere(Box& b) { // the end of moving or sizing
    int m = monAt({(b.rc.left + b.rc.right) / 2, (b.rc.top + b.rc.bottom) / 2}); double h = b.h;
    keepPlace(b, b.rc, mons[m], grab.edges != 0);
    if (closed(b)) b.h = h;
    if (Box* to = L.byId(grab.over)) { grab.over = 0; dropBox = nullptr; for (auto x : tabsOf(L, b)) if (x != &b) joinBox(L, *x, *to); joinBox(L, b, *to); joined(b); return; }
    arrange(); changed();
}

// ---- type to find: only while the key brought the boxes up, so nothing is read at any other time

static Str typed; static int pickAt; static HWND findWnd; static int findDpi = 96;
static int F(double v) { return (int)(v * findDpi / 96 + .5); }
static std::vector<Item*> hits() { // the best ones; as good means the most opened first
    struct Hit { Item* i; int score; }; std::vector<Hit> v;
    for (auto b : L.boxes) for (auto& i : b->items) if (i.here) { int s = fits(labelOf(i), typed); if (s >= 0) v.push_back({&i, s + (i.dead ? 100 : 0)}); }
    std::stable_sort(v.begin(), v.end(), [](const Hit& a, const Hit& c) { return a.score != c.score ? a.score < c.score : a.i->used != c.i->used ? a.i->used > c.i->used : StrCmpLogicalW(labelOf(*a.i).c_str(), labelOf(*c.i).c_str()) < 0; });
    std::vector<Item*> o; for (auto& x : v) if (o.size() < 8) o.push_back(x.i);
    return o;
}
static std::vector<uint32_t> smaller(const Item& i, int to) { // the picture at another size, each point the average of what it covers
    std::vector<uint32_t> o(to * to); int big = std::max(i.w, i.h);
    for (int y = 0; y < to; y++) for (int x = 0; x < to; x++) {
        int x0 = x * big / to, x1 = std::max(x0 + 1, (x + 1) * big / to), y0 = y * big / to, y1 = std::max(y0 + 1, (y + 1) * big / to); unsigned s[4] = {}, n = 0;
        for (int v = y0; v < y1; v++) for (int u = x0; u < x1; u++, n++) if (u < i.w && v < i.h) { uint32_t p = i.px[v * i.w + u]; for (int k = 0; k < 4; k++) s[k] += p >> (k * 8) & 255; }
        for (int k = 0; k < 4; k++) o[y * to + x] |= s[k] / n << (k * 8);
    }
    return o;
}
static void paintFind() {
    if (!findWnd || mons.empty()) return;
    POINT p; GetCursorPos(&p); static int m; if (typed.empty() || m >= (int)mons.size()) m = monAt(p); const RECT& at = mons[m].work; findDpi = mons[m].dpi;
    std::vector<Item*> v = typed.empty() ? std::vector<Item*>() : hits(); pickAt = std::max(0, std::min(pickAt, (int)v.size() - 1));
    int w = F(typed.empty() ? 300 : 460), top = F(typed.empty() ? 40 : 50), row = F(42), h = top + (typed.empty() ? 0 : std::max<int>(1, (int)v.size()) * row + F(8)); Canvas c(w, h); if (!c.px) return;
    RECT all = {0, 0, w, h}; c.round(all, F(12), 0x12151C, 246); c.ring(all, F(12), 0xFFFFFF, 60, std::max(1, F(1)));
    if (typed.empty()) c.text(L"Type a few letters to find something", all, fontOf(F(13), FW_NORMAL), DT_CENTER | DT_VCENTER | DT_SINGLELINE, 0xFFFFFF, 170, false, all);
    else {
        c.text(typed, {F(18), 0, w - F(18), top}, fontOf(F(19), FW_SEMIBOLD), DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS, 0xFFFFFF, 245, false, all);
        if (v.empty()) c.text(L"Nothing in your boxes has that in its name", {F(18), top, w - F(18), top + row}, fontOf(F(13), FW_NORMAL), DT_LEFT | DT_VCENTER | DT_SINGLELINE, 0xFFFFFF, 150, false, all);
        for (int n = 0; n < (int)v.size(); n++) {
            const Item& i = *v[n]; const Box* in = nullptr; for (auto b : L.boxes) for (auto& x : b->items) if (&x == &i) in = b;
            int y = top + n * row, s = F(28); if (n == pickAt) c.round({F(6), y, w - F(6), y + row}, F(8), palette[in->color % 8], 90);
            if (!i.px.empty()) { auto q = smaller(i, s); c.image(F(16), y + (row - s) / 2, q.data(), s, s, i.dead ? 110 : 255, i.dead, all); }
            c.text(labelOf(i), {F(56), y, w - F(130), y + row}, fontOf(F(14), FW_NORMAL), DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS, 0xFFFFFF, i.dead ? 130 : 240, false, all);
            if (in->kind != 'O') c.text(in->title, {w - F(124), y, w - F(18), y + row}, fontOf(F(12), FW_NORMAL), DT_RIGHT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS, 0xFFFFFF, 130, false, all);
        }
    }
    LONG_PTR ex = GetWindowLongPtrW(findWnd, GWL_EXSTYLE), now = typed.empty() ? ex | WS_EX_TRANSPARENT : ex & ~(LONG_PTR)WS_EX_TRANSPARENT; if (now != ex) SetWindowLongPtrW(findWnd, GWL_EXSTYLE, now); // the hint is in nobody's way
    POINT to = {(at.left + at.right - w) / 2, at.top + (at.bottom - at.top) * 16 / 100}; c.show(findWnd, to, 255);
    SetWindowPos(findWnd, HWND_TOPMOST, to.x, to.y, w, h, SWP_NOACTIVATE | SWP_SHOWWINDOW);
}
static void findStart() {
    typed.clear(); pickAt = 0;
    if (!findWnd) findWnd = CreateWindowExW(WS_EX_LAYERED | WS_EX_TOPMOST | WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE | WS_EX_TRANSPARENT, L"StowawayFind", L"", WS_POPUP, 0, 0, 1, 1, nullptr, nullptr, inst, nullptr);
    paintFind();
}
static void findEnd() { typed.clear(); if (findWnd) DestroyWindow(findWnd); findWnd = nullptr; }
static void openHit(int n) { auto v = hits(); if (n >= 0 && n < (int)v.size()) openItems({v[n]}); }
static bool findKey(UINT m, WPARAM w) { // true: it was for the search
    if (!called || typing.wnd) return false;
    if (m == WM_CHAR) {
        if (w == 127) typed.clear(); // Ctrl and Backspace
        else if (w == 8) { if (typed.empty()) return true; typed.pop_back(); }
        else if (w < 32 || (w == ' ' && typed.empty())) return w == ' ';
        else if (typed.size() < 60) typed += (wchar_t)w;
        pickAt = 0; paintFind(); return true;
    }
    if (typed.empty()) return false;
    if (w == VK_ESCAPE) { typed.clear(); paintFind(); return true; }
    if (w == VK_RETURN) { openHit(pickAt); return true; }
    if (w == VK_DOWN || w == VK_UP || w == VK_TAB) { int n = (int)hits().size(), d = w == VK_UP || (w == VK_TAB && GetKeyState(VK_SHIFT) < 0) ? -1 : 1; if (n) pickAt = (pickAt + d + n) % n; paintFind(); return true; }
    return w == VK_LEFT || w == VK_RIGHT || w == VK_HOME || w == VK_END;
}
static LRESULT CALLBACK findProc(HWND h, UINT m, WPARAM w, LPARAM l) {
    if (m == WM_MOUSEACTIVATE) return MA_NOACTIVATE;
    if ((m == WM_MOUSEMOVE || m == WM_LBUTTONUP) && !typed.empty()) {
        int y = GET_Y_LPARAM(l) - F(50), n = y < 0 ? -1 : y / F(42);
        if (m == WM_LBUTTONUP) openHit(n); else if (n >= 0 && n != pickAt && n < (int)hits().size()) { pickAt = n; paintFind(); }
        return 0;
    }
    return DefWindowProcW(h, m, w, l);
}

// ---- the dice: one game of a box, by chance

static struct { HWND wnd; int box, dpi, hot; Str key; Strs had; } dice;
static int G(double v) { return (int)floor(v * dice.dpi / 96 + .5); }
static void diceClose() { HWND w = dice.wnd; dice.wnd = nullptr; if (w) DestroyWindow(w); }
static Item* diceItem() { Box* b; int n; return dice.wnd && find(dice.key, &b, &n) && b->items[n].here ? &b->items[n] : nullptr; }
static RECT diceButton(int k) { return {G(k ? 156 : 16), G(92), G(k ? 284 : 148), G(122)}; } // 0 play, 1 roll again
static bool diceRoll() { // none comes twice until all had their turn
    Box* b = L.byId(dice.box); if (!b) return false;
    std::vector<int> all = playable(*b), v; if (all.empty()) return false;
    for (int n : all) if (std::find(dice.had.begin(), dice.had.end(), keyOf(b->items[n])) == dice.had.end()) v.push_back(n);
    if (v.empty()) { Str last = dice.key; dice.had.clear(); for (int n : all) if (all.size() == 1 || keyOf(b->items[n]) != last) v.push_back(n); }
    LARGE_INTEGER t; QueryPerformanceCounter(&t); static ULONGLONG x = (ULONGLONG)t.QuadPart ^ GetTickCount64() << 20; x ^= (ULONGLONG)t.QuadPart; x += 0x9E3779B97F4A7C15ull; ULONGLONG z = x; z = (z ^ z >> 30) * 0xBF58476D1CE4E5B9ull; z = (z ^ z >> 27) * 0x94D049BB133111EBull; z ^= z >> 31;
    dice.key = keyOf(b->items[v[z % v.size()]]); dice.had.push_back(dice.key); return true;
}
static void dicePaint() {
    Item* i = diceItem(); Box* b = L.byId(dice.box); if (!i || !b) { diceClose(); return; }
    int w = G(300), h = G(138); Canvas c(w, h); if (!c.px) return; RECT all = {0, 0, w, h}; uint32_t tint = palette[b->color % 8]; int s = G(48);
    c.round(all, G(12), 0x12151C, 246); c.ring(all, G(12), 0xFFFFFF, 60, std::max(1, G(1)));
    if (!i->px.empty()) { auto q = smaller(*i, s); c.image(G(16), G(20), q.data(), s, s, 255, false, all); } else c.round({G(16), G(20), G(16) + s, G(20) + s}, G(8), 0xFFFFFF, 22);
    bool steam = false; for (auto x : L.boxes) for (auto& y : x->items) steam |= y.shop == L"steam" && y.last;
    c.text(labelOf(*i), {G(78), G(18), w - G(14), G(58)}, fontOf(G(15), FW_SEMIBOLD), DT_LEFT | DT_WORDBREAK | DT_END_ELLIPSIS | DT_EDITCONTROL, 0xFFFFFF, 245, false, all);
    c.text(i->last ? L"Last played " + agoText(i->last, nowSeconds()) : i->shop == L"steam" && steam ? L"Steam has no play recorded" : L"", {G(78), G(60), w - G(14), G(78)}, fontOf(G(12), FW_NORMAL), DT_LEFT | DT_SINGLELINE | DT_END_ELLIPSIS, 0xFFFFFF, 150, false, all);
    for (int k = 0; k < 2; k++) { RECT r = diceButton(k); c.round(r, G(7), k ? 0xFFFFFF : tint, k ? (dice.hot == k ? 60 : 30) : dice.hot == k ? 255 : 200); c.text(k ? L"Roll again" : L"Play", r, fontOf(G(13), FW_SEMIBOLD), DT_CENTER | DT_VCENTER | DT_SINGLELINE, k ? 0xFFFFFF : 0x12151C, 245, false, all); }
    int m = monAt({(b->rc.left + b->rc.right) / 2, b->rc.top}); const RECT& at = mons[m].work; POINT to = {std::max(at.left, std::min(b->rc.right - w, at.right - w)), std::max(at.top, std::min(b->rc.top + D(*b, TITLE) + G(4), at.bottom - h))};
    c.show(dice.wnd, to, 255); SetWindowPos(dice.wnd, HWND_TOPMOST, to.x, to.y, w, h, SWP_NOACTIVATE | SWP_SHOWWINDOW);
}
static void dicePress(int k) {
    if (k == 1) { if (diceRoll()) dicePaint(); else diceClose(); }
    if (k == 0) { Item* i = diceItem(); diceClose(); if (i) openItems({i}); }
}
static void diceOpen(Box& b) {
    diceClose(); dice.box = b.id; dice.dpi = b.dpi; dice.hot = -1; dice.key.clear(); dice.had.clear(); if (!diceRoll()) return;
    dice.wnd = CreateWindowExW(WS_EX_LAYERED | WS_EX_TOPMOST | WS_EX_TOOLWINDOW, L"StowawayDice", L"Pick for me", WS_POPUP, 0, 0, 1, 1, nullptr, nullptr, inst, nullptr); if (!dice.wnd) return;
    dicePaint(); if (dice.wnd) { SetForegroundWindow(dice.wnd); SetFocus(dice.wnd); }
}
static LRESULT CALLBACK diceProc(HWND h, UINT m, WPARAM w, LPARAM l) {
    if (h != dice.wnd) return DefWindowProcW(h, m, w, l);
    auto on = [&] { POINT p = {GET_X_LPARAM(l), GET_Y_LPARAM(l)}; for (int k = 0; k < 2; k++) { RECT r = diceButton(k); if (PtInRect(&r, p)) return k; } return -1; };
    switch (m) {
    case WM_MOUSEMOVE: { int k = on(); if (k != dice.hot) { dice.hot = k; dicePaint(); } return 0; }
    case WM_LBUTTONUP: dicePress(on()); return 0;
    case WM_KEYDOWN: if (w == VK_ESCAPE) diceClose(); else if (w == VK_RETURN) dicePress(0); else if (w == VK_SPACE) dicePress(1); return 0;
    case WM_ACTIVATE: if (LOWORD(w) == WA_INACTIVE) PostMessageW(h, WM_CLOSE, 0, 0); return 0; // a click elsewhere
    case WM_CLOSE: diceClose(); return 0;
    }
    return DefWindowProcW(h, m, w, l);
}

static LRESULT CALLBACK boxProc(HWND h, UINT m, WPARAM w, LPARAM l) {
    if (m == WM_NCCREATE) SetWindowLongPtrW(h, GWLP_USERDATA, (LONG_PTR)((CREATESTRUCTW*)l)->lpCreateParams);
    if (m == WM_DESTROY) RevokeDragDrop(h);
    Box* b = L.byId((int)GetWindowLongPtrW(h, GWLP_USERDATA));
    if (!b || (b->wnd && b->wnd != h)) return DefWindowProcW(h, m, w, l);
    POINT p = {GET_X_LPARAM(l), GET_Y_LPARAM(l)};
    switch (m) {
    case WM_WINDOWPOSCHANGING: if (!allowOrder) ((WINDOWPOS*)l)->flags |= SWP_NOZORDER; break; // boxes stay at the bottom, whatever is clicked
    case WM_NCDESTROY: if (b->wnd == h) b->wnd = nullptr; break; // also when Explorer takes them along
    case WM_ERASEBKGND: return 1;
    case WM_DPICHANGED: if (!grab.down) SetTimer(mainWnd, T_SCREENS, 700, nullptr); return 0;
    case WM_CLOSE: if (GetKeyState(VK_MENU) < 0 && !called && desk.top) PostMessageW(desk.top, WM_CLOSE, 0, 0); return 0; // Alt+F4 does what it does on the desktop; a box never closes
    case WM_SETCURSOR: {
        POINT q; GetCursorPos(&q); q.x -= b->rc.left; q.y -= b->rc.top; int e = grab.down ? grab.edges : edgesAt(*b, q);
        SetCursor(LoadCursor(nullptr, e == EL || e == ER ? IDC_SIZEWE : e == ET || e == EB ? IDC_SIZENS : e == (EL | ET) || e == (ER | EB) ? IDC_SIZENWSE : e ? IDC_SIZENESW : IDC_ARROW)); return TRUE; }
    case WM_MOUSEMOVE: {
        if (grab.down && grab.id == b->id) {
            POINT q; GetCursorPos(&q);
            if (!(w & MK_LBUTTON)) { ReleaseCapture(); return 0; }
            if (!grab.moving && abs(q.x - grab.from.x) < D(*b, 8) && abs(q.y - grab.from.y) < D(*b, 8)) return 0; // a click with a hand that isn't quite still
            if (grab.item >= 0) { grab.down = false; ReleaseCapture(); dragItems(*b); return 0; }
            if (L.lock) return 0;
            if (!grab.moving) { grab.moving = true; if (b->away) b->away = false; if (!grab.edges) for (auto o : L.boxes) if (o != b && o->wnd) order(o->wnd, b->wnd); } // the one in your hand is on top
            moveBox(*b, q); return 0;
        }
        TRACKMOUSEEVENT t = {sizeof t, TME_LEAVE, h, 0}; TrackMouseEvent(&t); // each time: sizing and dragging can make Windows forget it
        if (!b->over) { b->over = true; paint(*b); if (closed(*b)) SetTimer(h, T_OPEN, 180, nullptr); }
        int hot = itemAt(*b, p), part = partAt(*b, p);
        if (hot != b->hot || part != b->hotPart) { b->hot = hot; b->hotPart = part; paint(*b); }
        return 0; }
    case WM_MOUSELEAVE: b->over = false; b->hot = -1; b->hotPart = 0; byUse(); paint(*b); KillTimer(h, T_OPEN); if (b->open) SetTimer(h, T_SHUT, 350, nullptr); return 0;
    case WM_TIMER:
        KillTimer(h, w);
        if (w == T_OPEN && b->over && !grab.down) { openRolled(*b, true); SetTimer(h, T_SHUT, 400, nullptr); } // looks by itself whether the mouse is still there: Windows doesn't always say that it left
        if (w == T_SHUT) { POINT q; GetCursorPos(&q); if (drag.on || typing.wnd || PtInRect(&b->rc, q) || !asked.empty()) SetTimer(h, T_SHUT, 400, nullptr); else openRolled(*b, false); }
        return 0;
    case WM_LBUTTONDOWN: case WM_LBUTTONDBLCLK: {
        SetFocus(h); unselect(b); int n = itemAt(*b, p), e = edgesAt(*b, p), part = partAt(*b, p); std::vector<int> list = shown(*b); POINT q; GetCursorPos(&q);
        if (!e && part == 1) { boxMenu(*b, {b->rc.right - D(*b, 32), b->rc.top + D(*b, TITLE)}); return 0; }
        if (!e && part == 4) { if (m == WM_LBUTTONDOWN) diceOpen(*b); return 0; }
        if (!e && (part == 2 || (part == 3 && m == WM_LBUTTONDBLCLK))) { roll(*b); return 0; }
        if (!e && n >= 0 && m == WM_LBUTTONDBLCLK && !L.single) { for (auto& i : b->items) i.sel = false; b->items[list[n]].sel = true; openSelected(*b); return 0; }
        grab = {}; grab.id = b->id; grab.down = true; grab.from = q; grab.rc = b->rc; grab.edges = e; grab.item = e ? -1 : n; if (Box* t = e ? nullptr : tabAt(*b, p)) grab.tab = t->id;
        if (!e && !part && n < 0) grab.down = false; // empty space inside
        if (n >= 0 && !e) {
            Item& i = b->items[list[n]]; grab.wasSel = i.sel;
            if (w & MK_CONTROL) i.sel = !i.sel;
            else if (w & MK_SHIFT && b->focus >= 0) { for (size_t k = 0; k < list.size(); k++) b->items[list[k]].sel = (int)k >= std::min(n, b->focus) && (int)k <= std::max(n, b->focus); }
            else if (!i.sel) { for (auto& x : b->items) x.sel = false; i.sel = true; }
            if (!(w & MK_SHIFT)) b->focus = n;
        } else if (!(w & MK_CONTROL)) for (auto& x : b->items) x.sel = false;
        if (grab.down) SetCapture(h);
        paint(*b); return 0; }
    case WM_LBUTTONUP: {
        bool was = grab.down && grab.id == b->id, moved = grab.moving; int n = grab.item; grab.down = false; if (GetCapture() == h) ReleaseCapture();
        if (was && moved) dropBoxHere(*b);
        else if (was && grab.tab && grab.tab != b->id) { if (Box* t = L.byId(grab.tab)) pickTab(*t); }
        else if (was && n >= 0 && !(w & (MK_CONTROL | MK_SHIFT))) {
            std::vector<int> list = shown(*b); if (n < (int)list.size()) { for (auto& x : b->items) x.sel = false; b->items[list[n]].sel = true; paint(*b); if (L.single) { static DWORD last; static Str what; Str k = keyOf(b->items[list[n]]); DWORD t = GetTickCount(); if (k != what || t - last > GetDoubleClickTime()) openSelected(*b); last = t; what = k; b->items[list[n]].sel = false; paint(*b); } } // two clicks out of habit open it once
        }
        return 0; }
    case WM_CAPTURECHANGED: if (grab.down && grab.id == b->id) { bool moved = grab.moving; grab.down = false; if (moved) dropBoxHere(*b); } return 0;
    case WM_RBUTTONUP: {
        SetFocus(h); unselect(b); int n = itemAt(*b, p); std::vector<int> list = shown(*b); POINT q; GetCursorPos(&q);
        if (n < 0) { Box* t = tabAt(*b, p); if (t && t != b) pickTab(*t); boxMenu(t ? *t : *b, q); return 0; }
        if (!b->items[list[n]].sel) { for (auto& x : b->items) x.sel = false; b->items[list[n]].sel = true; }
        b->focus = n; paint(*b); itemMenu(*b, q); return 0; }
    case WM_SYSKEYDOWN: if (w == VK_ESCAPE && called) { putBack(true); return 0; } break;
    case WM_MOUSEWHEEL: {
        int d = GET_WHEEL_DELTA_WPARAM(w);
        if (GET_KEYSTATE_WPARAM(w) & MK_CONTROL) { int k = 0; while (k < 3 && iconSizes[k] < L.icon) k++; k = std::max(0, std::min(3, k + (d > 0 ? 1 : -1))); if (iconSizes[k] != L.icon) { L.icon = iconSizes[k]; arrange(); changed(); } return 0; }
        int was = b->scroll; b->scroll -= d * D(*b, cellH()) / WHEEL_DELTA / 2; Grid g = gridOf(*b); b->scroll = std::max(0, std::min(b->scroll, g.all - g.view));
        if (was != b->scroll) { POINT q; GetCursorPos(&q); b->hot = itemAt(*b, {q.x - b->rc.left, q.y - b->rc.top}); paint(*b); }
        return 0; }
    case WM_CHAR: if (findKey(m, w)) return 0; break;
    case WM_KEYDOWN: {
        if (findKey(m, w)) return 0;
        if (w == VK_ESCAPE && called) { putBack(true); return 0; }
        std::vector<int> list = shown(*b); if (list.empty()) break;
        Grid g = gridOf(*b); int n = b->focus, to = -1;
        if (w == VK_RETURN) { openSelected(*b); return 0; }
        if (w == VK_ESCAPE) { unselect(nullptr); return 0; }
        if (w == VK_F2) { for (int k : list) if (b->items[k].sel && b->kind != 'F') { renameItem(keyOf(b->items[k])); break; } return 0; }
        if (w == 'A' && GetKeyState(VK_CONTROL) < 0) { for (int k : list) b->items[k].sel = true; paint(*b); return 0; }
        if (w == VK_LEFT) to = n - 1;
        if (w == VK_RIGHT) to = n + 1;
        if (w == VK_UP) to = n - g.cols;
        if (w == VK_DOWN) to = n + g.cols;
        if (w == VK_HOME) to = 0;
        if (w == VK_END) to = (int)list.size() - 1;
        if (to >= 0 && to < (int)list.size()) {
            for (auto& x : b->items) x.sel = false;
            b->items[list[to]].sel = true; b->focus = to; int y = to / g.cols * g.ch;
            if (y < b->scroll) b->scroll = y;
            if (y + g.ch > b->scroll + g.view) b->scroll = y + g.ch - g.view;
            paint(*b);
        }
        return 0; }
    }
    return DefWindowProcW(h, m, w, l);
}

// ---- the small window that sets the key

static Str keySays; static int keyDpi = 96;
static int K(double v) { return (int)(v * keyDpi / 96 + .5); }
static LRESULT CALLBACK keyProc(HWND h, UINT m, WPARAM w, LPARAM l) {
    switch (m) {
    case WM_PAINT: {
        PAINTSTRUCT ps; HDC d = BeginPaint(h, &ps); RECT r; GetClientRect(h, &r); SetBkMode(d, TRANSPARENT);
        auto say = [&](const Str& t, int y, int tall, int size, int weight, COLORREF c) { HGDIOBJ o = SelectObject(d, fontOf(K(size), weight)); SetTextColor(d, c); RECT q = {K(18), K(y), r.right - K(18), K(y + tall)}; DrawTextW(d, t.c_str(), (int)t.size(), &q, DT_CENTER | DT_WORDBREAK | DT_NOPREFIX); SelectObject(d, o); };
        say(L"Press the keys you want, like Ctrl + Alt + B", 16, 20, 13, FW_NORMAL, GetSysColor(COLOR_WINDOWTEXT));
        say(keyName(L.key), 44, 34, 24, FW_SEMIBOLD, GetSysColor(COLOR_WINDOWTEXT));
        say(keySays, 86, 52, 12, FW_NORMAL, GetSysColor(COLOR_GRAYTEXT));
        EndPaint(h, &ps); return 0; }
    case WM_SYSKEYUP: return 0; // Alt alone would open a menu that isn't there
    case WM_KEYDOWN: case WM_SYSKEYDOWN: {
        if (l & 1 << 30) return 0; // held down
        int k = (int)w, mods = (GetKeyState(VK_CONTROL) < 0 ? MOD_CONTROL : 0) | (GetKeyState(VK_MENU) < 0 ? MOD_ALT : 0) | (GetKeyState(VK_SHIFT) < 0 ? MOD_SHIFT : 0) | (GetKeyState(VK_LWIN) < 0 || GetKeyState(VK_RWIN) < 0 ? MOD_WIN : 0);
        if (!mods && (k == VK_ESCAPE || k == VK_RETURN)) { DestroyWindow(h); return 0; }
        if (mods == MOD_ALT && k == VK_F4) break;
        if (k == VK_CONTROL || k == VK_MENU || k == VK_SHIFT || k == VK_LWIN || k == VK_RWIN) return 0;
        int key = mods << 8 | k;
        if (!keyFits(key)) keySays = L"Hold Ctrl, Alt or the Windows key together with it, or use a key like F9.";
        else if (!RegisterHotKey(h, 2, (UINT)mods | MOD_NOREPEAT, k)) keySays = L"Windows or another program already uses " + keyName(key) + L". Try another one.";
        else { UnregisterHotKey(h, 2); L.key = key; keySays = L"Set. Close this window and it works."; changed(); }
        InvalidateRect(h, nullptr, TRUE); return 0; }
    case WM_SYSCHAR: return 0; // no beep
    case WM_COMMAND:
        if (w == 10) { L.key = 0; keySays = L"Off. Press other keys to turn it back on."; changed(); InvalidateRect(h, nullptr, TRUE); SetFocus(h); }
        if (w == 11) { DestroyWindow(h); return 0; }
        return 0;
    case WM_ACTIVATE: if (LOWORD(w)) SetFocus(h); return 0;
    case WM_DESTROY: keyWnd = nullptr; gameUp(false); return 0;
    }
    return DefWindowProcW(h, m, w, l);
}
static void keyWindow() {
    if (keyWnd) { SetForegroundWindow(keyWnd); return; }
    putBack(false); holdKey(false);
    POINT p; GetCursorPos(&p); const Mon& at = mons[monAt(p)]; keyDpi = at.dpi;
    keySays = L.key && keyTaken ? L"Windows or another program already uses this one. Press another." : L"If nothing happens when you press them, another program already has those keys.";
    RECT r = {0, 0, K(380), K(196)}; AdjustWindowRectExForDpi(&r, WS_CAPTION | WS_SYSMENU | WS_POPUP, FALSE, WS_EX_TOPMOST, keyDpi); int w = r.right - r.left, h = r.bottom - r.top;
    keyWnd = CreateWindowExW(WS_EX_TOPMOST, L"StowawayKey", L"Key to bring the boxes up", WS_CAPTION | WS_SYSMENU | WS_POPUP, (at.work.left + at.work.right - w) / 2, (at.work.top + at.work.bottom - h) / 2, w, h, nullptr, nullptr, inst, nullptr);
    if (!keyWnd) { holdKey(true); return; }
    auto button = [&](const wchar_t* t, int id, int x) { HWND b = CreateWindowExW(0, L"BUTTON", t, WS_CHILD | WS_VISIBLE, K(x), K(150), K(110), K(30), keyWnd, (HMENU)(INT_PTR)id, inst, nullptr); SendMessageW(b, WM_SETFONT, (WPARAM)fontOf(K(12), FW_NORMAL), FALSE); };
    button(L"Turn it off", 10, 132); button(L"Close", 11, 252);
    ShowWindow(keyWnd, SW_SHOW); SetForegroundWindow(keyWnd); SetFocus(keyWnd);
}

// ---- the window for the user's own rules

static int rulesDpi = 96; static std::vector<int> ruleBoxes; static Rule draft; static HWND R_kind, R_text, R_box, R_says, R_will, R_list;
static int U(double v) { return (int)(v * rulesDpi / 96 + .5); }
enum { RW_KIND = 20, RW_TEXT, RW_BOX, RW_ON, RW_WILL, RW_LIST, RW_UP, RW_OFF };
static Str ruleText(const Rule& r) {
    Box* b = L.byId(r.box); Str to = b ? b->title : L"?";
    return (r.kind == 'F' ? L"Folders" : r.kind == 'E' ? L"Files of type " + r.text : L"Things with \"" + r.text + L"\" in the name") + L" go in " + to;
}
static void rulesPreview() { // what it would do, before it does it
    wchar_t t[200] = L""; GetWindowTextW(R_text, t, 200); int k = (int)SendMessageW(R_kind, CB_GETCURSEL, 0, 0), b = (int)SendMessageW(R_box, CB_GETCURSEL, 0, 0);
    draft.kind = L"NEF"[std::max(0, std::min(2, k))]; draft.text = trim(t); draft.box = b >= 0 && b < (int)ruleBoxes.size() ? ruleBoxes[b] : 0; EnableWindow(R_text, draft.kind != 'F');
    bool ready = draft.box && (draft.kind == 'F' || !draft.text.empty()); Moves m; if (ready) m = wouldMove(L, draft); if (draft.kind == 'F') draft.text.clear();
    SendMessageW(R_will, WM_SETREDRAW, FALSE, 0); SendMessageW(R_will, LB_RESETCONTENT, 0, 0); for (size_t n = 0; n < m.names.size(); n++) SendMessageW(R_will, LB_ADDSTRING, 0, (LPARAM)(m.names[n] + (m.from[n].empty() ? L"" : L"   (now in " + m.from[n] + L")")).c_str()); SendMessageW(R_will, WM_SETREDRAW, TRUE, 0); InvalidateRect(R_will, nullptr, TRUE);
    Str s = !ready ? (draft.kind == 'E' ? L"Type a kind of file, like txt or txt, pdf." : L"Type a part of the name, like mod.") : m.names.empty() ? L"This moves nothing now. New things that fit will go there." : L"This moves " + num((long long)m.names.size()) + (m.names.size() == 1 ? L" thing now:" : L" things now:");
    if (m.byHand) s += L" " + num(m.byHand) + (m.byHand == 1 ? L" more stays: you put it there yourself." : L" more stay: you put them there yourself.");
    SetWindowTextW(R_says, s.c_str()); EnableWindow(GetDlgItem(rulesWnd, RW_ON), ready);
}
static void rulesShow(int pick) {
    SendMessageW(R_list, LB_RESETCONTENT, 0, 0); for (auto& r : L.rules) SendMessageW(R_list, LB_ADDSTRING, 0, (LPARAM)ruleText(r).c_str());
    SendMessageW(R_list, LB_SETCURSEL, std::min(pick, (int)L.rules.size() - 1), 0); int at = (int)SendMessageW(R_list, LB_GETCURSEL, 0, 0); EnableWindow(GetDlgItem(rulesWnd, RW_OFF), at >= 0); EnableWindow(GetDlgItem(rulesWnd, RW_UP), at > 0); rulesPreview();
}
static LRESULT CALLBACK rulesProc(HWND h, UINT m, WPARAM w, LPARAM l) {
    switch (m) {
    case WM_CTLCOLORSTATIC: SetBkMode((HDC)w, TRANSPARENT); return (LRESULT)GetSysColorBrush(COLOR_WINDOW);
    case WM_COMMAND: {
        int id = LOWORD(w), what = HIWORD(w), at = (int)SendMessageW(R_list, LB_GETCURSEL, 0, 0);
        if (id == IDCANCEL) { DestroyWindow(h); return 0; }
        if ((id == RW_KIND || id == RW_BOX) && what == CBN_SELCHANGE) rulesPreview();
        if (id == RW_TEXT && what == EN_CHANGE) rulesPreview();
        if (id == RW_LIST && what == LBN_SELCHANGE) { EnableWindow(GetDlgItem(h, RW_OFF), at >= 0); EnableWindow(GetDlgItem(h, RW_UP), at > 0); }
        if (id == RW_ON || (id == IDOK && GetFocus() == R_text)) { rulesPreview(); if (!IsWindowEnabled(GetDlgItem(h, RW_ON)) || L.rules.size() >= 200) return 0; L.rules.push_back(draft); changed(); scan(true); SetWindowTextW(R_text, L""); rulesShow((int)L.rules.size() - 1); SetFocus(R_text); }
        if (id == RW_OFF && at >= 0 && at < (int)L.rules.size()) { L.rules.erase(L.rules.begin() + at); changed(); scan(true); rulesShow(at); SetFocus(R_list); }
        if (id == RW_UP && at > 0 && at < (int)L.rules.size()) { std::swap(L.rules[at], L.rules[at - 1]); changed(); scan(true); rulesShow(at - 1); }
        return 0; }
    case WM_ACTIVATE: if (LOWORD(w)) rulesPreview(); break;
    case WM_CLOSE: DestroyWindow(h); return 0;
    case WM_DESTROY: rulesWnd = nullptr; return 0;
    }
    return DefWindowProcW(h, m, w, l);
}
static void rulesWindow() {
    if (rulesWnd) { SetForegroundWindow(rulesWnd); return; }
    putBack(false);
    POINT p; GetCursorPos(&p); const Mon& at = mons[monAt(p)]; rulesDpi = at.dpi;
    RECT r = {0, 0, U(480), U(452)}; DWORD style = WS_CAPTION | WS_SYSMENU | WS_POPUP; AdjustWindowRectExForDpi(&r, style, FALSE, 0, rulesDpi); int w = r.right - r.left, h = r.bottom - r.top;
    rulesWnd = CreateWindowExW(0, L"StowawayRules", L"Your own sorting rules", style, (at.work.left + at.work.right - w) / 2, (at.work.top + at.work.bottom - h) / 2, w, h, nullptr, nullptr, inst, nullptr);
    if (!rulesWnd) return;
    auto make = [&](const wchar_t* c, const wchar_t* t, DWORD s, int id, int x, int y, int w_, int h_) { HWND k = CreateWindowExW(!wcscmp(c, L"EDIT") || !wcscmp(c, L"LISTBOX") ? WS_EX_CLIENTEDGE : 0, c, t, WS_CHILD | WS_VISIBLE | s, U(x), U(y), U(w_), U(h_), rulesWnd, (HMENU)(INT_PTR)id, inst, nullptr); SendMessageW(k, WM_SETFONT, (WPARAM)fontOf(U(12), FW_NORMAL), FALSE); return k; };
    make(L"STATIC", L"New things on your desktop go where the first rule that fits says. What you put somewhere yourself stays there, and no file is moved: only its icon.", 0, 0, 16, 12, 448, 34);
    R_kind = make(L"COMBOBOX", L"", CBS_DROPDOWNLIST | WS_TABSTOP, RW_KIND, 16, 54, 160, 200); for (auto t : {L"The name contains", L"The file type is", L"It is a folder"}) SendMessageW(R_kind, CB_ADDSTRING, 0, (LPARAM)t);
    R_text = make(L"EDIT", L"", ES_AUTOHSCROLL | WS_TABSTOP, RW_TEXT, 184, 54, 280, 24); SendMessageW(R_text, EM_SETLIMITTEXT, 150, 0);
    make(L"STATIC", L"goes in the box", SS_LEFT, 0, 16, 90, 100, 20);
    R_box = make(L"COMBOBOX", L"", CBS_DROPDOWNLIST | WS_TABSTOP | WS_VSCROLL, RW_BOX, 120, 86, 220, 300); ruleBoxes.clear(); for (auto b : L.boxes) if (b->kind == 'N' || b->kind == 'R') { ruleBoxes.push_back(b->id); SendMessageW(R_box, CB_ADDSTRING, 0, (LPARAM)b->title.c_str()); }
    make(L"BUTTON", L"Turn it on", BS_DEFPUSHBUTTON | WS_TABSTOP, RW_ON, 354, 85, 110, 26);
    R_says = make(L"STATIC", L"", 0, 0, 16, 122, 448, 34);
    R_will = make(L"LISTBOX", L"", WS_VSCROLL | LBS_NOSEL | LBS_NOINTEGRALHEIGHT, RW_WILL, 16, 158, 448, 96);
    make(L"STATIC", L"Rules that are on, the first that fits wins:", 0, 0, 16, 266, 448, 18);
    R_list = make(L"LISTBOX", L"", WS_VSCROLL | LBS_NOTIFY | LBS_NOINTEGRALHEIGHT | WS_TABSTOP, RW_LIST, 16, 286, 448, 110);
    make(L"BUTTON", L"Move up", WS_TABSTOP, RW_UP, 16, 408, 100, 28); make(L"BUTTON", L"Turn it off", WS_TABSTOP, RW_OFF, 124, 408, 100, 28); make(L"BUTTON", L"Close", WS_TABSTOP, IDCANCEL, 364, 408, 100, 28);
    SendMessageW(R_kind, CB_SETCURSEL, 0, 0); SendMessageW(R_box, CB_SETCURSEL, 0, 0); rulesShow(0);
    ShowWindow(rulesWnd, SW_SHOW); SetForegroundWindow(rulesWnd); SetFocus(R_text);
}

// ---- the window for a box with two kinds of game at once

static int mixDpi = 96; static Strs mixA, mixB; static HWND X_a, X_b, X_says; enum { XW_A = 20, XW_B, XW_SAYS, XW_MAKE };
static int V(double v) { return (int)(v * mixDpi / 96 + .5); }
static Strs kindsWith(const Str& first, std::vector<int>& counts) { // the kinds my games have, or the ones that go together with the first
    Strs names; counts.clear(); auto add = [&](const Str& t) { for (size_t k = 0; k < names.size(); k++) if (names[k] == t) { counts[k]++; return; } names.push_back(t); counts.push_back(1); };
    for (auto b : L.boxes) if (b->kind != 'F') for (auto& i : b->items) if (i.here && !i.dead && (first.empty() || kindFits(first, i.tags))) for (auto& t : i.tags) if (!same(t, first)) add(t);
    std::vector<size_t> o(names.size()); for (size_t k = 0; k < o.size(); k++) o[k] = k; auto& f = featureNames(); auto place = [&](const Str& t) { return std::find(f.begin(), f.end(), t) - f.begin(); };
    std::sort(o.begin(), o.end(), [&](size_t a, size_t b) { auto p = place(names[a]), q = place(names[b]); return p != q ? p < q : StrCmpLogicalW(names[a].c_str(), names[b].c_str()) < 0; });
    Strs v; std::vector<int> c; for (size_t k : o) { v.push_back(names[k]); c.push_back(counts[k]); } counts = c; return v;
}
static Str mixPick(HWND c, const Strs& v) { int n = (int)SendMessageW(c, CB_GETCURSEL, 0, 0); return n >= 0 && n < (int)v.size() ? v[n] : L""; }
static void mixFill(HWND c, Strs& v, const Str& first, const Str& want) {
    std::vector<int> n; v = kindsWith(first, n); SendMessageW(c, CB_RESETCONTENT, 0, 0); int at = 0;
    for (size_t k = 0; k < v.size(); k++) { SendMessageW(c, CB_ADDSTRING, 0, (LPARAM)(v[k] + L"   (" + num(n[k]) + L")").c_str()); if (v[k] == want) at = (int)k; } SendMessageW(c, CB_SETCURSEL, at, 0);
}
static void mixSays() {
    Str a = mixPick(X_a, mixA), b = mixPick(X_b, mixB), s; bool have = L.byRole(L"tag:" + a + L"|" + b) || L.byRole(L"tag:" + b + L"|" + a), ready = !a.empty() && !b.empty() && !have;
    if (a.empty()) s = scanning ? L"Still looking through your games. Try again in a moment." : L"Steam's notes on your games couldn't be read, so their kinds aren't known.";
    else if (b.empty()) s = L"None of these games is of a second kind.";
    else if (have) s = L"You have a box for these two already.";
    else {
        Moves m = wouldTake(L, a + L"|" + b); std::vector<std::pair<Str, int>> from; for (auto& f : m.from) { bool in = false; for (auto& x : from) if (x.first == f) { x.second++; in = true; } if (!in) from.push_back({f, 1}); }
        s = m.names.empty() ? L"No game moves there now." : num((long long)m.names.size()) + (m.names.size() == 1 ? L" game moves there, from " : L" games move there, from "); for (size_t k = 0; k < from.size(); k++) s += (k ? k + 1 == from.size() ? L" and " : L", " : L"") + from[k].first + L" (" + num(from[k].second) + L")"; if (!m.names.empty()) s += L".";
        if (m.byHand) s += L" " + num(m.byHand) + (m.byHand == 1 ? L" more stays: you put it where it is yourself." : L" more stay: you put them where they are yourself.");
    }
    SetWindowTextW(X_says, s.c_str()); EnableWindow(GetDlgItem(mixWnd, XW_MAKE), ready);
}
static LRESULT CALLBACK mixProc(HWND h, UINT m, WPARAM w, LPARAM l) {
    switch (m) {
    case WM_CTLCOLORSTATIC: SetBkMode((HDC)w, TRANSPARENT); return (LRESULT)GetSysColorBrush(COLOR_WINDOW);
    case WM_COMMAND: {
        int id = LOWORD(w), what = HIWORD(w);
        if (id == IDCANCEL) { DestroyWindow(h); return 0; }
        if (id == XW_A && what == CBN_SELCHANGE) { mixFill(X_b, mixB, mixPick(X_a, mixA), mixPick(X_b, mixB)); mixSays(); }
        if (id == XW_B && what == CBN_SELCHANGE) mixSays();
        if (id == XW_MAKE || id == IDOK) { mixSays(); if (!IsWindowEnabled(GetDlgItem(h, XW_MAKE))) return 0; Str t = mixPick(X_a, mixA) + L"|" + mixPick(X_b, mixB); DestroyWindow(h); setHidden(false); setKind(t, true, 0); }
        return 0; }
    case WM_ACTIVATE: if (LOWORD(w) && X_says) { Str a = mixPick(X_a, mixA), b = mixPick(X_b, mixB); mixFill(X_a, mixA, L"", a); mixFill(X_b, mixB, mixPick(X_a, mixA), b); mixSays(); } break;
    case WM_CLOSE: DestroyWindow(h); return 0;
    case WM_DESTROY: mixWnd = X_says = nullptr; return 0;
    }
    return DefWindowProcW(h, m, w, l);
}
static void mixWindow(int from) {
    if (mixWnd) { SetForegroundWindow(mixWnd); return; }
    Box* in = L.byId(from); Str first = in && starts(in->role, L"tag:") && in->role.find('|') == Str::npos ? in->role.substr(4) : L"Online co-op";
    putBack(false);
    POINT p; GetCursorPos(&p); const Mon& at = mons[monAt(p)]; mixDpi = at.dpi;
    RECT r = {0, 0, V(420), V(236)}; DWORD style = WS_CAPTION | WS_SYSMENU | WS_POPUP; AdjustWindowRectExForDpi(&r, style, FALSE, 0, mixDpi); int w = r.right - r.left, h = r.bottom - r.top;
    X_says = nullptr; mixWnd = CreateWindowExW(0, L"StowawayMix", L"A box for two kinds at once", style, (at.work.left + at.work.right - w) / 2, (at.work.top + at.work.bottom - h) / 2, w, h, nullptr, nullptr, inst, nullptr);
    if (!mixWnd) return;
    auto make = [&](const wchar_t* c, const wchar_t* t, DWORD s, int id, int x, int y, int w_, int h_) { HWND k = CreateWindowExW(0, c, t, WS_CHILD | WS_VISIBLE | s, V(x), V(y), V(w_), V(h_), mixWnd, (HMENU)(INT_PTR)id, inst, nullptr); SendMessageW(k, WM_SETFONT, (WPARAM)fontOf(V(12), FW_NORMAL), FALSE); return k; };
    make(L"STATIC", L"Games that fit both go in this box. It comes before a box for only one of the two, and each game still shows once.", 0, 0, 16, 12, 388, 34);
    X_a = make(L"COMBOBOX", L"", CBS_DROPDOWNLIST | WS_TABSTOP | WS_VSCROLL, XW_A, 16, 56, 388, 400);
    make(L"STATIC", L"and", 0, 0, 16, 87, 60, 18);
    X_b = make(L"COMBOBOX", L"", CBS_DROPDOWNLIST | WS_TABSTOP | WS_VSCROLL, XW_B, 16, 108, 388, 400);
    HWND says = make(L"STATIC", L"", SS_NOPREFIX, XW_SAYS, 16, 144, 388, 50);
    make(L"BUTTON", L"Make the box", BS_DEFPUSHBUTTON | WS_TABSTOP, XW_MAKE, 184, 196, 110, 28); make(L"BUTTON", L"Close", WS_TABSTOP, IDCANCEL, 304, 196, 100, 28);
    X_says = says; mixFill(X_a, mixA, L"", first); mixFill(X_b, mixB, mixPick(X_a, mixA), L"Full controller support"); mixSays();
    ShowWindow(mixWnd, SW_SHOW); SetForegroundWindow(mixWnd); SetFocus(X_a);
}

// ---- a report the user can read and pass on; nothing leaves the PC by itself

static void report() {
    Str o = L"Stowaway " VERSION L", what it sees on this PC. Read it before you pass it on: it names your games and shortcuts.\n\nGAMES\n"; int games = 0, coop = 0;
    for (auto& n : lookNotes) o += n + L"\n";
    if (scanning) o += L"(still looking)\n";
    if (lookFailed) o += L"(the last look didn't finish)\n";
    for (auto b : L.boxes) if (b->kind != 'F') for (auto& i : b->items) if (i.here && !i.shop.empty()) { games++; for (auto& t : i.tags) coop += t == L"Co-op"; }
    o += num(games) + L" games in boxes, " + num(coop) + L" of them co-op\n\nBOXES\n";
    for (auto b : L.boxes) {
        o += b->title + L" (" + Str(1, b->kind) + (b->role.empty() ? L"" : L", " + b->role) + L"): " + num((long long)shown(*b).size()) + L" icons" + (b->tab ? b->front ? L", tab in front" : L", tab" : L"") + (b->recent ? L", recently played on top" : L"") + L"\n";
        if (b->kind != 'F') for (auto& i : b->items) if (i.here && (!i.shop.empty() || i.dead)) {
            bool c = false; for (auto& t : i.tags) c |= t == L"Co-op";
            o += L"   " + labelOf(i) + L": " + (i.shop.empty() ? L"no game" : i.shop) + (i.kind == 'G' ? L"" : L", shortcut") + (i.hand ? L", put here by hand" : L"") + (i.dead ? L", GRAY: the game is gone" : L"") + (i.shop != L"steam" ? L"" : i.tags.empty() ? L", kind not known" : c ? L", co-op" : L"") + (i.last ? L", played " + num((nowSeconds() - i.last) / 86400) + L" days ago" : L"") + L"\n";
        }
    }
    HWND f = GetForegroundWindow();
    o += L"\nDOUBLE CLICK\nlistening to the mouse: " + Str(rawOn ? L"yes" : L"no") + L", heard " + num(moves) + L" times, " + num(presses) + L" clicks\nWindows' settings: " + num(GetDoubleClickTime()) + L" ms, " + num(GetSystemMetrics(SM_CXDOUBLECLK)) + L" x " + num(GetSystemMetrics(SM_CYDOUBLECLK)) + L", buttons swapped: " + num(GetSystemMetrics(SM_SWAPBUTTON)) + L"\nthe desktop: " + classOf(desk.top) + L", icons in " + classOf(desk.view ? GetAncestor(desk.view, GA_ROOT) : nullptr) + L"; in front now: " + classOf(f) + L"\nthe last clicks, newest last:\n";
    for (auto& c : clicks) o += L"   " + c + L"\n";
    o += L"\nKEY\n" + keyName(L.key) + (!L.key ? L"" : keyHeld ? L", working" : keyTaken ? L", already used by Windows or another program" : L", resting") + L"\n";
    o += L"\nSCREENS\n"; for (auto& m : mons) o += L"   " + num(m.work.right - m.work.left) + L" x " + num(m.work.bottom - m.work.top) + L" at " + num(m.work.left) + L"," + num(m.work.top) + L", scale " + num(m.dpi * 100 / 96) + L"%" + (m.primary ? L", main" : L"") + L"\n";
    Str text; for (wchar_t c : o) { if (c == '\n') text += '\r'; text += c; }
    Str path = userDesk + L"\\Stowaway report.txt"; if (saveText(path, text)) startJob(JobOpen, path, {}, 0, {}, 0, 0, nullptr);
}

// ---- the window nobody sees

static bool marked() { return L.news && newer(L.newest, VERSION); } // there is a newer version
static HICON trayIcon(int px, bool mark) {
    HICON i = (HICON)LoadImageW(inst, MAKEINTRESOURCEW(1), IMAGE_ICON, px, px, 0); if (!mark || !i) return i;
    Canvas c(px, px); if (!c.px) return i;
    memset(c.px, 0, (size_t)px * px * 4); DrawIconEx(c.dc, 0, 0, i, px, px, 0, nullptr, DI_NORMAL); GdiFlush();
    int d = std::max(6, px / 2), e = std::max(1, px / 16); RECT dot = {px - d, 0, px, d}, edge = {px - d - e, -e, px + e, d + e}; // a dot in the corner, with an edge so it stands out from what is behind it
    c.round(edge, (edge.right - edge.left) / 2.0, 0x202020, 255); c.round(dot, d / 2.0, 0xFFB020, 255);
    for (int n = 0; n < px * px; n++) { uint32_t x = c.px[n], a = x >> 24; if (a && a < 255) c.px[n] = a << 24 | std::min(255u, (x >> 16 & 255) * 255 / a) << 16 | std::min(255u, (x >> 8 & 255) * 255 / a) << 8 | std::min(255u, (x & 255) * 255 / a); }
    SelectObject(c.dc, c.old); std::vector<BYTE> none((size_t)((px + 15) / 16 * 2) * px); ICONINFO n = {TRUE, 0, 0, CreateBitmap(px, px, 1, 1, none.data()), c.bmp}; HICON o = CreateIconIndirect(&n); DeleteObject(n.hbmMask);
    if (!o) return i;
    DestroyIcon(i); return o;
}
static void addTray() {
    NOTIFYICONDATAW n = {}; n.cbSize = sizeof n; n.hWnd = mainWnd; n.uID = 1; n.uFlags = NIF_ICON | NIF_MESSAGE | NIF_TIP; n.uCallbackMessage = WM_TRAY;
    n.hIcon = trayIcon(GetSystemMetrics(SM_CXSMICON), marked());
    wcscpy(n.szTip, marked() ? (L"Stowaway: version " + L.newest + L" is out").c_str() : L"Stowaway: click to hide or show the boxes"); if (!Shell_NotifyIconW(NIM_ADD, &n) && !Shell_NotifyIconW(NIM_MODIFY, &n)) SetTimer(mainWnd, T_TRAY, 3000, nullptr); // the taskbar is busy or not there yet
    if (n.hIcon) DestroyIcon(n.hIcon);
}

// ---- once a day: is there a newer version

static bool asking;
static void news(bool now) { // now: its time has come
    KillTimer(mainWnd, T_NEWS); if (!L.news || asking || ending) return;
    const int HOUR = 3600000; int h = (int)(nowSeconds() / 3600), since = h - L.newsAt;
    if (since >= 0 && since < 24) { SetTimer(mainWnd, T_NEWS, std::min(24 - since, 6) * HOUR, nullptr); return; }
    QUERY_USER_NOTIFICATION_STATE s = QUNS_ACCEPTS_NOTIFICATIONS; if (now) SHQueryUserNotificationState(&s);
    if (!now || s == QUNS_BUSY || s == QUNS_RUNNING_D3D_FULL_SCREEN) { SetTimer(mainWnd, T_NEWS, HOUR / 12, nullptr); return; } // not right at the start, nor while a game fills the screen
    asking = startJob(JobNews, L"", {}, 64, {}, 2, 120000, [HOUR](Running& r) {
        asking = false; Strs f = split(Str((wchar_t*)((BYTE*)r.job + r.job->outOff), r.job->outLen), '\t');
        if (f[0] != L"ok") { SetTimer(mainWnd, T_NEWS, 2 * HOUR, nullptr); return; } // no connection: later
        Str was = marked() ? L.newest : L""; L.newest = f.size() > 1 ? f[1] : L""; L.newsAt = (int)(nowSeconds() / 3600); changed(); if (was != (marked() ? L.newest : L"")) addTray(); news(false);
    }) != 0;
    if (!asking) SetTimer(mainWnd, T_NEWS, 2 * HOUR, nullptr);
}
#ifdef STOWAWAY_TEST
static Str traced;
static void trace(const wchar_t* what, DWORD t) { traced += Str(L"trace\t") + what + L" at " + num(t % 1000000) + L", heard at " + num(GetTickCount() % 1000000) + L", button " + num(GetAsyncKeyState(VK_LBUTTON) & 0xFFFF) + L"\n"; if (traced.size() > 4000) traced.clear(); }
#else
static void trace(const wchar_t*, DWORD) {}
#endif
#ifdef STOWAWAY_TEST
static void dump() {
    Str o = L"hidden\t" + num(hidden) + L"\nlooked\t" + num(looked) + L"\nbusy\t" + num((long long)jobs.size()) + L"\nraw\t" + num(rawOn) + L"\ncalled\t" + num(called) + L"\t" + num(keyHeld) + L"\t" + num(L.key) + L"\ndesk\t" + num((LONG_PTR)desk.top) + L"\t" + num((LONG_PTR)desk.list) + L"\n";
    for (auto b : L.boxes) {
        o += L"box\t" + num(b->id) + L"\t" + b->kind + L"\t" + b->role + L"\t" + b->title + L"\t" + num(b->rc.left) + L"\t" + num(b->rc.top) + L"\t" + num(b->rc.right) + L"\t" + num(b->rc.bottom) + L"\t" + num(b->dpi) + L"\t" + num(b->wnd && IsWindowVisible(b->wnd)) + L"\t" + b->mon + L"\t" + num(b->away) + L"\t" + num((LONG_PTR)b->wnd) + L"\t" + num(b->tab) + L"\t" + num(b->front) + L"\t" + num(b->recent ? topRow(*b, colsOf(*b)) : 0) + L"\n";
        Grid g = gridOf(*b); auto list = shown(*b);
        for (size_t n = 0; n < b->items.size(); n++) { auto& i = b->items[n]; int k = (int)(std::find(list.begin(), list.end(), (int)n) - list.begin()); RECT c = i.here ? cellOf(*b, g, k) : RECT{}; o += L"item\t" + num(b->id) + L"\t" + i.kind + L"\t" + i.id + L"\t" + labelOf(i) + L"\t" + num(i.here) + L"\t" + num(i.hand) + L"\t" + num(i.dead) + L"\t" + num(i.w) + L"\t" + num(b->rc.left + (c.left + c.right) / 2) + L"\t" + num(b->rc.top + c.top + g.ch / 3) + L"\t"; unsigned sum = 0; for (uint32_t x : i.px) sum = sum * 31 + x; o += num(sum) + L"\t" + num(i.used) + L"\t" + num(i.h) + L"\t" + num(i.last) + L"\n"; }
    }
    o += L"news\t" + num(marked()) + L"\t" + L.newest + L"\t" + num(asking) + L"\n"; { o += L"icon\t"; HICON i = trayIcon(32, marked()); Canvas c(32, 32); if (c.px) { c.round({0, 0, 32, 32}, 0, 0x303030, 255); DrawIconEx(c.dc, 0, 0, i, 32, 32, 0, nullptr, DI_NORMAL); GdiFlush(); for (int k = 0; k < 1024; k++) { wchar_t t[8]; swprintf(t, 8, L"%06x", c.px[k] & 0xFFFFFF); o += t; } } DestroyIcon(i); o += L"\n"; }
    o += L"dice\t" + (diceItem() ? labelOf(*diceItem()) : L"") + L"\n"; o += L"typed\t" + typed + L"\t" + (typed.empty() ? L"" : [] { Str s; for (auto i : hits()) s += labelOf(*i) + L"|"; return s; }()) + L"\n"; for (auto& r : L.rules) o += L"rule\t" + ruleText(r) + L"\n";
    saveText(homeDir() + L"\\state.txt", o + traced + L"end\n"); traced.clear();
}
#endif

static bool mouseBusy; // the mouse sent something since the last look
static bool handsOn() { if (grab.down || drag.on || typing.wnd || fade != fadeTo) return true; for (auto b : L.boxes) if (b->over) return true; return false; }

static LRESULT CALLBACK mainProc(HWND h, UINT m, WPARAM w, LPARAM l) {
    if (m == taskbarMade && m) { putBack(false); addTray(); SetTimer(h, T_FIND, 300, nullptr); return 0; } // Explorer started again
    switch (m) {
    case WM_INPUT: {
        { static DWORD last; DWORD now = GetTickCount(); moves++; mouseBusy = true;
          if (now - last > 250) { last = now; HWND f = GetForegroundWindow(); if (isDesk(f)) aboveDesk(); else if (gameInFront(f)) { gameUp(true); break; } } }
        RAWINPUT r; UINT n = sizeof r;
        if (GetRawInputData((HRAWINPUT)l, RID_INPUT, &r, &n, sizeof(RAWINPUTHEADER)) != (UINT)-1 && r.header.dwType == RIM_TYPEMOUSE && r.data.mouse.usButtonFlags & (GetSystemMetrics(SM_SWAPBUTTON) ? RI_MOUSE_RIGHT_BUTTON_DOWN : RI_MOUSE_LEFT_BUTTON_DOWN)) { DWORD at = GetMessagePos(); trace(L"press", GetMessageTime()); deskPressed(GetMessageTime(), {GET_X_LPARAM(at), GET_Y_LPARAM(at)}); }
        break; }
    case WM_TIMER:
        if (w == T_FADE) { fadeStep(); return 0; }
        if (w == T_LIFT) { aboveDesk(); return 0; }
        if (w == T_LOOK) { if (--looks <= 0) KillTimer(h, w); aboveDesk(); return 0; }
        KillTimer(h, w);
        if (w == T_SAVE) save();
        if (w == T_DESK) { watch(); scan(false); askIcons(); }
        if (w == T_SHOP) {
            QUERY_USER_NOTIFICATION_STATE s = QUNS_ACCEPTS_NOTIFICATIONS; SHQueryUserNotificationState(&s);
            if (s == QUNS_BUSY || s == QUNS_RUNNING_D3D_FULL_SCREEN) SetTimer(h, T_SHOP, 120000, nullptr); else { watch(); scan(false); } // not while a game fills the screen
        }
        if (w == T_SCREENS) { readScreens(); arrange(); }
        if (w == T_ICONS) askIcons();
        if (w == T_TRAY) addTray();
        if (w == T_PLAYED) played();
        if (w == T_NEWS) news(true);
        if (w == T_FOLD) { readFolderBoxes(); for (auto b : L.boxes) if (b->kind == 'F') paint(*b); askIcons(); }
        if (w == T_EARLY && !counted) { early = counted = true; for (auto b : L.boxes) if (!b->mon.empty()) early = false; arrange(); }
        if (w == T_UP && called && !oursOnTop(GetForegroundWindow())) putBack(false);
        if (w == T_FIND) { static int tries; if (!takeDesk() && ++tries < 120) SetTimer(h, T_FIND, 500, nullptr); else tries = 0; if (desk.top) for (auto b : L.boxes) if (b->wnd && GetWindow(b->wnd, GW_OWNER) != desk.top) DestroyWindow(b->wnd); arrange(); // made before the desktop was there: once more, as part of it
          aboveDesk(); }
        return 0;
    case WM_DISPLAYCHANGE: SetTimer(h, T_SCREENS, 700, nullptr); return 0;
    case WM_SETTINGCHANGE: if (w == SPI_SETWORKAREA || w == SPI_SETLOGICALDPIOVERRIDE) SetTimer(h, T_SCREENS, 700, nullptr); return 0;
    case WM_TRAY:
        if (l == WM_LBUTTONUP) { putBack(false); setHidden(!hidden); }
        if (l == WM_RBUTTONUP) trayMenu();
        return 0;
    case WM_JOB:
        for (size_t n = 0; n < asked.size(); n++) if (asked[n].id == (DWORD)w) { Asked a = asked[n]; asked.erase(asked.begin() + n); doAsked(a.box, a.keys, (int)l); break; }
        if (called) { if (Box* b = firstBox()) SetForegroundWindow(b->wnd); SetTimer(h, T_UP, 500, nullptr); } // the menu was another process's
        return 0;
    case WM_HOTKEY: if (w == 1) callUp(); return 0;
    case WM_PICTURE: for (auto b : L.boxes) for (auto& i : b->items) if (i.kind == 'S') i.askedPx = 0; { PIDLIST_ABSOLUTE* ids; LONG what; if (HANDLE k = SHChangeNotification_Lock((HANDLE)w, (DWORD)l, &ids, &what)) SHChangeNotification_Unlock(k); } SetTimer(h, T_ICONS, 400, nullptr); return 0; // the Recycle Bin got full or empty
    case WM_CHAR: findKey(m, w); return 0;
    case WM_KEYDOWN: if (!findKey(m, w) && w == VK_ESCAPE && called) putBack(true); return 0;
    case WM_LATER: arrange(); if (!scanning) { std::vector<std::pair<Str, Sorted>> t; listDesk(t); } return 0;
    case WM_AGAIN: putBack(false); setHidden(false); return 0;
    case WM_STOP: case WM_CLOSE: quit(true); return 0;
    case WM_QUERYENDSESSION: save(); return TRUE;
    case WM_ENDSESSION: if (w) quit(false); return 0;
#ifdef STOWAWAY_TEST
    case WM_DUMP:
        if (w == 999) { counted = false; auto o = windows(); Str t = featureNames()[l]; tagBox(L, t, !L.byRole(L"tag:" + t)); closeGone(o); scan(true); }
        else if (w == 996) { if (Box* b = L.byRole(L"programs")) b->byUse = true; }
        else if (w == 995) { if (Box* b = L.byRole(L"programs")) { b->byUse = false; for (auto& i : b->items) i.used = 0; std::stable_sort(b->items.begin(), b->items.end(), [](const Item& a, const Item& c) { return StrCmpLogicalW(labelOf(a).c_str(), labelOf(c).c_str()) < 0; }); arrange(); } }
        else if (w == 994) { L.newsAt = (int)(nowSeconds() / 3600) - (int)l; news(true); }
        else if (w == 997) { SetTimer(h, T_SHOP, 1, nullptr); }
        else if (w == 998) newBox({}, 'F', L"C:\\FakeSteam\\steamapps\\common");
        else if (w) doMenu((int)w, {}); else dump();
        return 0;
#endif
    }
    return DefWindowProcW(h, m, w, l);
}

static Str folderOf(REFKNOWNFOLDERID id) { PWSTR p = nullptr; Str s; if (SUCCEEDED(SHGetKnownFolderPath(id, 0, nullptr, &p))) s = p; CoTaskMemFree(p); return s; }

static int boxes() {
    HANDLE one = CreateMutexW(nullptr, TRUE, L"Local\\StowawayRunning"); // an older one may still be leaving
    if (GetLastError() == ERROR_ALREADY_EXISTS && WaitForSingleObject(one, 6000) == WAIT_TIMEOUT) return 0;
    OleInitialize(nullptr); darkMenus();
    userDesk = folderOf(FOLDERID_Desktop); sharedDesk = folderOf(FOLDERID_PublicDesktop);
#ifdef STOWAWAY_TEST
    if (!env(L"STOWAWAY_DESKTOP").empty()) { userDesk = env(L"STOWAWAY_DESKTOP"); sharedDesk = L""; }
#endif
    cfIdList = RegisterClipboardFormatW(CFSTR_SHELLIDLIST); cfOurs = RegisterClipboardFormatW(L"Stowaway item"); taskbarMade = RegisterWindowMessageW(L"TaskbarCreated");
    WNDCLASSW c = {}; c.hInstance = inst; c.lpfnWndProc = mainProc; c.lpszClassName = L"StowawayMain"; c.hIcon = LoadIconW(inst, MAKEINTRESOURCEW(1)); RegisterClassW(&c);
    c.lpfnWndProc = boxProc; c.lpszClassName = L"StowawayBox"; c.style = CS_DBLCLKS; RegisterClassW(&c);
    c.lpfnWndProc = DefWindowProcW; c.lpszClassName = L"StowawayGhost"; c.style = 0; RegisterClassW(&c);
    c.lpfnWndProc = findProc; c.lpszClassName = L"StowawayFind"; RegisterClassW(&c);
    c.lpfnWndProc = diceProc; c.lpszClassName = L"StowawayDice"; c.hCursor = LoadCursor(nullptr, IDC_ARROW); RegisterClassW(&c);
    c.lpfnWndProc = rulesProc; c.lpszClassName = L"StowawayRules"; c.hCursor = LoadCursor(nullptr, IDC_ARROW); c.hbrBackground = (HBRUSH)(COLOR_WINDOW + 1); RegisterClassW(&c);
    c.lpfnWndProc = mixProc; c.lpszClassName = L"StowawayMix"; RegisterClassW(&c);
    c.lpfnWndProc = keyProc; c.lpszClassName = L"StowawayKey"; c.hbrBackground = (HBRUSH)(COLOR_WINDOW + 1); RegisterClassW(&c);
    mainWnd = CreateWindowExW(WS_EX_TOOLWINDOW, L"StowawayMain", L"Stowaway", WS_POPUP, 0, 0, 0, 0, nullptr, nullptr, inst, nullptr);
    // The guard: if this process ends without saying goodbye, Windows' own icons come back.
    HANDLE me = nullptr; DuplicateHandle(GetCurrentProcess(), GetCurrentProcess(), GetCurrentProcess(), &me, SYNCHRONIZE | PROCESS_QUERY_LIMITED_INFORMATION, TRUE, 0);
    Str cmd = L"\"" + selfExe() + L"\" /guard " + num((long long)(ULONG_PTR)me); STARTUPINFOW s = {}; s.cb = sizeof s; PROCESS_INFORMATION pi;
    if (CreateProcessW(nullptr, &cmd[0], nullptr, nullptr, TRUE, 0, nullptr, nullptr, &s, &pi)) { CloseHandle(pi.hThread); CloseHandle(pi.hProcess); }
    CloseHandle(me);

    DeleteFileW((installedExe() + L".old").c_str()); DeleteFileW((homeDir() + L"\\update\\Stowaway.exe").c_str()); RemoveDirectoryW((homeDir() + L"\\update").c_str());
    load();
    wereHidden = regNum(HKEY_CURRENT_USER, advanced, L"HideIcons", 0) != 0;
    readScreens(); addTray(); readFolderBoxes();
    { PIDLIST_ABSOLUTE bin = nullptr; if (SUCCEEDED(SHGetKnownFolderIDList(FOLDERID_RecycleBinFolder, 0, nullptr, &bin))) { SHChangeNotifyEntry e = {bin, TRUE}; SHChangeNotifyRegister(mainWnd, SHCNRF_ShellLevel | SHCNRF_InterruptLevel | SHCNRF_NewDelivery, SHCNE_UPDATEIMAGE | SHCNE_UPDATEDIR | SHCNE_CREATE | SHCNE_DELETE | SHCNE_MKDIR | SHCNE_RMDIR | SHCNE_UPDATEITEM, WM_PICTURE, 1, &e); CoTaskMemFree(bin); } }
    { std::vector<std::pair<Str, Sorted>> now; if (listDesk(now)) { looked = false; bool placed = false; for (auto b : L.boxes) placed |= !b->mon.empty(); if (placed) { sortDesktop(L, now, {}, false, today()); listDesk(now = {}); looked = true; } } }
    if (!takeDesk()) SetTimer(mainWnd, T_FIND, 500, nullptr);
    arrange(); scan(!looked); if (!counted) SetTimer(mainWnd, T_EARLY, 5000, nullptr);
    looked = true; watch();
    const wchar_t un[] = L"Software\\Microsoft\\Windows\\CurrentVersion\\Uninstall";
    RegOpenKeyExW(HKEY_LOCAL_MACHINE, un, 0, KEY_NOTIFY | KEY_WOW64_64KEY, &regKeys[0]); RegOpenKeyExW(HKEY_LOCAL_MACHINE, un, 0, KEY_NOTIFY | KEY_WOW64_32KEY, &regKeys[1]); RegOpenKeyExW(HKEY_CURRENT_USER, un, 0, KEY_NOTIFY, &regKeys[2]);
    for (int i = 0; i < REGALL; i++) { regEvents[i] = CreateEventW(nullptr, FALSE, FALSE, nullptr); if (regKeys[i]) watchReg(i); }
    watchPlayed(); news(false);

    for (;;) {
        MSG m; while (PeekMessageW(&m, nullptr, 0, 0, PM_REMOVE)) { if (m.message == WM_QUIT) quit(true); if ((rulesWnd && IsDialogMessageW(rulesWnd, &m)) || (mixWnd && IsDialogMessageW(mixWnd, &m))) continue; TranslateMessage(&m); DispatchMessageW(&m); }
        if (mouseBusy) { mouseBusy = false; if (!handsOn()) Sleep(12); } // a fast mouse sends thousands of times a second; take them in one go
        std::vector<HANDLE> hs(regEvents, regEvents + REGALL); DWORD wait = INFINITE; ULONGLONG now = GetTickCount64();
        for (auto& j : jobs) { hs.push_back(j.proc); if (j.limit) { if (now >= j.limit) { TerminateProcess(j.proc, 9); j.limit = 0; } else wait = std::min<DWORD>(wait, (DWORD)(j.limit - now)); } }
        DWORD r = MsgWaitForMultipleObjectsEx((DWORD)hs.size(), hs.data(), wait, QS_ALLINPUT, MWMO_ALERTABLE | MWMO_INPUTAVAILABLE);
        if (r < REGS) { watchReg(r); if (L.games) SetTimer(mainWnd, T_SHOP, SHOPWAIT, nullptr); }
        else if (r < REGALL) { if (anyRecent()) { watchReg(r); SetTimer(mainWnd, T_PLAYED, 1000, nullptr); } else { RegCloseKey(regKeys[r]); regKeys[r] = nullptr; } }
        else if (r < hs.size()) finish(r - REGALL);
    }
}

// ---- starting it by hand

static void launch(const Str& exe) { Str cmd = L"\"" + exe + L"\" /start"; STARTUPINFOW s = {}; s.cb = sizeof s; PROCESS_INFORMATION i; if (CreateProcessW(nullptr, &cmd[0], nullptr, nullptr, FALSE, 0, nullptr, dirName(exe).c_str(), &s, &i)) { CloseHandle(i.hThread); CloseHandle(i.hProcess); } }

static Str exeOf(HWND w) { DWORD pid = 0, n = 2048; GetWindowThreadProcessId(w, &pid); wchar_t p[2048] = L""; HANDLE h = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid); if (h) { QueryFullProcessImageNameW(h, 0, p, &n); CloseHandle(h); } return p; }
static int front(bool update) { // update: a newer version that was just fetched, and already agreed to
    HWND running = FindWindowW(L"StowawayMain", nullptr); Str to = installedExe(); bool here = same(selfExe(), to);
    if (here) { if (running) PostMessageW(running, WM_AGAIN, 0, 0); else launch(to); return 0; }
    CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
    TASKDIALOGCONFIG t = {}; t.cbSize = sizeof t; t.hInstance = inst; t.pszWindowTitle = L"Stowaway"; t.pszMainIcon = MAKEINTRESOURCEW(1); t.dwCommonButtons = TDCBF_CANCEL_BUTTON; t.dwFlags = TDF_USE_COMMAND_LINKS | TDF_ALLOW_DIALOG_CANCELLATION;
    int pick = 0; BOOL tick = TRUE; bool quiet = false;
#ifdef STOWAWAY_TEST
    quiet = !env(L"STOWAWAY_QUIET").empty();
#endif
    if (update) quiet = true;
    bool known = isFile(homeDir() + L"\\layout.txt");
    if (isFile(to)) {
        TASKDIALOG_BUTTON b[] = {{10, L"Update to this version\nYour boxes stay the way they are."}};
        t.pszMainInstruction = L"Stowaway is already on this PC"; t.pButtons = b; t.cButtons = 1;
        if (quiet) pick = 10; else TaskDialogIndirect(&t, &pick, nullptr, nullptr);
        if (pick != 10) return 0;
        bool startup = startsWithWindows();
        for (int i = 0; i < 50 && running; i++) { if (!i) PostMessageW(running, WM_STOP, 0, 0); Sleep(100); running = FindWindowW(L"StowawayMain", nullptr); }
        if (install(startup)) launch(to);
        else { MessageBoxW(nullptr, L"The new version couldn't be put in place, so the old one stays. Try again after a restart.", L"Stowaway", MB_OK | MB_ICONWARNING); if (isFile(to)) launch(to); }
        return 0;
    }
    if (running && same(exeOf(running), selfExe())) { PostMessageW(running, WM_AGAIN, 0, 0); return 0; }
    if (running) { // tried out from another folder, never installed
        TASKDIALOG_BUTTON b[] = {{10, L"Use this version\nYour boxes stay the way they are."}};
        t.pszMainInstruction = L"Stowaway is already running"; t.pButtons = b; t.cButtons = 1;
        if (quiet) pick = 10; else TaskDialogIndirect(&t, &pick, nullptr, nullptr);
        if (pick != 10) return 0;
        PostMessageW(running, WM_STOP, 0, 0); for (int i = 0; i < 50 && FindWindowW(L"StowawayMain", nullptr); i++) Sleep(100);
        if (update) { if (install(startsWithWindows())) launch(to); } else launch(selfExe());
        return 0;
    }
    if (update) return 0;
    TASKDIALOG_BUTTON b[] = {{10, L"Sort my desktop\nBoxes for games, programs, folders and everything else, already filled."}, {11, L"Only my games\nA box with my installed games. The rest of the desktop goes in one other box."}, {12, L"Use the boxes I had\nThey're still remembered from last time."}};
    t.pszMainInstruction = L"Put your desktop in boxes?"; t.pButtons = b; t.cButtons = known ? 3 : 2; t.nDefaultButton = known ? 12 : 10;
    t.pszContent = L"Your files stay exactly where they are. The boxes take the place of Windows' own desktop icons, and you can go back to those at any time from the Stowaway icon by the clock.";
    t.pszVerificationText = L"Install it for me and start it with Windows"; t.dwFlags |= TDF_VERIFICATION_FLAG_CHECKED;
    if (quiet) { pick = env(L"STOWAWAY_QUIET") == L"games" ? 11 : 10; tick = env(L"STOWAWAY_QUIET") != L"try"; } else if (FAILED(TaskDialogIndirect(&t, &pick, nullptr, &tick))) pick = MessageBoxW(nullptr, t.pszContent, L"Put your desktop in boxes?", MB_OKCANCEL) == IDOK ? 10 : 0;
    if (pick < 10) return 0;
    if (pick < 12) {
        Layout l; l.welcomed = true; auto add = [&](wchar_t k, const wchar_t* name, const wchar_t* role, int color) { l.add(k, name, role)->color = color; };
        add('N', L"Games", L"games", 4);
        if (pick == 10) { add('N', L"Programs", L"programs", 0); add('N', L"Folders", L"folders", 2); }
        add('R', L"Everything else", L"", 7);
        CreateDirectoryW(homeDir().c_str(), nullptr);
        if (known) CopyFileW((homeDir() + L"\\layout.txt").c_str(), (homeDir() + L"\\layout-before.txt").c_str(), FALSE);
        saveText(homeDir() + L"\\layout.txt", writeLayout(l));
    }
    if (tick && install(true)) launch(to); else launch(selfExe());
    return 0;
}

int WINAPI wWinMain(HINSTANCE h, HINSTANCE, PWSTR line, int) {
    inst = h; Str a = trim(line);
    SetDllDirectoryW(L"");
    if (starts(a, L"/guard ")) return guardMain(a.c_str() + 7);
    if (starts(a, L"/helper ")) return helperMain(a.c_str() + 8);
    SetDefaultDllDirectories(LOAD_LIBRARY_SEARCH_SYSTEM32); // never a stray file next to a downloaded program
    if (starts(a, L"/remove")) return removeMain(trim(a.substr(7)).c_str());
    if (starts(a, L"/start")) return boxes();
    if (starts(a, L"/update")) return front(true);
    return front(false);
}
