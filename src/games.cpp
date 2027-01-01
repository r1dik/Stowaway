// Which games are installed, from the lists that Steam, Epic, GOG, Xbox and Windows keep.
// It reads those lists and file names. It never opens a game's program, running or not.
#include "common.h"
#include <appmodel.h>
#include <time.h>
#include <algorithm>

Strs steamValues(const std::string& t, const char* key) { // the "name" "value" pairs of Steam's text files
    Strs out; std::string last; bool haveKey = false;
    for (size_t i = 0; i < t.size(); i++) {
        if (t[i] == '{' || t[i] == '}') { haveKey = false; continue; }
        if (t[i] != '"') continue;
        std::string s;
        for (i++; i < t.size() && t[i] != '"'; i++) { if (t[i] == '\\' && i + 1 < t.size()) i++; s += t[i]; }
        if (!haveKey) { last = s; haveKey = true; }
        else { if (!_stricmp(last.c_str(), key)) out.push_back(wide(s)); haveKey = false; }
    }
    return out;
}

static Strs listDir(const Str& pattern, bool dirs) {
    Strs out; WIN32_FIND_DATAW d; HANDLE h = FindFirstFileW(pattern.c_str(), &d);
    if (h == INVALID_HANDLE_VALUE) return out;
    do {
        bool dir = d.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY; Str n = d.cFileName;
        if (dir == dirs && n != L"." && n != L"..") out.push_back(n);
    } while (FindNextFileW(h, &d) && out.size() < 5000);
    FindClose(h);
    return out;
}

static Str steamDir() {
    Str p = regText(HKEY_CURRENT_USER, L"Software\\Valve\\Steam", L"SteamPath");
    for (auto& c : p) if (c == '/') c = '\\';
    return p;
}
Strs steamLibraries() {
    Strs out; Str s = steamDir();
    if (s.empty()) return out;
    out.push_back(s);
    std::string t;
    if (readFile(s + L"\\steamapps\\libraryfolders.vdf", t) || readFile(s + L"\\config\\libraryfolders.vdf", t))
        for (auto& p : steamValues(t, "path")) {
            bool have = false; for (auto& o : out) have |= same(o, p);
            if (!have) out.push_back(p);
        }
    return out;
}
Str epicFolder() { return env(L"ProgramData") + L"\\Epic\\EpicGamesLauncher\\Data\\Manifests"; }
Strs xboxFolders() {
    Strs out;
    for (wchar_t c = 'A'; c <= 'Z'; c++) {
        Str root = Str(1, c) + L":\\";
        if (GetDriveTypeW(root.c_str()) != DRIVE_FIXED) continue;
        if (isDir(root + L"XboxGames")) out.push_back(root + L"XboxGames");
        std::string t; if (!readFile(root + L".GamingRoot", t, 4096) || t.size() < 12 || t.compare(0, 4, "RGBX")) continue; // where the Xbox app was told to put them, if somewhere else
        for (auto& n : split(Str((const wchar_t*)(t.data() + 8), (t.size() - 8) / 2), 0)) if (!trim(n).empty() && !same(n, L"XboxGames") && n.find(L"..") == Str::npos && isDir(root + n)) out.push_back(root + n);
    }
    return out;
}

long long nowSeconds() { FILETIME f; GetSystemTimeAsFileTime(&f); return (long long)((((ULONGLONG)f.dwHighDateTime << 32 | f.dwLowDateTime) - 116444736000000000ull) / 10000000); }
Str agoText(long long at, long long now) { // counted in days of the calendar
    auto day = [](long long t) { tm x = {}; __time64_t v = t; return _localtime64_s(&x, &v) ? t / 86400 : _mkgmtime64(&x) / 86400; };
    long long d = day(now) - day(at); if (d <= 0) return L"today"; if (d == 1) return L"yesterday";
    return d < 60 ? num(d) + L" days ago" : d < 730 ? num(d / 30) + L" months ago" : num(d / 365) + L" years ago";
}
static long long when(long long t) { return t > 1000000000 && t <= nowSeconds() + 86400 ? t : 0; } // anything else is no time at which a game was played

