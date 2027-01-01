#include "common.h"
#include <algorithm>
#include <math.h>

const wchar_t* const shopNames[5][2] = {{L"steam", L"Steam"}, {L"epic", L"Epic"}, {L"gog", L"GOG"}, {L"xbox", L"Xbox"}, {L"other", L"Other games"}};

static bool isShop(const Str& role) {
    for (auto& s : shopNames) if (role == s[0]) return true;
    return false;
}

Box* Layout::add(wchar_t kind, const Str& title, const Str& role) {
    Box* b = new Box; int top = 0;
    for (auto o : boxes) top = std::max(top, o->id);
    b->id = last = std::max(top, last) + 1; b->kind = kind; b->title = title; b->role = role;
    boxes.push_back(b);
    return b;
}
Box* Layout::rest() {
    for (auto b : boxes) if (b->kind == 'R') return b;
    return add('R', L"Everything else");
}
Box* Layout::byRole(const Str& role) {
    for (auto b : boxes) if (b->role == role && !role.empty()) return b;
    return nullptr;
}
Box* Layout::byId(int id) {
    for (auto b : boxes) if (b->id == id) return b;
    return nullptr;
}
void Layout::remove(Box* b) {
    if (b->kind == 'R') return;
    Box* r = rest();
    for (auto& i : b->items) { i.sel = false; if (!i.shop.empty()) i.hand = false; r->items.push_back(std::move(i)); } // games then find their own box again
    if (isShop(b->role)) gone.push_back(L"box:" + b->role); // or it would come straight back
    boxes.erase(std::find(boxes.begin(), boxes.end(), b));
    delete b;
}

// ---- tabs

std::vector<Box*> tabsOf(const Layout& l, const Box& b) {
    std::vector<Box*> v; for (auto x : l.boxes) if (x->id == b.id || (b.tab && x->tab == b.tab)) v.push_back(x);
    return v;
}
static void samePlace(Box& b, const Box& as) { b.mon = as.mon; b.x = as.x; b.y = as.y; b.w = as.w; b.h = as.h; b.rolled = as.rolled; b.keep = as.keep; b.open = as.open; b.rc = as.rc; b.dpi = as.dpi; b.away = as.away; }
void showTab(Layout& l, Box& b) {
    if (b.front) return;
    for (auto x : tabsOf(l, b)) if (x->front) { samePlace(b, *x); x->front = x->open = false; }
    b.front = true;
}
void tidy(Layout& l) {
    for (auto b : l.boxes) {
        if (b->kind == 'O') b->tab = 0;
        if (!b->tab) { b->front = true; continue; }
        auto all = tabsOf(l, *b); if (all[0] != b) continue; // once for each set
        if (all.size() < 2) { b->tab = 0; b->front = true; continue; }
        Box* f = nullptr; for (auto x : all) if (x->front && !f) f = x; else x->front = false;
        if (!f) { f = b; b->front = true; }
        for (auto x : all) if (x != f) { samePlace(*x, *f); x->open = false; }
    }
    l.rules.erase(std::remove_if(l.rules.begin(), l.rules.end(), [&](const Rule& r) { return !l.byId(r.box); }), l.rules.end());
}
void splitBox(Layout& l, Box& b) {
    if (!b.tab) return;
    auto all = tabsOf(l, b); if (b.front) for (auto x : all) if (x != &b) { showTab(l, *x); break; }
    b.tab = 0; b.front = true; b.open = false; b.mon.clear(); tidy(l);
}
void joinBox(Layout& l, Box& b, Box& to) {
    if (&b == &to || b.kind == 'O' || to.kind == 'O' || (b.tab && b.tab == to.tab)) return;
    splitBox(l, b);
    if (!to.tab) { int top = 0; for (auto x : l.boxes) top = std::max(top, x->tab); to.tab = top + 1; to.front = true; }
    b.tab = to.tab; b.front = false; tidy(l); showTab(l, b); // what was just moved is what shows
}

// ---- the user's own rules

static Str labelIn(const Item& i, bool folder) {
    if (!i.name.empty()) return i.name;
    Str n = baseName(i.id); size_t dot = n.find_last_of('.'); if (!folder && dot != Str::npos && dot > 0) n.resize(dot);
    return n;
}
bool ruleFits(const Rule& r, const Item& i, bool folder) {
    if (r.kind == 'F') return folder;
    if (r.kind == 'E' && (folder || i.kind == 'G' || i.kind == 'S')) return false;
    Str n = lower(r.kind == 'E' ? baseName(i.id) : labelIn(i, folder)); size_t dot = n.find_last_of('.');
    for (auto& x : split(lower(r.text), ',')) {
        Str t = trim(x); if (t.empty()) continue;
        if (r.kind == 'N') { if (n.find(t) != Str::npos) return true; continue; }
        t = t.substr(std::min(t.size(), t.find_first_not_of(L"*."))); if (!t.empty() && dot != Str::npos && n.substr(dot + 1) == t) return true;
    }
    return false;
}
static const Rule* ruleFor(const Layout& l, const Item& i, bool folder) { for (auto& r : l.rules) if (ruleFits(r, i, folder)) return &r; return nullptr; }
Moves wouldMove(const Layout& l, const Rule& r) {
    Moves m;
    for (auto b : l.boxes) if (b->kind != 'F' && b->id != r.box) for (auto& i : b->items) {
        if (!i.here || i.kind == 'L' || !ruleFits(r, i, i.folder) || ruleFor(l, i, i.folder)) continue;
        if (i.hand) m.byHand++; else { m.names.push_back(labelIn(i, i.folder)); m.from.push_back(b->kind == 'O' ? L"" : b->title); }
    }
    return m;
}

