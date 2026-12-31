// What kind of game each Steam game is, from the notes the Steam app keeps on this PC. Nothing is
// looked up online. Steam changed how it keeps them in late 2026: from one file to a folder of 256.
#include "common.h"
#include "tags.h"
#include <algorithm>

// Steam's own list of features, the ones that say who you can play with and how.
static const struct { int id; const wchar_t* name; } features[] = {{2, L"Single-player"}, {1, L"Multi-player"}, {9, L"Co-op"}, {38, L"Online co-op"}, {39, L"Split screen co-op"}, {48, L"LAN co-op"}, {49, L"PvP"}, {36, L"Online PvP"}, {37, L"Split screen PvP"}, {47, L"LAN PvP"}, {24, L"Split screen"}, {20, L"MMO"}, {27, L"Cross-platform multiplayer"}, {28, L"Full controller support"}, {53, L"VR supported"}, {54, L"VR only"}};

const std::vector<Str>& featureNames() { static std::vector<Str> v; if (v.empty()) for (auto& f : features) v.push_back(f.name); return v; }

typedef const unsigned char* Bytes;
static uint32_t u32(Bytes p) { return p[0] | p[1] << 8 | p[2] << 16 | (uint32_t)p[3] << 24; }
static uint64_t u64(Bytes p) { return u32(p) | (uint64_t)u32(p + 4) << 32; }

struct Reader { // Steam's binary lists: a kind, a name and a value, over and over
    Bytes p, end; const std::vector<const char*>* names; bool ok = true; std::vector<int> cats, tags;
    std::string text() { Bytes q = p; while (q < end && *q) q++; if (q >= end) { ok = false; return ""; } std::string s((const char*)p, q - p); p = q + 1; return s; }
    std::string name() {
        if (!names) return text();
        if (end - p < 4) { ok = false; return ""; }
        uint32_t n = u32(p); p += 4; if (n >= names->size()) { ok = false; return ""; }
        return (*names)[n];
    }
    // where: 0 outside, 1 in the app's notes, 2 in "common", 3 in its features, 4 in its tags
    void list(int where, int deep) {
        while (ok && p < end) {
            int kind = *p++; if (kind == 8 || kind == 11) return;
            std::string n = name(); if (!ok) return;
            if (kind == 0) {
                if (deep > 40) { ok = false; return; }
                int to = where == 0 && !_stricmp(n.c_str(), "appinfo") ? 1 : where <= 1 && !_stricmp(n.c_str(), "common") ? 2 : where == 2 && !_stricmp(n.c_str(), "category") ? 3 : where == 2 && !_stricmp(n.c_str(), "store_tags") ? 4 : 9;
                list(to, deep + 1); continue;
            }
            long long v = 0;
            if (kind == 1) { v = _atoi64(text().c_str()); }
            else if (kind == 2 || kind == 3 || kind == 4 || kind == 6) { if (end - p < 4) { ok = false; return; } v = u32(p); p += 4; }
            else if (kind == 7 || kind == 10) { if (end - p < 8) { ok = false; return; } v = (long long)u64(p); p += 8; }
            else { ok = false; return; }
            if (where == 3 && v && !_strnicmp(n.c_str(), "category_", 9)) cats.push_back(atoi(n.c_str() + 9));
            if (where == 4) tags.push_back((int)v);
        }
    }
};

static Strs namesOf(const Reader& r) {
    Strs out;
    for (auto& f : features) if (std::find(r.cats.begin(), r.cats.end(), f.id) != r.cats.end()) out.push_back(f.name);
    for (int t : r.tags) for (auto& s : storeTags) if (s.id == t) {
        Str n = s.name; for (auto& f : features) if (same(n, f.name)) n = f.name; // "Co-op" is a feature as well as a tag
        if (std::find(out.begin(), out.end(), n) == out.end()) out.push_back(n);
    }
    // "Co-op" stands for every way of playing together, whichever of them Steam or its players noted.
    for (auto c : {L"Online co-op", L"Split screen co-op", L"LAN co-op", L"Local Co-Op", L"Co-op Campaign"})
        if (std::find(out.begin(), out.end(), c) != out.end() && std::find(out.begin(), out.end(), L"Co-op") == out.end()) out.push_back(L"Co-op");
    return out;
}
static Strs parse(Bytes p, Bytes end, const std::vector<const char*>* names) {
    Reader r = {p, end, names, true, {}, {}}; r.list(0, 0);
    return namesOf(r); // also when it stops early: what was read by then is right
}
static bool strings(Bytes p, Bytes end, uint32_t count, std::vector<const char*>& out) {
    if (count > 1000000) return false;
    for (uint32_t i = 0; i < count; i++) { Bytes q = (Bytes)memchr(p, 0, end - p); if (!q) return false; out.push_back((const char*)p); p = q + 1; }
    return true;
}