// Steam keeps a file for each account with, among much else, a block for each game: "730" { "LastPlayed" "1700000000" ... }
void steamPlayed(const std::string& t, std::vector<std::pair<Str, long long>>& out) {
    std::vector<std::string> in; std::string name; bool have = false;
    for (size_t i = 0; i < t.size(); i++) {
        if (t[i] == '{') { in.push_back(name); have = false; continue; }
        if (t[i] == '}') { if (!in.empty()) in.pop_back(); have = false; continue; }
        if (t[i] != '"') continue;
        std::string s; for (i++; i < t.size() && t[i] != '"'; i++) { if (t[i] == '\\' && i + 1 < t.size()) i++; if (s.size() < 64) s += t[i]; }
        if (!have) { name = s; have = true; continue; }
        have = false; if (in.empty() || in.back().empty() || in.back().find_first_not_of("0123456789") != std::string::npos || _stricmp(name.c_str(), "LastPlayed")) continue;
        if (long long at = when(_atoi64(s.c_str()))) out.push_back({wide(in.back()), at});
    }
}

static Str cleanName(const Str& s) {
    Str o; for (wchar_t c : s) if (c >= 32 && c != 127 && c != 0x2122 && c != 0xAE && c != 0xA9) o += c;
    return trim(o.substr(0, 80));
}

// Just enough of JSON for Epic's lists: the value of a name at the top level.
static Str jsonText(const std::string& t, const char* key) {
    int deep = 0;
    for (size_t i = 0; i < t.size(); i++) {
        if (t[i] == '{' || t[i] == '[') deep++; else if (t[i] == '}' || t[i] == ']') deep--;
        if (t[i] != '"') continue;
        std::string s;
        auto word = [&] {
            s.clear();
            for (i++; i < t.size() && t[i] != '"'; i++) {
                if (t[i] != '\\' || i + 1 >= t.size()) { s += t[i]; continue; }
                char c = t[++i];
                if (c == 'u' && i + 4 < t.size()) { s += utf8(Str(1, (wchar_t)strtol(t.substr(i + 1, 4).c_str(), nullptr, 16))); i += 4; }
                else s += c == 'n' ? '\n' : c == 't' ? '\t' : c;
            }
        };
        word();
        size_t j = t.find_first_not_of(" \t\r\n", i + 1);
        if (deep != 1 || j == std::string::npos || t[j] != ':') continue;
        bool wanted = s == key;
        j = t.find_first_not_of(" \t\r\n", j + 1);
        if (j == std::string::npos) break;
        i = j;
        if (t[j] == '"') { word(); if (wanted) return wide(s); }
        else if (t[j] == '[' && wanted) { size_t e = t.find(']', j); return wide(t.substr(j, e == std::string::npos ? e : e - j)); }
        else i--;
    }
    return L"";
}

static const wchar_t* const notTheGame[] = {L"crash", L"crs-", L"redist", L"setup", L"install", L"unins", L"update", L"patcher", L"launcher", L"helper", L"service", L"easyanticheat", L"battleye", L"subprocess", L"webview", L"prereq", L"vc_", L"dxwebsetup", L"dotnet", L"touchup", L"cleanup", L"dedicated", L"editor", L"config", L"bugsplat", L"sendrpt", L"blizzarderror", L"ffmpeg", L"python", L"7z", L"curl"};
static bool looksLikeTool(const Str& exe) {
    Str n = lower(baseName(exe));
    for (auto w : notTheGame) if (has(n, w)) return true;
    return starts(n, L"be_") || starts(n, L"beservice") || starts(n, L"eac");
}
Str plain(const Str& s) { Str o; for (wchar_t c : lower(s)) if (IsCharAlphaNumericW(c)) o += c; return o; }

static void listExes(const Str& dir, int deep, int& left, std::vector<std::pair<Str, ULONGLONG>>& out) {
    WIN32_FIND_DATAW d; HANDLE h = FindFirstFileExW((dir + L"\\*").c_str(), FindExInfoBasic, &d, FindExSearchNameMatch, nullptr, FIND_FIRST_EX_LARGE_FETCH);
    if (h == INVALID_HANDLE_VALUE) return;
    Strs subs;
    do {
        if (--left < 0) break;
        Str n = d.cFileName, l = lower(n);
        if (d.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) {
            if (n == L"." || n == L".." || (d.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT) || deep >= 4) continue;
            if (has(l, L"redist") || has(l, L"directx") || has(l, L"dotnet") || has(l, L"easyanticheat") || has(l, L"battleye") || ends(l, L"_data") || l == L"__installer" || l == L"engine" || l == L"support" || l == L"logs" || l == L"jre") continue;
            subs.push_back(n);
        } else if (ends(l, L".exe")) out.push_back({dir + L"\\" + n, ((ULONGLONG)d.nFileSizeHigh << 32) | d.nFileSizeLow});
    } while (FindNextFileW(h, &d));
    FindClose(h);
    for (auto& s : subs) if (left > 0) listExes(dir + L"\\" + s, deep + 1, left, out);
}