static Str fixed(double v) { wchar_t t[40]; swprintf(t, 40, L"%.2f", v); return t; }

Str writeLayout(const Layout& l) {
    Str o = L"stowaway\t1\r\n";
    auto opt = [&](const wchar_t* n, int v) { o += L"opt\t" + Str(n) + L"\t" + num(v) + L"\r\n"; };
    opt(L"icon", l.icon); opt(L"see", l.see); opt(L"split", l.split); opt(L"games", l.games); opt(L"lock", l.lock);
    opt(L"single", l.single); opt(L"sort", l.sort); opt(L"welcomed", l.welcomed); opt(L"mended", l.mended); opt(L"key", l.key); opt(L"join", l.join); opt(L"copied", l.copied); opt(L"news", l.news); opt(L"newsat", l.newsAt);
    if (!l.newest.empty()) o += L"newest\t" + escape(l.newest) + L"\r\n";
    for (auto& g : l.gone) o += L"gone\t" + escape(g) + L"\r\n";
    for (auto b : l.boxes) {
        o += L"box\t" + num(b->id) + L"\t" + b->kind + L"\t" + escape(b->role) + L"\t" + num(b->color) + L"\t" + num(b->rolled) + L"\t" + num(b->keep) + L"\t"
           + fixed(b->x) + L"\t" + fixed(b->y) + L"\t" + fixed(b->w) + L"\t" + fixed(b->h) + L"\t" + escape(b->mon) + L"\t" + escape(b->title) + L"\t" + escape(b->path) + L"\t" + num(b->byUse) + L"\t" + num(b->tab) + L"\t" + num(b->front) + L"\t" + num(b->recent) + L"\r\n";
        if (b->kind == 'F') continue;
        for (auto& i : b->items)
            o += L"item\t" + Str(1, i.kind) + L"\t" + num(i.hand) + L"\t" + num(i.seen) + L"\t" + escape(i.id) + L"\t" + escape(i.name) + L"\t" + escape(i.run) + L"\t" + escape(i.icon) + L"\t" + escape(i.shop) + L"\t" + num(i.used) + L"\t" + num(i.last) + L"\r\n";
    }
    for (auto& r : l.rules) o += L"rule\t" + Str(1, r.kind) + L"\t" + num(r.box) + L"\t" + escape(r.text) + L"\r\n";
    return o + L"end\r\n";
}

static double limited(const Str& s, double lo, double hi) {
    double v = wcstod(s.c_str(), nullptr);
    return v >= lo && v <= hi ? v : v > hi ? hi : lo; // also catches "not a number"
}

