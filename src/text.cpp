#include "common.h"

Str lower(Str s) { if (!s.empty()) CharLowerBuffW(&s[0], (DWORD)s.size()); return s; }
bool same(const Str& a, const Str& b) { return a.size() == b.size() && CompareStringOrdinal(a.c_str(), (int)a.size(), b.c_str(), (int)b.size(), TRUE) == CSTR_EQUAL; }
bool has(const Str& hay, const wchar_t* needle) { return hay.find(needle) != Str::npos; }
bool starts(const Str& s, const wchar_t* head) { size_t n = wcslen(head); return s.size() >= n && same(s.substr(0, n), head); }
bool ends(const Str& s, const wchar_t* tail) { size_t n = wcslen(tail); return s.size() >= n && same(s.substr(s.size() - n), tail); }

Strs split(const Str& s, wchar_t c) {
    Strs out; size_t a = 0;
    for (;;) {
        size_t b = s.find(c, a);
        out.push_back(s.substr(a, b == Str::npos ? b : b - a));
        if (b == Str::npos) return out;
        a = b + 1;
    }
}
Str trim(const Str& s) {
    size_t a = s.find_first_not_of(L" \t\r\n"), b = s.find_last_not_of(L" \t\r\n");
    return a == Str::npos ? L"" : s.substr(a, b - a + 1);
}
Str baseName(const Str& path) {
    Str p = path;
    while (p.size() > 1 && (p.back() == '\\' || p.back() == '/')) p.pop_back();
    size_t i = p.find_last_of(L"\\/");
    return i == Str::npos ? p : p.substr(i + 1);
}
Str dirName(const Str& path) { size_t i = path.find_last_of(L"\\/"); return i == Str::npos ? L"" : path.substr(0, i); }
static Str flat(Str s) {
    for (auto& c : s) if (c == '/') c = '\\';
    while (!s.empty() && s.back() == '\\') s.pop_back();
    return lower(s);
}
bool inside(const Str& path, const Str& dir) {
    Str p = flat(path), d = flat(dir);
    return d.size() > 2 && p.size() > d.size() && p.compare(0, d.size(), d) == 0 && p[d.size()] == '\\';
}
Str escape(const Str& s) {
    Str o;
    for (wchar_t c : s) {
        if (c == '\\') o += L"\\\\"; else if (c == '\t') o += L"\\t"; else if (c == '\n') o += L"\\n"; else if (c == '\r') o += L"\\r"; else o += c;
    }
    return o;
}
Str unescape(const Str& s) {
    Str o;
    for (size_t i = 0; i < s.size(); i++) {
        if (s[i] != '\\' || i + 1 == s.size()) { o += s[i]; continue; }
        wchar_t c = s[++i];
        o += c == 't' ? '\t' : c == 'n' ? '\n' : c == 'r' ? '\r' : c;
    }
    return o;
}
std::string utf8(const Str& s) {
    int n = WideCharToMultiByte(CP_UTF8, 0, s.data(), (int)s.size(), nullptr, 0, nullptr, nullptr);
    std::string o(n, 0);
    if (n) WideCharToMultiByte(CP_UTF8, 0, s.data(), (int)s.size(), &o[0], n, nullptr, nullptr);
    return o;
}
Str wide(const std::string& s) {
    size_t skip = s.compare(0, 3, "\xEF\xBB\xBF") == 0 ? 3 : 0;
    int n = MultiByteToWideChar(CP_UTF8, 0, s.data() + skip, (int)(s.size() - skip), nullptr, 0);
    Str o(n, 0);
    if (n) MultiByteToWideChar(CP_UTF8, 0, s.data() + skip, (int)(s.size() - skip), &o[0], n);
    return o;
}
Str num(long long n) { return std::to_wstring(n); }
Str env(const wchar_t* name) {
    wchar_t b[2048]; DWORD n = GetEnvironmentVariableW(name, b, 2048);
    return n && n < 2048 ? Str(b, n) : L"";
}
bool readFile(const Str& path, std::string& out, size_t most) {
    HANDLE f = CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr, OPEN_EXISTING, 0, nullptr);
    if (f == INVALID_HANDLE_VALUE) return false;
    LARGE_INTEGER n; DWORD got = 0; bool ok = GetFileSizeEx(f, &n) && (size_t)n.QuadPart <= most;
    if (ok) { out.resize((size_t)n.QuadPart); ok = out.empty() || (ReadFile(f, &out[0], (DWORD)out.size(), &got, nullptr) && got == out.size()); }
    CloseHandle(f);
    return ok;
}
bool isFile(const Str& p) { DWORD a = GetFileAttributesW(p.c_str()); return a != INVALID_FILE_ATTRIBUTES && !(a & FILE_ATTRIBUTE_DIRECTORY); }
bool isDir(const Str& p) { DWORD a = GetFileAttributesW(p.c_str()); return a != INVALID_FILE_ATTRIBUTES && (a & FILE_ATTRIBUTE_DIRECTORY); }
bool isGone(const Str& p) { return p.size() > 3 && p[1] == ':' && GetFileAttributesW(p.c_str()) == INVALID_FILE_ATTRIBUTES && (GetLastError() == ERROR_FILE_NOT_FOUND || GetLastError() == ERROR_PATH_NOT_FOUND) && GetFileAttributesW(p.substr(0, 3).c_str()) != INVALID_FILE_ATTRIBUTES; }
bool keyFits(int key) {
    int k = key & 255, mods = key >> 8;
    if (k < 8 || k == VK_ESCAPE || k == VK_SHIFT || k == VK_CONTROL || k == VK_MENU || (k >= VK_LSHIFT && k <= VK_RMENU) || k == VK_LWIN || k == VK_RWIN || k == VK_CAPITAL || k == VK_NUMLOCK || k == 255 || mods & ~15) return false;
    return mods & (MOD_CONTROL | MOD_ALT | MOD_WIN) || (k >= VK_F1 && k <= VK_F24) || k == VK_PAUSE || k == VK_SCROLL;
}
Str keyName(int key) {
    if (!key) return L"off";
    Str o; int k = key & 255, mods = key >> 8;
    if (mods & MOD_WIN) o += L"Win + ";
    if (mods & MOD_CONTROL) o += L"Ctrl + ";
    if (mods & MOD_ALT) o += L"Alt + ";
    if (mods & MOD_SHIFT) o += L"Shift + ";
    if ((k >= 'A' && k <= 'Z') || (k >= '0' && k <= '9')) return o + (wchar_t)k;
    if (k >= VK_F1 && k <= VK_F24) return o + L"F" + num(k - VK_F1 + 1);
    if (k == VK_PAUSE) return o + L"Pause";
    UINT scan = MapVirtualKeyW(k, MAPVK_VK_TO_VSC); wchar_t n[40] = L"";
    bool far_ = (k >= VK_PRIOR && k <= VK_DOWN) || k == VK_INSERT || k == VK_DELETE || k == VK_DIVIDE || k == VK_SNAPSHOT || k == VK_APPS;
    return o + (GetKeyNameTextW((LONG)(scan << 16 | (far_ ? 1 << 24 : 0)), n, 40) ? Str(n) : L"key " + num(k));
}
// "marvels" finds Marvel's, "gta" finds Grand Theft Auto, "star har" finds Star Harbor.
static Str plainName(const Str& s) {
    Str o; for (wchar_t c : lower(s)) { if (c == '\'' || c == 0x2019 || c == 0x2122 || c == 0xAE || c == 0xA9) continue; if (IsCharAlphaNumericW(c)) o += c; else if (!o.empty() && o.back() != ' ') o += ' '; }
    if (!o.empty() && o.back() == ' ') o.pop_back();
    return o;
}
int fits(const Str& name, const Str& typed) {
    Str n = plainName(name), t = plainName(typed); if (t.empty() || n.empty()) return -1;
    if (n == t) return 0;
    if (n.compare(0, t.size(), t) == 0) return 1;
    Strs words = split(n, ' '), want = split(t, ' '); size_t w = 0; // each typed word begins a word of the name, in order
    for (auto& x : words) if (w < want.size() && x.compare(0, want[w].size(), want[w]) == 0) w++;
    if (w == want.size()) return 2;
    Str first, whole, one; for (auto& x : words) { first += x[0]; whole += x; } for (auto& x : want) one += x;
    if (one.size() > 1 && first.compare(0, one.size(), one) == 0) return 3;
    if (whole.compare(0, one.size(), one) == 0) return 4;
    if (n.find(t) != Str::npos || (one.size() > 2 && whole.find(one) != Str::npos)) return 5;
    for (auto& x : want) if (n.find(x) == Str::npos) return -1; // or the words in another order
    return want.size() > 1 ? 6 : -1;
}
int today() {
    FILETIME t; GetSystemTimeAsFileTime(&t);
    return (int)((((ULONGLONG)t.dwHighDateTime << 32) | t.dwLowDateTime) / 864000000000ULL);
}
Str regText(HKEY k, const wchar_t* name) {
    wchar_t b[2048]; DWORD n = sizeof b;
    if (RegGetValueW(k, nullptr, name, RRF_RT_REG_SZ | RRF_RT_REG_EXPAND_SZ | RRF_NOEXPAND, nullptr, b, &n)) return L"";
    return trim(b);
}
Str regText(HKEY root, const wchar_t* key, const wchar_t* name) {
    HKEY k; if (RegOpenKeyExW(root, key, 0, KEY_READ, &k)) return L"";
    Str s = regText(k, name); RegCloseKey(k); return s;
}
DWORD regNum(HKEY root, const wchar_t* key, const wchar_t* name, DWORD otherwise) {
    DWORD v = 0, n = sizeof v;
    return RegGetValueW(root, key, name, RRF_RT_REG_DWORD, nullptr, &v, &n) ? otherwise : v;
}
void eachRegKey(HKEY root, const wchar_t* path, REGSAM view, const std::function<void(const Str&, HKEY)>& fn) {
    HKEY k; if (RegOpenKeyExW(root, path, 0, KEY_READ | view, &k)) return;
    for (DWORD i = 0;; i++) {
        wchar_t n[256]; DWORD len = 256; HKEY c;
        LSTATUS e = RegEnumKeyExW(k, i, n, &len, nullptr, nullptr, nullptr, nullptr);
        if (e == ERROR_MORE_DATA) continue;
        if (e) break;
        if (!RegOpenKeyExW(k, n, 0, KEY_READ | view, &c)) { fn(n, c); RegCloseKey(c); }
    }
    RegCloseKey(k);
}