// The program in a game's folder that is most likely the game itself.
static Str pickExe(const Str& title, const Str& dir) {
    std::vector<std::pair<Str, ULONGLONG>> files; int left = 12000;
    listExes(dir, 0, left, files);
    Str best; double most = -10; Str t = plain(title), f = plain(baseName(dir));
    for (auto& e : files) {
        Str n = lower(baseName(e.first)); n.resize(n.size() - 4);
        double score = 1 + (double)std::min<ULONGLONG>(e.second, 400u << 20) / (400u << 20) - .05 * split(e.first, '\\').size();
        if (looksLikeTool(e.first)) score -= 2;
        else {
            if (has(n, L"-shipping")) score += 8;
            if (isDir(e.first.substr(0, e.first.size() - 4) + L"_Data")) score += 6;
            Str own = plain(n);
            for (auto& x : {t, f}) if (!own.empty() && own == x) { score += 3; break; } else if (own.size() > 3 && x.size() > 3 && (x.find(own) != Str::npos || own.find(x) != Str::npos)) { score += 1.5; break; }
        }
        if (score > most) { most = score; best = e.first; }
    }
    return best;
}

static const wchar_t* const makers[] = {L"blizzard", L"battlestate", L"riot games", L"ubisoft", L"electronic arts", L"rockstar", L"bethesda", L"jagex", L"runelite", L"grinding gear", L"square enix", L"bandai", L"capcom", L"sega", L"cd projekt", L"mojang", L"hoyoverse", L"cognosphere", L"kuro games", L"nexon", L"ncsoft", L"wargaming", L"gaijin", L"cloud imperium", L"embark", L"bungie", L"activision", L"2k games", L"warner bros", L"paradox", L"larian"};
static const wchar_t* const notGames[] = {L"launcher", L"battle.net", L"connect", L"ea app", L"social club", L"riot client", L"anti-cheat", L"anticheat", L"vanguard", L"redistributable"};

static Str attr(const std::string& tag, const char* name) {
    std::string n = std::string(" ") + name + "=\""; size_t a = tag.find(n);
    if (a == std::string::npos) return L"";
    a += n.size(); size_t b = tag.find('"', a);
    return b == std::string::npos ? L"" : wide(tag.substr(a, b - a));
}
static std::string tagOf(const std::string& t, const char* name, size_t& from) {
    std::string n = std::string("<") + name; size_t a = from;
    while ((a = t.find(n, a)) != std::string::npos && a + n.size() < t.size() && !isspace((unsigned char)t[a + n.size()])) a++;
    if (a == std::string::npos) { from = a; return ""; }
    size_t b = t.find('>', a); from = b == std::string::npos ? b : b + 1;
    std::string s = t.substr(a, b == std::string::npos ? b : b - a);
    for (auto& c : s) if (c == '\n' || c == '\r' || c == '\t') c = ' ';
    return s;
}

static bool leftOver(const Str& family, const Str& root) { // the game was uninstalled and only its folder stayed; Windows knows
#ifdef STOWAWAY_TEST
    if (ends(family, L"_abcdefgh12345")) return false; // made up for the tests
#endif
    UINT32 n = 0, letters = 0; LONG r = FindPackagesByPackageFamily(family.c_str(), PACKAGE_FILTER_HEAD, &n, nullptr, &letters, nullptr, nullptr);
    return r == ERROR_SUCCESS && !n && (root.empty() || !isDir(root)); // both have to say so
}
static Str innerOf(const std::string& t, const char* name) { // what stands between <name> and </name>
    std::string n = std::string("<") + name + ">"; size_t a = t.find(n); if (a == std::string::npos) return L"";
    a += n.size(); size_t b = t.find('<', a); return b == std::string::npos ? L"" : trim(wide(t.substr(a, b - a)));
}