bool readLayout(const Str& text, Layout& l) {
    Strs lines = split(text, '\n');
    if (lines.empty() || !starts(lines[0], L"stowaway\t1")) return false;
    l.clear();
    Box* b = nullptr; bool end = false; Strs have;
    for (auto& raw : lines) {
        Strs f = split(trim(raw) == L"end" ? L"end" : raw.substr(0, raw.find_last_not_of(L"\r") + 1), '\t');
        if (f[0] == L"end") end = true;
        else if (f[0] == L"opt" && f.size() > 2) {
            int v = _wtoi(f[2].c_str());
            if (f[1] == L"icon") l.icon = std::min(128, std::max(24, v));
            else if (f[1] == L"see") l.see = std::min(100, std::max(10, v));
            else if (f[1] == L"split") l.split = v; else if (f[1] == L"games") l.games = v; else if (f[1] == L"lock") l.lock = v;
            else if (f[1] == L"single") l.single = v; else if (f[1] == L"sort") l.sort = v; else if (f[1] == L"welcomed") l.welcomed = v; else if (f[1] == L"mended") l.mended = v; else if (f[1] == L"key") l.key = v && !keyFits(v) ? KEY_FIRST : v; else if (f[1] == L"join") l.join = v;
            else if (f[1] == L"copied") l.copied = v; else if (f[1] == L"news") l.news = v; else if (f[1] == L"newsat") l.newsAt = v;
        } else if (f[0] == L"newest" && f.size() > 1) { Str v = unescape(f[1]); if (v.size() < 20 && v.find_first_not_of(L"0123456789.") == Str::npos) l.newest = v; }
        else if (f[0] == L"gone" && f.size() > 1) l.gone.push_back(unescape(f[1]));
        else if (f[0] == L"rule" && f.size() > 3 && f[1].size() == 1 && wcschr(L"NEF", f[1][0]) && l.rules.size() < 200) l.rules.push_back({f[1][0], unescape(f[3]), _wtoi(f[2].c_str())});
        else if (f[0] == L"box" && f.size() > 13 && f[2].size() == 1 && wcschr(L"NRFO", f[2][0])) {
            int id = _wtoi(f[1].c_str());
            b = l.add(f[2][0], unescape(f[12]), unescape(f[3]));
            if (id > 0) { bool used = false; for (auto o : l.boxes) used |= o != b && o->id == id; if (!used) b->id = id; }
            b->color = (int)limited(f[4], 0, 63); b->rolled = f[5] == L"1"; b->keep = f[6] == L"1";
            b->x = limited(f[7], -20000, 20000); b->y = limited(f[8], -20000, 20000); b->w = limited(f[9], 60, 8000); b->h = limited(f[10], 28, 8000);
            b->mon = unescape(f[11]); b->path = unescape(f[13]); b->byUse = f.size() > 14 && f[14] == L"1"; if (f.size() > 16) { b->tab = std::max(0, _wtoi(f[15].c_str())); b->front = f[16] == L"1"; } b->recent = f.size() > 17 && f[17] == L"1";
            if (b->kind == 'R') for (auto o : l.boxes) if (o != b && o->kind == 'R') { b->kind = 'N'; break; }
        } else if (f[0] == L"item" && b && f.size() > 8 && f[1].size() == 1 && wcschr(L"DPSLG", f[1][0])) {
            Item i; i.kind = f[1][0]; i.hand = f[2] == L"1"; i.seen = _wtoi(f[3].c_str());
            i.id = unescape(f[4]); i.name = unescape(f[5]); i.run = unescape(f[6]); i.icon = unescape(f[7]); i.shop = unescape(f[8]); i.used = f.size() > 9 ? std::max(0, _wtoi(f[9].c_str())) : 0; i.last = f.size() > 10 ? std::max(0LL, _wtoi64(f[10].c_str())) : 0;
            i.here = i.kind == 'L' || i.kind == 'G';
            Str key = lower(Str(1, i.kind) + i.id);
            if (i.id.empty() || std::find(have.begin(), have.end(), key) != have.end()) continue;
            have.push_back(key);
            b->items.push_back(std::move(i));
        }
    }
    l.rest(); tidy(l);
    return end;
}

static Str tokenOf(const Item& i) { return lower(Str(1, i.kind) + L"\t" + i.id); }

Str lookOf(const Layout& l) {
    Str o = num(l.icon) + L"," + num(l.see) + L"," + num(l.split) + L"," + num(l.games) + L"," + num(l.sort) + L"\n"; Strs gone = l.gone; std::sort(gone.begin(), gone.end()); for (auto& g : gone) o += g + L"\n";
    for (auto b : l.boxes) {
        o += L"box\t" + num(b->id) + b->kind + b->role + L"\t" + b->title + L"\t" + b->path + L"\t" + b->mon + L"\t" + fixed(b->x) + L"\t" + fixed(b->y) + L"\t" + fixed(b->w) + L"\t" + fixed(b->h) + L"\t" + num(b->color * 32 + b->rolled + b->keep * 2 + b->byUse * 4 + b->recent * 8) + L"\t" + num(b->tab) + L"\n"; if (b->kind == 'F') continue;
        Strs v; for (auto& i : b->items) v.push_back(tokenOf(i) + L"\t" + i.name + num(i.hand)); if (b->byUse) std::sort(v.begin(), v.end()); for (auto& x : v) o += x + L"\n";
    }
    for (auto& r : l.rules) o += Str(1, r.kind) + num(r.box) + r.text + L"\n";
    return o;
}
void goBack(Layout& now, Layout& then) {
    struct Had { Str token; Item i; int box; wchar_t kind; Str role, title; bool used; }; std::vector<Had> had; // what is known about each icon stays; only its place is as it was
    for (auto b : now.boxes) if (b->kind != 'F') for (auto& i : b->items) { Str t = tokenOf(i); had.push_back({t, std::move(i), b->id, b->kind, b->role, b->title, false}); }
    for (auto b : then.boxes) {
        if (b->kind == 'F') { for (auto o : now.boxes) if (o->kind == 'F' && same(o->path, b->path) && b->items.empty()) b->items = std::move(o->items); continue; }
        for (auto& i : b->items) {
            Str t = tokenOf(i); Had* h = nullptr; for (auto& x : had) if (!x.used && x.token == t) { h = &x; break; }
            if (!h) { if (i.kind != 'L') i.here = false; continue; } // gone since, or not looked for yet: the next look tells
            Item n = std::move(h->i); h->used = true; n.hand = i.hand; n.name = i.name; n.sel = false; n.used = std::max(n.used, i.used); n.last = std::max(n.last, i.last); n.seen = std::max(n.seen, i.seen); i = std::move(n);
        }
    }
    // What came since: in the same box if it was there, or where new things go. A link is known only here, so it's never dropped.
    for (auto& h : had) {
        if (h.used || (h.i.kind == 'G' && std::find(then.gone.begin(), then.gone.end(), h.i.id) != then.gone.end())) continue;
        Box* b = then.byId(h.box); if (!b || b->kind != h.kind || h.kind == 'O' || b->role != h.role || (h.role.empty() && b->title != h.title)) b = nullptr;
        if (!b) b = then.byRole(h.role); if (b && b->kind == 'F') b = nullptr;
        h.i.sel = false; if (!b) { b = then.rest(); h.i.hand &= h.kind == 'R'; }
        b->items.push_back(std::move(h.i));
    }
    then.last = std::max(then.last, now.last);
    for (auto b : now.boxes) b->items.clear();
    now.boxes.swap(then.boxes); now.gone.swap(then.gone); now.rules.swap(then.rules);
    std::swap(now.icon, then.icon); std::swap(now.see, then.see); std::swap(now.split, then.split); std::swap(now.games, then.games); std::swap(now.sort, then.sort); now.last = then.last;
    tidy(now); // the key, the clicks and what is asked online are settings, and stay
}