struct Mapped { // a file read in place, without loading it whole
    HANDLE f, m = nullptr; Bytes p = nullptr; size_t n = 0;
    explicit Mapped(const Str& path) {
        f = CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr, OPEN_EXISTING, 0, nullptr); LARGE_INTEGER s;
        if (f != INVALID_HANDLE_VALUE && GetFileSizeEx(f, &s) && s.QuadPart > 16 && (m = CreateFileMappingW(f, nullptr, PAGE_READONLY, 0, 0, nullptr)) != nullptr) { p = (Bytes)MapViewOfFile(m, FILE_MAP_READ, 0, 0, 0); n = p ? (size_t)s.QuadPart : 0; }
    }
    ~Mapped() { if (p) UnmapViewOfFile(p); if (m) CloseHandle(m); if (f != INVALID_HANDLE_VALUE) CloseHandle(f); }
};

int steamShard(uint32_t id) { uint32_t h = id; h ^= h >> 16; h *= 0x85EBCA6B; h ^= h >> 13; h *= 0xC2B2AE35; h ^= h >> 16; return h & 255; }

static bool fromShard(const Str& path, const std::vector<uint32_t>& ids, std::vector<Strs>& out) {
    Mapped f(path); if (f.n < 44 || u32(f.p) != 0x0756442A) return false;
    uint32_t apps = u32(f.p + 16), index = u32(f.p + 20), count = u32(f.p + 24), table = u32(f.p + 28); size_t base = 44 + (size_t)index + table;
    if (base > f.n) return false;
    std::vector<const char*> names; if (!strings(f.p + 44 + index, f.p + base, count, names)) return false;
    Bytes p = f.p + 44, end = p + index;
    for (uint32_t i = 0; i < apps && end - p >= 80; i++) {
        uint32_t id = u32(p), off = u32(p + 4), size = u32(p + 8), extra = u32(p + 62);
        if (extra > 100000 || (size_t)(end - p) < 80 + (size_t)extra * 4) break;
        for (size_t k = 0; k < ids.size(); k++) if (ids[k] == id) for (size_t from : {base + off, (size_t)off}) { // counted from the start of the data
            if (from + 21 > f.n || size < 21 || from + size > f.n || f.p[from + 20] != 0) continue;
            Strs t = parse(f.p + from + 20, f.p + from + size, &names); if (!t.empty()) { out[k] = t; break; }
        }
        p += 66 + extra * 4 + 13; Bytes q = (Bytes)memchr(p, 0, end - p); if (!q) break;
        p = q + 1;
    }
    return true;
}

static bool fromOne(const Str& path, const std::vector<uint32_t>& ids, std::vector<Strs>& out) {
    Mapped f(path); if (f.n < 16) return false;
    uint32_t v = u32(f.p); if (v < 0x07564427 || v > 0x07564429) return false;
    std::vector<const char*> names; bool table = v == 0x07564429; Bytes p = f.p + 8, end = f.p + f.n;
    if (table) { uint64_t at = u64(p); p += 8; if (at + 4 > f.n) return false; end = f.p + at; if (!strings(end + 4, f.p + f.n, u32(end), names)) return false; }
    size_t head = v >= 0x07564428 ? 60 : 40;
    while (end - p >= 8 && u32(p)) {
        uint32_t id = u32(p), size = u32(p + 4); p += 8; if ((size_t)(end - p) < size) break;
        for (size_t k = 0; k < ids.size(); k++) if (ids[k] == id && size > head) out[k] = parse(p + head, p + size, table ? &names : nullptr);
        p += size;
    }
    return true;
}

Str steamNotes;
std::vector<Strs> steamTags(const Str& steam, const std::vector<uint32_t>& ids) {
    std::vector<Strs> out(ids.size()); Str dir = steam + L"\\appcache\\appinfo"; int read = 0, tried = 0; bool one = false;
    if (isDir(dir)) {
        std::vector<bool> done(256);
        for (uint32_t id : ids) { int s = steamShard(id); if (done[s]) continue; done[s] = true; wchar_t n[40]; swprintf(n, 40, L"\\appinfo_%02x.vdf", s); tried++; read += fromShard(dir + n, ids, out); }
    }
    // What the folder didn't have may still be in the one file that older versions of Steam keep.
    std::vector<uint32_t> left; std::vector<size_t> at; for (size_t k = 0; k < ids.size(); k++) if (out[k].empty()) { left.push_back(ids[k]); at.push_back(k); }
    if (!left.empty()) { std::vector<Strs> more(left.size()); one = fromOne(steam + L"\\appcache\\appinfo.vdf", left, more); for (size_t k = 0; k < at.size(); k++) out[at[k]] = more[k]; }
    int have = 0; for (auto& o : out) have += !o.empty();
    steamNotes = L"folder of 256: " + (tried ? num(read) + L" of " + num(tried) + L" files read" : Str(L"not there")) + L"; one file: " + (left.empty() ? L"not needed" : one ? L"read" : isFile(steam + L"\\appcache\\appinfo.vdf") ? L"there, not readable" : L"not there") + L"; " + num(have) + L" of " + num((long long)ids.size()) + L" games have kinds";
    return out;
}