// startMenu holds "path \t target" for each shortcut there. known are games from the last look, whose
// pictures needn't be searched for again.
Seen seen;
std::vector<Found> findGames(const Strs& startMenu, const std::vector<Found>& known) {
    std::vector<Found> out; seen = {}; steamNotes.clear();
    auto add = [&](Found f, const std::function<Str()>& picture) {
        f.name = cleanName(f.name);
        if (f.name.empty() || f.run.empty()) return;
        for (auto& o : out) if (o.key == f.key || (!f.dir.empty() && same(o.dir, f.dir))) return;
        for (auto& k : known) if (k.key == f.key && f.icon.empty() && isFile(k.icon)) f.icon = k.icon;
        if (f.icon.empty()) f.icon = picture();
        out.push_back(f);
    };
    auto shortcut = [&](const Str& dir, const Str& name) -> Str { // the game's own way in, if its installer left one in the Start menu
        Str byName;
        for (auto& s : startMenu) {
            Strs f = split(s, '\t'); if (f.size() < 2) continue;
            Str n = baseName(f[0]); n = n.substr(0, n.size() > 4 ? n.size() - 4 : 0);
            if (plain(n) == plain(name)) return f[0];
            if (byName.empty() && inside(f[1], dir) && !looksLikeTool(f[1])) byName = f[0];
        }
        return byName;
    };
    // Steam
    Str steam = steamDir(); std::string folders;
    seen.steam = !steam.empty() && (readFile(steam + L"\\steamapps\\libraryfolders.vdf", folders) || readFile(steam + L"\\config\\libraryfolders.vdf", folders));
    // Steam's own list of what is in which folder counts too, also for a drive that isn't there right now.
    for (size_t i = 0; i < folders.size(); i++) if (folders[i] == '"') { size_t e = folders.find('"', i + 1); if (e == std::string::npos) break; std::string w = folders.substr(i + 1, e - i - 1); if (w.size() > 1 && w.find_first_not_of("0123456789") == std::string::npos) seen.steamIds.push_back(wide(w)); i = e; }
    seen.notes.push_back(L"Steam: " + (steam.empty() ? Str(L"not found") : steam) + (seen.steam ? L"" : L" (its list of folders can't be read)"));
    for (auto& lib : steamLibraries()) {
        Str apps = lib + L"\\steamapps"; Strs files = listDir(apps + L"\\appmanifest_*.acf", false); size_t had = out.size();
        if (!isDir(apps)) { seen.steam = false; seen.notes.push_back(L"  " + lib + L": can't be read right now"); continue; }
        for (auto& n : files) {
            Str number = n.size() > 16 ? n.substr(12, n.size() - 16) : L""; seen.steamIds.push_back(number); // known to Steam, whatever else is true of it
            std::string t; if (!readFile(apps + L"\\" + n, t)) continue;
            Strs id = steamValues(t, "appid"), name = steamValues(t, "name"), dir = steamValues(t, "installdir"), size = steamValues(t, "SizeOnDisk");
            if (id.empty() || name.empty() || dir.empty() || id[0].find_first_not_of(L"0123456789") != Str::npos) continue;
            if (id[0] == L"228980" || id[0] == L"431960" || has(name[0], L"Dedicated Server") || has(name[0], L"Soundtrack") || starts(name[0], L"SteamVR") || starts(name[0], L"Proton ") || starts(name[0], L"Steam Linux Runtime")) { seen.steamPrograms.push_back(id[0]); continue; } // shared parts, and programs like Wallpaper Engine
            Str d = apps + L"\\common\\" + dir[0];
            if (!isDir(d)) continue; // still waiting to be downloaded
            Strs at = steamValues(t, "LastPlayed"); long long last = at.empty() ? 0 : when(_wtoi64(at[0].c_str()));
            add({L"steam:" + id[0], L"steam", name[0], L"steam://rungameid/" + id[0], L"", d, {}, {}, last, size.empty() ? 0 : std::max(0LL, _wtoi64(size[0].c_str()))}, [&] {
                Str key = L"SOFTWARE\\Microsoft\\Windows\\CurrentVersion\\Uninstall\\Steam App " + id[0], p = regText(HKEY_LOCAL_MACHINE, key.c_str(), L"DisplayIcon");
                if (p.size() > 2 && p[0] == '"') p = p.substr(1, p.find('"', 1) - 1);
                return isFile(p) ? p : pickExe(name[0], d);
            });
        }
        seen.notes.push_back(L"  " + lib + L": " + num((long long)files.size()) + L" installed, " + num((long long)(out.size() - had)) + L" of them games");
    }
    if (!steam.empty()) { // when they were last played, here or on another PC
        std::vector<std::pair<Str, long long>> v; int files = 0, known_ = 0;
        for (auto& a : listDir(steam + L"\\userdata\\*", true)) { std::string t; if (readFile(steam + L"\\userdata\\" + a + L"\\config\\localconfig.vdf", t, 64 << 20)) { files++; steamPlayed(t, v); } }
        for (auto& g : out) { for (auto& p : v) if (g.key.compare(6, Str::npos, p.first) == 0) g.last = std::max(g.last, p.second); known_ += g.last != 0; }
        seen.notes.push_back(L"  when they were last played: known for " + num(known_) + L" of " + num((long long)out.size()) + L", " + num(files) + L" account" + (files == 1 ? L"" : L"s") + L" read");
    }
    { // what kind of games they are
        std::vector<uint32_t> ids; for (auto& g : out) ids.push_back(wcstoul(g.key.c_str() + 6, nullptr, 10));
        std::vector<Strs> tags = steam.empty() ? std::vector<Strs>() : steamTags(steam, ids);
        for (size_t i = 0; i < tags.size(); i++) out[i].tags = tags[i];
        seen.notes.push_back(L"  Steam's notes on what kind of games they are: " + steamNotes);
    }
    // Epic
    { std::string t; if (readFile(env(L"ProgramData") + L"\\Epic\\UnrealEngineLauncher\\LauncherInstalled.dat", t)) seen.epicLists = t; }
    seen.epic = isDir(epicFolder());
    for (auto& n : listDir(epicFolder() + L"\\*.item", false)) {
        std::string t; if (!readFile(epicFolder() + L"\\" + n, t)) { seen.epic = false; continue; }
        seen.epicLists += t;
        Str name = jsonText(t, "DisplayName"), dir = jsonText(t, "InstallLocation"), exe = jsonText(t, "LaunchExecutable"), app = jsonText(t, "AppName"), space = jsonText(t, "CatalogNamespace"), item = jsonText(t, "CatalogItemId"), kinds = jsonText(t, "AppCategories");
        if (name.empty() || dir.empty() || app.empty() || (!kinds.empty() && !has(kinds, L"\"games\"")) || !isDir(dir)) continue;
        bool odd = false; for (auto& s : {app, space, item}) for (wchar_t c : s) odd |= !(IsCharAlphaNumericW(c) || c == '-' || c == '_' || c == '.');
        if (odd) continue;
        Str full = space.empty() || item.empty() ? app : space + L"%3A" + item + L"%3A" + app;
        for (auto& c : dir) if (c == '/') c = '\\';
        for (auto& c : exe) if (c == '/') c = '\\';
        add({L"epic:" + app, L"epic", name, L"com.epicgames.launcher://apps/" + full + L"?action=launch&silent=true", L"", dir, {}}, [&] { Str p = dir + L"\\" + exe; return !exe.empty() && isFile(p) ? p : pickExe(name, dir); });
    }
    // GOG
    eachRegKey(HKEY_LOCAL_MACHINE, L"SOFTWARE\\GOG.com\\Games", KEY_WOW64_32KEY, [&](const Str& id, HKEY k) {
        Str name = regText(k, L"gameName"), dir = regText(k, L"path"), exe = regText(k, L"exe");
        if (!exe.empty() && exe[0] == '"') exe = exe.substr(1, exe.find('"', 1) - 1);
        if (!regText(k, L"dependsOn").empty() || dir.empty() || !isDir(dir)) return;
        Str s = shortcut(dir, name);
        if (s.empty()) s = isFile(exe) ? exe : L"";
        add({L"gog:" + id, L"gog", name, s, L"", dir, {}}, [&] { Str p = dir + L"\\goggame-" + id + L".ico"; return isFile(p) ? p : isFile(exe) ? exe : pickExe(name, dir); });
    });
    // Xbox
    for (auto& root : xboxFolders()) { seen.notes.push_back(L"Xbox: " + root); for (auto& n : listDir(root + L"\\*", true)) {
        auto skip = [&](const wchar_t* why) { seen.notes.push_back(L"  " + n + L": " + why); };
        Str dir = root + L"\\" + n + L"\\Content"; std::string t;
        if (!readFile(dir + L"\\MicrosoftGame.config", t)) { skip(L"left out, its description can't be read"); continue; }
        size_t at = 0; Str who = attr(tagOf(t, "Identity", at), "Name"); at = 0;
        std::string looks = tagOf(t, "ShellVisuals", at); Str name = attr(looks, "DefaultDisplayName"); at = 0;
        if (name.empty() || starts(name, L"ms-resource")) name = n;
        Str app;
        for (;;) {
            std::string e = tagOf(t, "Executable", at); if (e.empty()) break;
            if (e.find("IsDevOnly=\"true\"") != std::string::npos || looksLikeTool(attr(e, "Name"))) continue;
            app = attr(e, "Id"); if (app.empty()) app = L"Game"; break;
        }
        if (who.empty()) { skip(L"left out, no name inside"); continue; }
        // Windows adds a short code for the maker to the name; its own list of apps has the whole of it.
        Str family, at_;
        eachRegKey(HKEY_CURRENT_USER, L"Software\\Classes\\Local Settings\\Software\\Microsoft\\Windows\\CurrentVersion\\AppModel\\Repository\\Packages", 0, [&](const Str& p, HKEY k) {
            if (starts(p, (who + L"_").c_str())) { size_t u = p.find_last_of('_'); family = who + p.substr(u); Str r = regText(k, L"PackageRootFolder"); if (at_.empty() || isDir(r)) at_ = r; }
        });
        if (family.empty() || leftOver(family, at_)) { skip(L"left out, Windows says it isn't installed"); continue; }
        Str run = L"shell:AppsFolder\\" + family + L"!" + (app.empty() ? L"Game" : app);
        Str pic; for (auto w : {"Square480x480Logo", "Square150x150Logo", "StoreLogo"}) { Str p = attr(looks, w); if (pic.empty() && !p.empty() && p.find(L"..") == Str::npos && isFile(dir + L"\\" + p)) pic = dir + L"\\" + p; } // Windows itself only has a small one
        Strs also = {lower(family) + L"!", L"\\windowsapps\\" + lower(who) + L"_"}; Str store = lower(innerOf(t, "StoreId")), title = lower(innerOf(t, "TitleId"));
        if (store.size() == 12) also.push_back(store);
        if (title.size() == 8) also.push_back(L"ms-xbl-" + title);
        skip((L"found, starts as " + run.substr(run.find_last_of('\\') + 1)).c_str());
        add({L"xbox:" + lower(who), L"xbox", name, run, pic, dir, {}, also}, [&] { return run; });
    } }
    // The rest put their games among Windows' installed programs.
    struct { HKEY root; REGSAM view; } at[] = {{HKEY_LOCAL_MACHINE, KEY_WOW64_64KEY}, {HKEY_LOCAL_MACHINE, KEY_WOW64_32KEY}, {HKEY_CURRENT_USER, 0}};
    for (auto& a : at) eachRegKey(a.root, L"Software\\Microsoft\\Windows\\CurrentVersion\\Uninstall", a.view, [&](const Str& id, HKEY k) {
        Str who = lower(regText(k, L"Publisher")), name = regText(k, L"DisplayName"), dir = regText(k, L"InstallLocation"), pic = regText(k, L"DisplayIcon");
        if (dir.size() > 2 && dir[0] == '"') dir = dir.substr(1, dir.find('"', 1) - 1);
        for (auto& c : dir) if (c == '/') c = '\\'; // Ubisoft and Riot write them the other way round
        while (dir.size() > 3 && dir.back() == '\\') dir.pop_back();
        bool maker = starts(who, L"ea "); for (auto m : makers) maker |= has(who, m);
        Str low = lower(name); for (auto w : notGames) if (has(low, w)) maker = false;
        if (!maker || starts(id, L"Steam App") || dir.size() < 4 || !isDir(dir)) return;
        for (auto& o : out) if (same(dir, o.dir) || inside(dir, o.dir) || inside(o.dir, dir)) return;
        Str run = shortcut(dir, name), exe;
        if (has(who, L"battlestate")) for (auto& s : startMenu) { Strs f = split(s, '\t'); if (f.size() > 1 && ends(f[1], L"\\BsgLauncher.exe")) run = f[0]; } // it only starts through its launcher
        size_t comma = pic.find_last_of(','); if (comma != Str::npos && comma > 3) pic.resize(comma);
        if (pic.size() > 2 && pic[0] == '"') pic = pic.substr(1, pic.find('"', 1) - 1);
        if (run.empty()) run = exe = pickExe(name, dir);
        if (run.empty() || looksLikeTool(run)) return;
        add({L"other:" + lower(id), L"other", name, run, L"", dir, {}}, [&] { return isFile(pic) && !looksLikeTool(pic) ? pic : !exe.empty() ? exe : pickExe(name, dir); });
    });
    return out;
}