bool saveText(const Str& path, const Str& text) {
    std::string b = utf8(text);
    Str fresh = path + L".new";
    HANDLE f = CreateFileW(fresh.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, 0, nullptr);
    if (f == INVALID_HANDLE_VALUE) return false;
    DWORD n = 0; bool ok = WriteFile(f, b.data(), (DWORD)b.size(), &n, nullptr) && n == b.size() && FlushFileBuffers(f);
    CloseHandle(f);
    return ok && MoveFileExW(fresh.c_str(), path.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH);
}

// ---- places

int monOf(const std::vector<Mon>& ms, const Str& id) {
    for (size_t i = 0; i < ms.size(); i++) if (ms[i].id == id) return (int)i;
    return -1;
}
static int px(double v, int dpi) { return (int)floor(v * dpi / 96 + .5); }

RECT placeBox(const Box& b, const Mon& m, double h) {
    int mw = m.work.right - m.work.left, mh = m.work.bottom - m.work.top;
    int w = std::min(px(b.w, m.dpi), mw), t = std::min(px(h, m.dpi), mh);
    int x = std::max(0, std::min(px(b.x, m.dpi), mw - w)), y = std::max(0, std::min(px(b.y, m.dpi), mh - t));
    return {m.work.left + x, m.work.top + y, m.work.left + x + w, m.work.top + y + t};
}
static bool hits(const RECT& a, const RECT& b) { return a.left < b.right && b.left < a.right && a.top < b.bottom && b.top < a.bottom; }

RECT freeSpot(const std::vector<RECT>& taken, const RECT& work, int w, int h, int gap) {
    w = std::min<int>(w, work.right - work.left); h = std::min<int>(h, work.bottom - work.top);
    for (int x = work.left + gap; x + w <= work.right; x += 8)
        for (int y = work.top + gap; y + h <= work.bottom; y += 8) {
            RECT r = {x, y, x + w, y + h}, wide = {x - gap + 1, y - gap + 1, x + w + gap - 1, y + h + gap - 1};
            const RECT* in = nullptr;
            for (auto& t : taken) if (hits(wide, t)) { in = &t; break; }
            if (!in) return r;
            y = std::max<int>(y, in->bottom + gap - 8); // nothing fits before the end of that one
        }
    int n = (int)taken.size() % 12 * 24;
    int x = std::max<int>(work.left, std::min<int>(work.left + gap + n, work.right - w)), y = std::max<int>(work.top, std::min<int>(work.top + gap + n, work.bottom - h));
    return {x, y, x + w, y + h};
}

void placeAll(Layout& l, const std::vector<Mon>& ms, double titleH) {
    if (ms.empty()) return;
    int main = 0;
    for (size_t i = 0; i < ms.size(); i++) if (ms[i].primary) main = (int)i;
    std::vector<RECT> taken;
    for (int pass = 0; pass < 2; pass++)
        for (auto b : l.boxes) {
            if (!b->front) continue;
            int m = monOf(ms, b->mon);
            if ((m < 0) != (pass == 1)) continue;
            double h = b->rolled && !b->open ? titleH : b->h;
            b->away = m < 0;
            const Mon& at = ms[m < 0 ? main : m];
            b->dpi = at.dpi; b->rc = placeBox(*b, at, h);
            if (m < 0) { // its screen is off: borrow a free spot, and go back when the screen does
                bool clash = false;
                for (auto& t : taken) clash |= hits(t, b->rc);
                if (clash) b->rc = freeSpot(taken, at.work, b->rc.right - b->rc.left, b->rc.bottom - b->rc.top, px(8, at.dpi));
            }
            taken.push_back(b->rc);
        }
    for (auto b : l.boxes) if (!b->front) for (auto f : tabsOf(l, *b)) if (f->front) { b->rc = f->rc; b->dpi = f->dpi; b->away = f->away; }
}

void keepPlace(Box& b, const RECT& rc, const Mon& m, bool size) {
    b.mon = m.id; b.dpi = m.dpi; b.rc = rc; b.away = false;
    b.x = (rc.left - m.work.left) * 96.0 / m.dpi; b.y = (rc.top - m.work.top) * 96.0 / m.dpi;
    if (size) { b.w = (rc.right - rc.left) * 96.0 / m.dpi; b.h = (rc.bottom - rc.top) * 96.0 / m.dpi; }
}

static void nearer(int from, int to, int reach, int& best) { if (abs(to - from) <= reach && abs(to - from) < abs(best)) best = to - from; }

void snapMove(RECT& r, const RECT& work, const std::vector<RECT>& others, int reach) {
    int dx = reach + 1, dy = reach + 1, gap = reach;
    nearer(r.left, work.left, reach, dx); nearer(r.left, work.left + gap, reach / 2, dx); nearer(r.right, work.right, reach, dx); nearer(r.right, work.right - gap, reach / 2, dx);
    nearer(r.top, work.top, reach, dy); nearer(r.top, work.top + gap, reach / 2, dy); nearer(r.bottom, work.bottom, reach, dy); nearer(r.bottom, work.bottom - gap, reach / 2, dy);
    for (auto& o : others) {
        if (r.top < o.bottom + 4 * reach && o.top < r.bottom + 4 * reach) {
            nearer(r.left, o.right + gap, reach, dx); nearer(r.right, o.left - gap, reach, dx); nearer(r.left, o.left, reach, dx); nearer(r.right, o.right, reach, dx);
        }
        if (r.left < o.right + 4 * reach && o.left < r.right + 4 * reach) {
            nearer(r.top, o.bottom + gap, reach, dy); nearer(r.bottom, o.top - gap, reach, dy); nearer(r.top, o.top, reach, dy); nearer(r.bottom, o.bottom, reach, dy);
        }
    }
    OffsetRect(&r, abs(dx) <= reach ? dx : 0, abs(dy) <= reach ? dy : 0);
}

void snapSize(RECT& r, int e, const RECT& work, const std::vector<RECT>& others, int reach, int minW, int minH) {
    int gap = reach;
    auto edge = [&](LONG& v, bool x, bool low) {
        int d = reach + 1;
        nearer(v, x ? (low ? work.left : work.right) : (low ? work.top : work.bottom), reach, d);
        for (auto& o : others) {
            if (x ? !(r.top < o.bottom + 4 * reach && o.top < r.bottom + 4 * reach) : !(r.left < o.right + 4 * reach && o.left < r.right + 4 * reach)) continue;
            if (x) { nearer(v, low ? o.right + gap : o.left - gap, reach, d); nearer(v, low ? o.left : o.right, reach, d); }
            else { nearer(v, low ? o.bottom + gap : o.top - gap, reach, d); nearer(v, low ? o.top : o.bottom, reach, d); }
        }
        if (abs(d) <= reach) v += d;
    };
    if (e & EL) { edge(r.left, true, true); r.left = std::min<LONG>(r.left, r.right - minW); }
    if (e & ER) { edge(r.right, true, false); r.right = std::max<LONG>(r.right, r.left + minW); }
    if (e & ET) { edge(r.top, false, true); r.top = std::min<LONG>(r.top, r.bottom - minH); }
    if (e & EB) { edge(r.bottom, false, false); r.bottom = std::max<LONG>(r.bottom, r.top + minH); }
}

void DoubleClick::front(DWORD t, POINT q) {
    if (one && !guess && t - at < 300) return; // that click was seen
    one = guess = true; at = t; p = q;
}
bool DoubleClick::press(DWORD t, POINT q, DWORD within, int dx, int dy) {
    bool first = guess && (int)(t - at) <= 0; // the click that brought the desktop to the front, reported after all
    if (one && !first && t - at <= within && abs(q.x - p.x) <= dx && abs(q.y - p.y) <= dy) { one = guess = false; return true; }
    one = true; guess = false; at = t; p = q;
    return false;
}

// ---- sorting

static Str plainTitle(const Str& s) { // "Co-op games", "coop" and "CO OP" are the same name
    Str o; for (wchar_t c : lower(s)) if (IsCharAlphaNumericW(c)) o += c;
    for (auto w : {L"games", L"game"}) { size_t n = wcslen(w); if (o.size() > n && o.compare(o.size() - n, n, w) == 0) { o.resize(o.size() - n); break; } }
    return o;
}

static void adoptGames(Layout& l) { // a box the user made and called Games does the job of the one that's missing
    if (!l.byRole(L"games")) for (auto b : l.boxes) if (b->kind == 'N' && b->role.empty() && plainTitle(b->title) == L"games") { b->role = L"games"; return; }
}