Strs playedGames() { // programs that Windows has seen running as games
    Strs out;
    eachRegKey(HKEY_CURRENT_USER, L"System\\GameConfigStore\\Children", 0, [&](const Str&, HKEY k) { Str p = regText(k, L"MatchedExeFullPath"); if (ends(p, L".exe")) out.push_back(lower(p)); });
    return out;
}

std::vector<Played> playedTimes() {
    std::vector<Played> out;
    eachRegKey(HKEY_CURRENT_USER, L"System\\GameConfigStore\\Children", 0, [&](const Str&, HKEY k) {
        Str p = regText(k, L"MatchedExeFullPath"); ULONGLONG t = 0; DWORD n = sizeof t;
        if (!ends(p, L".exe") || RegQueryValueExW(k, L"LastAccessed", nullptr, nullptr, (BYTE*)&t, &n) || n != sizeof t || t < 116444736000000000ull) return;
        if (long long at = when((long long)((t - 116444736000000000ull) / 10000000))) out.push_back({p, L"", at});
    });
    return out;
}

static const wchar_t* const gameFolders[] = {L"\\steamapps\\common\\", L"\\xboxgames\\", L"\\gog galaxy\\games\\", L"\\gog games\\", L"\\riot games\\", L"\\battlestate games\\", L"\\ea games\\", L"\\origin games\\", L"\\ubisoft game launcher\\games\\", L"\\rockstar games\\", L"\\world of warcraft", L"\\diablo", L"\\overwatch", L"\\hearthstone", L"\\starcraft", L"\\call of duty", L"\\runelite\\", L"\\jagex launcher\\", L"\\curseforge minecraft", L"\\minecraft launcher\\"};
static const wchar_t* const launchers[] = {L"steam.exe", L"epicgameslauncher.exe", L"battle.net.exe", L"battle.net launcher.exe", L"galaxyclient.exe", L"eadesktop.exe", L"ealauncher.exe", L"ubisoftconnect.exe", L"upc.exe", L"playnite.desktopapp.exe"};
static const wchar_t* const notPlayed[] = {L"chrome.exe", L"msedge.exe", L"firefox.exe", L"brave.exe", L"opera.exe", L"vlc.exe", L"spotify.exe", L"discord.exe", L"obs64.exe", L"wallpaper64.exe", L"wallpaper32.exe", L"commandcenter.exe", L"claude.exe", L"explorer.exe", L"blender.exe", L"code.exe"};