Str kindName(const Str& tag) { Str o; for (wchar_t c : tag) { if (c == '|') o += L" + "; else o += c; } return o; }
bool kindFits(const Str& tag, const Strs& tags) {
    for (auto& k : split(tag, '|')) { bool have = false; for (auto& t : tags) have |= same(t, k); if (!have) return false; }
    return !tag.empty();
}
static bool isMix(const Str& role) { return starts(role, L"tag:") && role.find('|') != Str::npos; }
// Whether a box for this kind takes the icon from where it is now, when the user asks for that box by
// name: also games put in Games by hand, but not what the user put in other boxes. from: the box whose menu it was picked in.
static bool taken(const Layout& l, const Box& x, const Item& i, const Str& tag, int from, bool* byHand = nullptr) {
    bool mix = isMix(L"tag:" + tag), ours = x.role == L"games" || isShop(x.role) || x.kind == 'R' || x.id == from;
    if (x.kind == 'F' || x.kind == 'O' || (starts(x.role, L"tag:") && (!mix || isMix(x.role)))) return false; // two kinds go before one
    if (!kindFits(tag, i.tags) || i.dead || i.kind == 'L' || ruleFor(l, i, i.folder)) return false;
    if (i.hand && (!ours || starts(x.role, L"tag:"))) { if (byHand) *byHand = true; return false; }
    return true;
}
Moves wouldTake(const Layout& l, const Str& tag) {
    Moves m; for (auto b : l.boxes) for (auto& i : b->items) { bool hand = false; if (!i.here) continue; if (taken(l, *b, i, tag, 0, &hand)) { m.names.push_back(labelIn(i, i.folder)); m.from.push_back(b->title); } m.byHand += hand; }
    return m;
}

static Box* gameBox(Layout& l, const Str& shop, const Strs& tags) {
    // A game shows once, in the first box that fits it; boxes for a kind of game come before the rest.
    // Two kinds at once say more than one, so those boxes come first of all.
    for (bool mix : {true, false}) for (auto b : l.boxes) if (starts(b->role, L"tag:") && isMix(b->role) == mix && kindFits(b->role.substr(4), tags)) return b;
    if (l.split && !shop.empty()) {
        if (Box* b = l.byRole(shop)) return b;
        if (std::find(l.gone.begin(), l.gone.end(), L"box:" + shop) == l.gone.end())
            for (auto& s : shopNames) if (shop == s[0]) return l.add('N', s[1], shop); // no screen yet: the caller finds a spot
    }
    if (Box* b = l.byRole(L"games")) return b;
    return l.rest();
}

// Icons that came in by themselves stand in order of name, after the ones placed by hand.
static void sortByName(Box& b) {
    std::stable_sort(b.items.begin(), b.items.end(), [](const Item& a, const Item& c) {
        if (a.hand != c.hand) return a.hand;
        if (a.hand) return false;
        const Str& x = a.name.empty() ? a.id : a.name; const Str& y = c.name.empty() ? c.id : c.name;
        return CompareStringOrdinal(x.c_str(), -1, y.c_str(), -1, TRUE) == CSTR_LESS_THAN;
    });
}
bool sortByUse(Box& b) {
    auto more = [](const Item& a, const Item& c) { return a.used > c.used; };
    if (std::is_sorted(b.items.begin(), b.items.end(), more)) return false;
    std::stable_sort(b.items.begin(), b.items.end(), more); return true; // as often: the order they had
}

bool rankPlayed(Box& b) {
    std::vector<Item*> v; for (auto& i : b.items) if (i.here && i.last) v.push_back(&i);
    std::stable_sort(v.begin(), v.end(), [](const Item* a, const Item* c) { return a->last > c->last; });
    std::vector<int> was; for (auto& i : b.items) { was.push_back(i.rank); i.rank = 0; }
    for (size_t n = 0; n < v.size(); n++) v[n]->rank = (int)n + 1;
    for (size_t n = 0; n < was.size(); n++) if (was[n] != b.items[n].rank) return true;
    return false;
}
int topRow(const Box& b, int cols) { int n = 0; if (b.recent) for (auto& i : b.items) n += i.here && i.rank; return std::min(n, cols); }
std::vector<int> orderOf(const Box& b, int cols) {
    std::vector<int> v, rest; for (size_t n = 0; n < b.items.size(); n++) if (b.items[n].here) (b.recent && b.items[n].rank ? v : rest).push_back((int)n);
    std::sort(v.begin(), v.end(), [&](int a, int c) { return b.items[a].rank != b.items[c].rank ? b.items[a].rank < b.items[c].rank : a < c; });
    if ((int)v.size() > cols) { rest.insert(rest.end(), v.begin() + cols, v.end()); v.resize(cols); std::sort(rest.begin(), rest.end()); } // each game shows once
    v.insert(v.end(), rest.begin(), rest.end()); return v;
}
bool notePlayed(Layout& l, const std::vector<Played>& v) {
    bool any = false;
    for (auto b : l.boxes) if (b->kind != 'F') for (auto& i : b->items) for (auto& p : v) {
        if (i.play.empty() || p.at <= i.last || !(p.key.empty() ? same(p.exe, i.play) || inside(p.exe, i.play) : p.key == i.key)) continue;
        i.last = p.at; any = true;
    }
    return any;
}

static void dropEmptyGames(Layout& l) {
    if (!l.split) return;
    if (Box* g = l.byRole(L"games")) if (g->items.empty()) { l.boxes.erase(std::find(l.boxes.begin(), l.boxes.end(), g)); delete g; }
}

void sortDesktop(Layout& l, const std::vector<std::pair<Str, Sorted>>& desk, const std::vector<Found>& games, bool looked, int day) {
    const int remember = 60; // days
    l.rest();
    // What is on the desktop now, and what isn't any more.
    std::vector<std::pair<Str, const Sorted*>> now;
    for (auto& d : desk) now.push_back({lower(d.first), &d.second});
    std::vector<bool> placed(now.size());
    Strs covered;
    for (auto& n : now) if (!n.second->key.empty() && !n.second->dead) covered.push_back(n.second->key);
    auto isCovered = [&](const Str& key) { return std::find(covered.begin(), covered.end(), key) != covered.end(); };
    for (auto b : l.boxes) {
        if (b->kind == 'F') continue;
        for (auto& i : b->items) {
            if (i.kind == 'L' || i.kind == 'G') continue;
            i.here = false;
            Str t = tokenOf(i);
            for (size_t k = 0; k < now.size(); k++)
                if (!placed[k] && now[k].first == t) { placed[k] = i.here = true; i.seen = day; i.dead = now[k].second->dead; i.shop = now[k].second->shop; if (looked) { i.key = now[k].second->key; i.play = now[k].second->play; } break; }
        }
    }
    // A new shortcut to a game that already has an icon of ours takes that icon's place.
    for (size_t k = 0; k < now.size(); k++) {
        if (placed[k]) continue;
        Item i; i.kind = desk[k].first[0]; i.id = desk[k].first.substr(2); i.seen = day; i.dead = now[k].second->dead; i.shop = now[k].second->shop; i.key = now[k].second->key; i.play = now[k].second->play;
        bool done = false;
        if (!now[k].second->key.empty())
            for (auto b : l.boxes) for (auto& g : b->items) if (!done && g.kind == 'G' && g.hand && g.id == now[k].second->key) { i.hand = true; i.used = g.used; i.last = g.last; g = i; done = true; }
        if (!done) l.rest()->items.push_back(std::move(i));
    }
    // Games.
    if (looked && !l.mended && l.games && !l.split) adoptGames(l);
    struct Count { Str first; int second; long long last; }; std::vector<Count> counts; // how often a game was opened goes along to its new shortcut
    if (looked) {
        // Where the user put our icon for a game, its own shortcut goes once it turns out to be the same
        // game, unless that one was put somewhere by hand as well.
        for (auto b : l.boxes) for (size_t n = 0; n < b->items.size(); n++) {
            if (b->items[n].kind != 'G' || !b->items[n].hand || !isCovered(b->items[n].id)) continue;
            for (auto& d : now) {
                if (d.second->key != b->items[n].id || d.second->dead) continue;
                Box* o = nullptr; size_t m = 0; bool hand = false;
                for (auto x : l.boxes) if (x->kind != 'F') for (size_t k = 0; k < x->items.size(); k++) if (x->items[k].here && tokenOf(x->items[k]) == d.first) { hand = x->items[k].hand; o = x; m = k; }
                if (!o || hand) break;
                Item i = std::move(o->items[m]); i.hand = true; i.used += b->items[n].used; i.last = std::max(i.last, b->items[n].last); b->items[n] = std::move(i); o->items.erase(o->items.begin() + m); if (o == b && m < n) n--;
                break;
            }
        }
        for (auto b : l.boxes)
            for (size_t n = b->items.size(); n--;) {
                Item& i = b->items[n];
                if (i.kind != 'G') continue;
                const Found* f = nullptr;
                for (auto& g : games) if (g.key == i.id) f = &g;
                i.here = f != nullptr;
                if (f) { i.seen = day; i.shop = f->shop; i.run = f->run; i.dir = i.play = f->dir; i.key = i.id; if (!f->tags.empty()) i.tags = f->tags; if (i.name.empty()) i.name = f->name; if (i.icon != f->icon) { i.icon = f->icon; i.askedPx = 0; } }
                if ((i.used || i.last) && isCovered(i.id)) counts.push_back({i.id, i.used, i.last});
                if (isCovered(i.id) || (!l.games && !i.hand)) b->items.erase(b->items.begin() + n);
            }
        if (l.games) for (auto& g : games) {
            if (isCovered(g.key) || std::find(l.gone.begin(), l.gone.end(), g.key) != l.gone.end()) continue;
            bool have = false;
            for (auto b : l.boxes) for (auto& i : b->items) have |= i.kind == 'G' && i.id == g.key;
            if (have) continue;
            Item i; i.kind = 'G'; i.id = g.key; i.name = g.name; i.run = g.run; i.icon = g.icon; i.shop = g.shop; i.dir = i.play = g.dir; i.key = g.key; i.seen = day;
            i.tags = g.tags; gameBox(l, g.shop, g.tags)->items.push_back(std::move(i));
        }
    }
    // Whatever the user hasn't placed goes where its kind belongs.
    struct Move { Item i; int to; };
    std::vector<Move> moves;
    for (size_t bi = 0; bi < l.boxes.size(); bi++) {
        Box* b = l.boxes[bi];
        if (b->kind == 'F') continue;
        for (size_t n = 0; n < b->items.size();) {
            Item& i = b->items[n];
            if (!i.here && day - i.seen > remember) { b->items.erase(b->items.begin() + n); continue; }
            Box* to = b;
            Str kind = i.kind == 'G' ? L"game" : L"", t = tokenOf(i);
            for (auto& d : now) if (d.first == t) { kind = d.second->kind; for (auto& c : counts) if (c.first == d.second->key) { i.used += c.second; i.last = std::max(i.last, c.last); c.second = 0; } }
            if (looked && !l.mended && b->kind == 'R' && kind == L"game") i.hand = false; // 0.1.0 could leave games here for good
            if (kind == L"game" && looked && i.kind != 'G') for (auto& d : now) if (d.first == t) for (auto& g : games) if (g.key == d.second->key && !g.tags.empty()) i.tags = g.tags;
            if (!i.hand && i.here && i.kind != 'L') {
                if (kind == L"game" && i.kind != 'G' && !l.games) kind = L"program";
                const Rule* own = ruleFor(l, i, i.folder || kind == L"folder");
                if (own && l.byId(own->box)) to = l.byId(own->box); // the user's own rules come before ours
                else if (kind == L"game" && !looked) to = b; // not until it's known what kind of game it is
                else if (kind == L"game" && !i.dead && i.tags.empty() && starts(b->role, L"tag:")) to = b; // Steam's notes couldn't be read this time
                else if (kind == L"game") to = i.dead ? l.rest() : gameBox(l, i.shop, i.tags);
                else if (!l.sort && b->role.empty()) to = b;
                else if (kind == L"program") to = l.byRole(L"programs") ? l.byRole(L"programs") : l.rest();
                else if (kind == L"folder") to = l.byRole(L"folders") ? l.byRole(L"folders") : l.rest();
                else if (!kind.empty()) to = l.rest();
            }
            if (to != b) { moves.push_back({std::move(i), to->id}); b->items.erase(b->items.begin() + n); }
            else n++;
        }
    }
    for (auto& m : moves) if (Box* b = l.byId(m.to)) b->items.push_back(std::move(m.i));
    for (auto b : l.boxes) if (!b->role.empty() && !moves.empty()) sortByName(*b);
    if (looked) { // what the shops themselves know about when a game was last played
        l.mended = true;
        for (auto b : l.boxes) if (b->kind != 'F') for (auto& i : b->items) if (!i.key.empty() && !i.play.empty()) for (auto& g : games) if (g.key == i.key) i.last = std::max(i.last, g.last);
    }
    // A loose icon whose file is gone leaves nothing to show.
    dropEmptyGames(l);
}