// What an icon on the desktop is. target and args are what a shortcut points at, or an address.
static Sorted kindOf(const Str& path, const Str& target, const Str& args, bool folder, const std::vector<Found>& games, const Strs& played, const Str& icon) {
    Sorted s; Str t = lower(target), a = lower(args), exe = baseName(t);
    if (folder) { s.kind = L"folder"; return s; }
    auto game = [&](const Str& key, const Str& shop) { s.kind = L"game"; s.key = key; s.shop = shop; };
    auto listed = [&](const Str& key) { for (auto& g : games) if (g.key == key) return true; return false; };
    // Steam and Epic shortcuts name the game.
    Str steam;
    for (auto w : {L"steam://rungameid/", L"steam://run/", L"steam://launch/"}) if (starts(t, w)) steam = t.substr(wcslen(w));
    if (exe == L"steam.exe") { size_t i = a.find(L"-applaunch "); if (i != Str::npos) steam = trim(a.substr(i + 11)); }
    if (!steam.empty()) {
        size_t n = steam.find_first_not_of(L"0123456789"); steam = steam.substr(0, n);
        if (std::find(seen.steamPrograms.begin(), seen.steamPrograms.end(), steam) != seen.steamPrograms.end()) { s.kind = L"program"; return s; } // Wallpaper Engine and the like
        game(L"steam:" + steam, L"steam");
        // Gone only when every Steam folder could be read and Steam has no trace of it. Numbers this long
        // are other programs that the user added to Steam; they are in no list.
        s.dead = !listed(s.key) && steam.size() < 10 && seen.steam && std::find(seen.steamIds.begin(), seen.steamIds.end(), steam) == seen.steamIds.end();
        return s;
    }
    if (starts(t, L"com.epicgames.launcher://apps/")) {
        Str app = target.substr(30); app = app.substr(0, app.find(L'?'));
        size_t c = lower(app).rfind(L"%3a"); if (c != Str::npos) app = app.substr(c + 3);
        game(L"epic:" + app, L"epic"); s.dead = seen.epic && !app.empty() && seen.epicLists.find("\"" + utf8(app) + "\"") == std::string::npos;
        for (auto& g : games) if (same(g.key, s.key)) { s.key = g.key; s.dead = false; }
        return s;
    }
    if (t.empty() && starts(path, L"::{")) { s.kind = L"file"; return s; }
    for (auto& g : games) {
        if (!g.dir.empty() && inside(target, g.dir)) { game(looksLikeTool(target) && exe != L"gamelaunchhelper.exe" ? L"" : g.key, g.shop); return s; } // that one is how the Xbox app starts every game
        if (same(g.run, target)) { game(g.key, g.shop); return s; }
        if (g.shop == L"xbox" && has(t, lower(g.run.substr(g.run.find_last_of('\\') + 1)).c_str())) { game(g.key, g.shop); return s; }
        if (g.shop == L"other" && !g.run.empty() && same(baseName(g.run), baseName(path)) && ends(path, L".lnk")) { game(g.key, g.shop); return s; } // the same shortcut as in the Start menu
    }
    // The Xbox app has made its shortcuts in several ways: to the game's folder, to Windows' own copy of it,
    // to its entry in the list of apps, and as an address with its number in the store.
    bool web = starts(t, L"http:") || starts(t, L"https:") || starts(t, L"ms-windows-store:"), local = t.size() > 2 && t[1] == ':';
    if (!web) for (auto& g : games) {
        for (auto& w : g.also) if (has(t, w.c_str()) || has(a, w.c_str())) { game(local && looksLikeTool(target) && exe != L"gamelaunchhelper.exe" ? L"" : g.key, g.shop); return s; }
        if (g.shop == L"xbox" && inside(target, dirName(g.dir)) && !looksLikeTool(target)) { game(g.key, g.shop); return s; }
    }
    if (!web && (!local || has(t, L"\\windowsapps\\") || !ends(t, L".exe"))) for (auto& g : games) { // a launcher that isn't known here: its picture comes from the game's folder, or it has the very name of the game. A program elsewhere on the disk is another copy, and both stay
        Str n = baseName(path); n = n.substr(0, n.find_last_of('.')); bool link = ends(path, L".lnk") || ends(path, L".url");
        if ((!g.dir.empty() && inside(icon, g.dir)) || (link && !plain(n).empty() && plain(n) == plain(g.name))) { game(g.key, g.shop); return s; }
    }
    if (starts(t, L"msgamelaunch:") || starts(t, L"ms-xbl-")) { game(L"", L"xbox"); return s; }
    bool isGame = has(a, L"--launch-product=");
    for (auto w : gameFolders) isGame |= has(t, w);
    Str shop = L"other";
    for (auto w : launchers) isGame |= exe == w;
    if (exe == L"steam.exe") shop = L"steam"; else if (exe == L"epicgameslauncher.exe") shop = L"epic"; else if (exe == L"galaxyclient.exe") shop = L"gog";
    if (std::find(played.begin(), played.end(), t) != played.end()) { isGame = true; for (auto w : notPlayed) if (exe == w) isGame = false; }
    if (isGame) { game(L"", shop); s.dead = isGone(target); return s; }
    bool program = ends(t, L".exe") || ends(t, L".msc") || ends(t, L".bat") || ends(t, L".cmd") || ends(path, L".appref-ms") || has(t, L"!") || (starts(t, L"::{") && ends(path, L".lnk"));
    s.kind = program ? L"program" : L"file";
    if (program) s.dead = isGone(target);
    return s;
}
Sorted sortOf(const Str& path, const Str& target, const Str& args, bool folder, const std::vector<Found>& games, const Strs& played, const Str& icon) {
    Sorted s = kindOf(path, target, args, folder, games, played, icon); if (s.kind != L"game") return s;
    if (!s.key.empty()) { s.play = L"?"; for (auto& g : games) if (g.key == s.key && !g.dir.empty()) s.play = g.dir; return s; }
    Str exe = lower(baseName(target)); bool tool = looksLikeTool(target) || starts(target, L"shell:") || target.empty(); for (auto w : launchers) tool |= exe == w;
    if (!tool || has(lower(args), L"--launch-product=")) s.play = target; // Riot's games all start through its own program
    return s;
}