void splitGames(Layout& l, bool split, int day) {
    l.gone.erase(std::remove_if(l.gone.begin(), l.gone.end(), [](const Str& g) { return starts(g, L"box:"); }), l.gone.end());
    l.split = split; l.games = true;
    if (split) {
        std::vector<Item> all;
        if (Box* g = l.byRole(L"games"))
            for (size_t n = 0; n < g->items.size();) {
                if (!g->items[n].shop.empty()) { all.push_back(std::move(g->items[n])); g->items.erase(g->items.begin() + n); } else n++;
            }
        for (auto& i : all) { Str shop = i.shop; gameBox(l, shop, i.tags)->items.push_back(std::move(i)); }
        dropEmptyGames(l);
    } else {
        adoptGames(l); Box* g = l.byRole(L"games");
        if (!g) {
            g = l.add('N', L"Games", L"games");
            for (auto& s : shopNames) if (Box* o = l.byRole(s[0])) { g->mon = o->mon; g->x = o->x; g->y = o->y; g->w = o->w; g->h = o->h; g->color = o->color; break; }
        }
        for (auto& s : shopNames) if (Box* o = l.byRole(s[0])) {
            for (auto& i : o->items) g->items.push_back(std::move(i));
            l.boxes.erase(std::find(l.boxes.begin(), l.boxes.end(), o)); delete o;
        }
    }
    (void)day;
}

bool tagBox(Layout& l, const Str& tag, bool on, int from) {
    Box* b = l.byRole(L"tag:" + tag);
    if (on == (b != nullptr)) return false;
    if (on) {
        // A box the user already made for this, by its name, is the one to fill.
        for (auto x : l.boxes) if (!b && x->kind == 'N' && x->role.empty() && plainTitle(x->title) == plainTitle(kindName(tag))) { b = x; b->role = L"tag:" + tag; }
        if (!b) { b = l.add('N', kindName(tag), L"tag:" + tag); b->color = (int)l.boxes.size() % 8; }
        l.games = true;
        // Asked for by name, so what is known already goes there at once, also games that were put in
        // Games by hand. Boxes the user made for something else keep theirs. The next look finds the rest.
        for (auto x : l.boxes) {
            if (x == b) continue;
            for (size_t n = 0; n < x->items.size();) {
                Item& i = x->items[n]; if (!taken(l, *x, i, tag, from)) { n++; continue; }
                i.hand = i.sel = false; b->items.push_back(std::move(i)); x->items.erase(x->items.begin() + n);
            }
        }
        sortByName(*b); dropEmptyGames(l);
        return true;
    }
    std::vector<Item> all = std::move(b->items);
    l.boxes.erase(std::find(l.boxes.begin(), l.boxes.end(), b)); delete b;
    for (auto& i : all) { Str shop = i.shop; if (!shop.empty()) i.hand = false; (shop.empty() ? l.rest() : gameBox(l, shop, i.tags))->items.push_back(std::move(i)); }
    return true;
}
