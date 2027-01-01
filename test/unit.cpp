// Checks the parts that need no screen. Run: unit.exe  (prints what failed, exit code 1 if anything did)
#include "../src/common.h"
#include <stdio.h>
#include <algorithm>
static int bad, total, line_;
#define CHECK(x) do { total++; line_ = __LINE__; if (!(x)) { bad++; printf("FAILED line %d: %s\n", __LINE__, #x); } } while (0)
static Sorted S(const wchar_t* kind, const wchar_t* key = L"", bool dead = false, const wchar_t* shop = L"") { Sorted s; s.kind = kind; s.key = key; s.dead = dead; s.shop = shop; return s; }
static Str where(Layout& l, const Str& id) { for (auto b : l.boxes) for (auto& i : b->items) if (i.id == id && i.here) return b->title; return L"-"; }
static int count(Layout& l, const Str& id) { int n = 0; for (auto b : l.boxes) for (auto& i : b->items) n += i.id == id && i.here; return n; }
static Item* item(Layout& l, const Str& id) { for (auto b : l.boxes) for (auto& i : b->items) if (i.id == id) return &i; return nullptr; }
static void put(const Str& path, const std::string& text) { HANDLE f = CreateFileW(path.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, 0, nullptr); DWORD n; WriteFile(f, text.data(), (DWORD)text.size(), &n, nullptr); CloseHandle(f); }

static LONG WINAPI fell(EXCEPTION_POINTERS* e) { printf("FAILED  it crashed, code %08lx, after the check in line %d\n", e->ExceptionRecord->ExceptionCode, line_); return EXCEPTION_EXECUTE_HANDLER; }

// Steam's notes as Steam itself writes them, for made-up games. kind: 40, 41 (one file) or 42 (a folder of 256).
struct Game { uint32_t id; std::vector<int> cats, tags; };
static std::string le(uint32_t v) { return std::string((char*)&v, 4); }
static void makeNotes(const Str& steam, int kind, const std::vector<Game>& games) {
    Str cache = steam + L"\\appcache"; CreateDirectoryW(steam.c_str(), nullptr); CreateDirectoryW(cache.c_str(), nullptr);
    auto body = [&](const Game& g, std::vector<std::string>& names) {
        auto name = [&](const std::string& n) { if (kind == 40) return n + '\0'; size_t i = std::find(names.begin(), names.end(), n) - names.begin(); if (i == names.size()) names.push_back(n); return le((uint32_t)i); };
        std::string o = '\0' + name("appinfo") + '\2' + name("appid") + le(g.id) + '\0' + name("common") + '\1' + name("name") + "Some \xE2\x84\xA2 game" + '\0' + '\7' + name("big") + le(1) + le(2) + '\0' + name("category");
        for (int c : g.cats) o += '\2' + name("category_" + std::to_string(c)) + le(1);
        o += '\2' + name("category_20") + le(0); o += '\x08'; o += '\0' + name("store_tags"); int n = 0; for (int t : g.tags) o += '\2' + name(std::to_string(n++)) + le(t);
        return o + "\x08\x08" + '\0' + name("extended") + '\0' + name("category") + '\2' + name("category_9") + le(1) + "\x08\x08" + "\x08\x08";
    };
    if (kind == 42) {
        Str dir = cache + L"\\appinfo"; CreateDirectoryW(dir.c_str(), nullptr);
        for (int s = 0; s < 256; s++) {
            std::string index, data; std::vector<std::string> names = {"unused"}; uint32_t n = 0;
            for (auto& g : games) if (steamShard(g.id) == s) { std::string b = std::string(20, 'h') + body(g, names); std::string e = le(g.id) + le((uint32_t)data.size()) + le((uint32_t)b.size()) + le(5) + le(6) + le(7) + le(8) + le(9) + '\0' + std::string(20, 's') + le(1) + le(0) + '\0' + le(n % 3) + std::string(n % 3 * 4, 'x') + std::string(12, '\0') + '\0' + "US" + '\0'; index += e; data += b; n++; }
            std::string table; for (auto& x : names) table += x + '\0';
            wchar_t f[40]; swprintf(f, 40, L"\\appinfo_%02x.vdf", s); put(dir + f, le(0x0756442A) + le(1) + le(s) + le(256) + le(n) + le((uint32_t)index.size()) + le((uint32_t)names.size()) + le((uint32_t)table.size()) + le((uint32_t)data.size()) + le(0) + le(0) + index + table + data);
        }
    } else {
        std::string all; std::vector<std::string> names = {"unused"};
        for (auto& g : games) { std::string b = std::string(60, 'h') + body(g, names); all += le(g.id) + le((uint32_t)b.size()) + b; }
        all += le(0); std::string head = le(kind == 41 ? 0x07564429 : 0x07564428) + le(1);
        if (kind == 41) { head += le((uint32_t)(16 + all.size())) + le(0); all += le((uint32_t)names.size()); for (auto& x : names) all += x + '\0'; }
        put(cache + L"\\appinfo.vdf", head + all);
    }
}
static bool holds(const Strs& v, const wchar_t* s) { return std::find(v.begin(), v.end(), s) != v.end(); }

int wmain(int argc, wchar_t** argv) {
    setvbuf(stdout, nullptr, _IONBF, 0); SetUnhandledExceptionFilter(fell); SetErrorMode(SEM_NOGPFAULTERRORBOX);
    std::vector<Game> notes = {{500, {2, 1, 9, 38}, {1685, 19, 3843}}, {510, {2}, {21, 4182}}, {520, {2, 9, 39}, {87918, 3841}}, {530, {1, 36, 49}, {699}}, {540, {2}, {9, 1676}}, {550, {2, 38}, {19}}};
    if (argc > 2) { makeNotes(argv[2], 42, notes); return 0; }
    // text
    CHECK(unescape(escape(L"a\tb\\n\r\nc")) == L"a\tb\\n\r\nc"); CHECK(inside(L"C:/Games/Foo/x.exe", L"c:\\games\\foo\\")); CHECK(!inside(L"C:\\Games\\Foobar\\x", L"C:\\Games\\Foo")); CHECK(baseName(L"C:\\a\\b\\") == L"b");
    CHECK(wide(utf8(L"P\x00F6k\x00E9mon \x65E5\x672C")) == L"P\x00F6k\x00E9mon \x65E5\x672C"); CHECK(same(L"\x00C9T\x00C9", L"\x00E9t\x00E9"));

    // keeping the layout
    { Layout l; Box* g = l.add('N', L"Ga\tmes", L"games"); g->x = 12.33; g->mon = L"\\\\?\\DISPLAY#X"; g->color = 3; g->rolled = true; Item i; i.kind = 'G'; i.id = L"steam:1"; i.name = L"A\\B"; i.run = L"steam://rungameid/1"; i.hand = true; i.shop = L"steam"; g->items.push_back(i);
      l.rest(); l.icon = 64; l.gone.push_back(L"steam:9"); Layout m; Str t = writeLayout(l); CHECK(readLayout(t, m)); CHECK(writeLayout(m) == t); CHECK(m.boxes.size() == 2 && m.boxes[0]->title == L"Ga\tmes" && m.boxes[0]->items[0].hand && m.icon == 64);
      Layout c; CHECK(!readLayout(t.substr(0, t.size() / 2), c)); CHECK(!readLayout(L"", c)); CHECK(!readLayout(L"rubbish\r\n", c));
      Layout d; readLayout(L"stowaway\t1\nbox\t1\tR\t\t0\t0\t0\tnan\t1e99\t-5\tx\t\tA\t\nitem\tD\t0\t0\ta.txt\t\t\t\t\nitem\tD\t0\t0\tA.TXT\t\t\t\t\nbox\t1\tR\t\t0\t0\t0\t0\t0\t9\t9\t\tB\t\nend\n", d);
      CHECK(d.boxes.size() == 2 && d.boxes[1]->kind == 'N' && d.boxes[0]->id != d.boxes[1]->id && d.boxes[0]->items.size() == 1); CHECK(d.boxes[0]->x >= -20000 && d.boxes[0]->x <= 20000 && d.boxes[0]->w >= 60); }

    // screens: his three, mixed sizes and scales
    std::vector<Mon> three = {{L"A", {0, 0, 2560, 1392}, 120, true}, {L"B", {2560, -300, 6400, 1788}, 144, false}, {L"C", {-3440, 0, 0, 1392}, 96, false}};
    { Layout l; Box* a = l.add('N', L"a"); keepPlace(*a, {2600, -200, 3100, 300}, three[1], true); Box* b = l.add('N', L"b"); keepPlace(*b, {40, 40, 440, 340}, three[0], true); Box* c = l.add('N', L"c"); keepPlace(*c, {-3400, 20, -3000, 320}, three[2], true);
      Str before = writeLayout(l); placeAll(l, three, 30); RECT r = {2600, -200, 3100, 300}; CHECK(EqualRect(&a->rc, &r)); r = {-3400, 20, -3000, 320}; CHECK(EqualRect(&c->rc, &r));
      std::vector<Mon> one = {three[0]}; placeAll(l, one, 30); // two screens go dark
      CHECK(a->away && c->away && !b->away); for (auto x : l.boxes) { CHECK(x->rc.left >= 0 && x->rc.right <= 2560 && x->rc.top >= 0 && x->rc.bottom <= 1392); for (auto y : l.boxes) if (x != y) { RECT k; CHECK(!IntersectRect(&k, &x->rc, &y->rc)); } }
      std::vector<Mon> tiny = {{L"A", {0, 0, 1024, 728}, 96, true}}; placeAll(l, tiny, 30); for (auto x : l.boxes) CHECK(x->rc.right <= 1024 && x->rc.bottom <= 728); // a game changes the resolution
      CHECK(writeLayout(l) == before); placeAll(l, three, 30); r = {2600, -200, 3100, 300}; CHECK(EqualRect(&a->rc, &r)); }
    { RECT work = {0, 0, 1000, 1000}; std::vector<RECT> t; for (int i = 0; i < 9; i++) { RECT r = freeSpot(t, work, 300, 200, 10); for (auto& o : t) { RECT k; CHECK(!IntersectRect(&k, &o, &r)); } t.push_back(r); }
      for (int i = 0; i < 9; i++) { RECT r = freeSpot(t, work, 300, 200, 10); CHECK(r.left >= 0 && r.right <= 1000 && r.bottom <= 1000); t.push_back(r); }
      RECT r = {2, 300, 202, 500}; snapMove(r, work, {}, 8); CHECK(r.left == 0 && r.right == 200); r = {212, 303, 412, 503}; snapMove(r, work, {{0, 300, 200, 500}}, 8); CHECK(r.left == 208 && r.top == 300);
      r = {208, 300, 395, 500}; snapSize(r, ER, work, {{0, 0, 400, 290}}, 8, 100, 100); CHECK(r.right == 400); r = {208, 300, 210, 500}; snapSize(r, ER, work, {}, 8, 100, 100); CHECK(r.right == 308); }
    { DoubleClick d; CHECK(!d.press(1000, {5, 5}, 500, 4, 4)); CHECK(d.press(1200, {6, 5}, 500, 4, 4)); CHECK(!d.press(1300, {6, 5}, 500, 4, 4)); CHECK(!d.press(2000, {6, 5}, 500, 4, 4)); CHECK(!d.press(2100, {60, 5}, 500, 4, 4)); }
    { DoubleClick d; d.front(1000, {5, 5}); CHECK(d.press(1150, {5, 5}, 500, 4, 4)); d = {}; d.front(1000, {5, 5}); CHECK(!d.press(990, {5, 5}, 500, 4, 4)); CHECK(d.press(1150, {5, 5}, 500, 4, 4)); d = {}; CHECK(!d.press(990, {5, 5}, 500, 4, 4)); d.front(1040, {5, 5}); CHECK(d.press(1100, {5, 5}, 500, 4, 4)); d = {}; d.front(1000, {5, 5}); CHECK(!d.press(1900, {5, 5}, 500, 4, 4)); }

    // sorting
    std::vector<Found> games = {{L"steam:1", L"steam", L"Zed", L"steam://rungameid/1", L"", L"C:\\S\\Zed", {}}, {L"steam:2", L"steam", L"Alpha", L"steam://rungameid/2", L"", L"C:\\S\\Alpha", {}}, {L"epic:x", L"epic", L"Ep", L"com.epicgames.launcher://apps/x", L"", L"C:\\E\\Ep", {}}};
    typedef std::vector<std::pair<Str, Sorted>> Deskt;
    Deskt desk = {{L"D\tZed.url", S(L"game", L"steam:1", false, L"steam")}, {L"D\tWord.lnk", S(L"program")}, {L"D\tStuff", S(L"folder")}, {L"D\tnote.txt", S(L"file")}, {L"P\tOld.url", S(L"game", L"steam:7", true, L"steam")}};
    auto fresh = [](Layout& l) { l.add('N', L"Games", L"games"); l.add('N', L"Programs", L"programs"); l.add('N', L"Folders", L"folders"); l.rest(); };
    { Layout l; fresh(l); sortDesktop(l, desk, games, true, 100);
      CHECK(where(l, L"Zed.url") == L"Games"); CHECK(where(l, L"steam:2") == L"Games"); CHECK(where(l, L"epic:x") == L"Games"); CHECK(count(l, L"steam:1") == 0); // its shortcut is there already
      CHECK(where(l, L"Word.lnk") == L"Programs"); CHECK(where(l, L"Stuff") == L"Folders"); CHECK(where(l, L"note.txt") == L"Everything else"); CHECK(where(l, L"Old.url") == L"Everything else");
      Str same_ = writeLayout(l); sortDesktop(l, desk, games, true, 100); CHECK(writeLayout(l) == same_);
      // what is moved by hand stays
      Item i = *item(l, L"steam:2"); for (auto b : l.boxes) for (size_t n = 0; n < b->items.size(); n++) if (b->items[n].id == L"steam:2") b->items.erase(b->items.begin() + n);
      i.hand = true; Box* fav = l.add('N', L"Favourites"); fav->items.push_back(i); sortDesktop(l, desk, games, true, 101); CHECK(where(l, L"steam:2") == L"Favourites" && count(l, L"steam:2") == 1);
      // uninstalled: gone, and back in the same box when it returns
      auto fewer = games; fewer.erase(fewer.begin() + 1); sortDesktop(l, desk, fewer, true, 102); CHECK(count(l, L"steam:2") == 0); sortDesktop(l, desk, games, true, 103); CHECK(where(l, L"steam:2") == L"Favourites");
      sortDesktop(l, desk, {}, false, 104); CHECK(where(l, L"steam:2") == L"Favourites" && where(l, L"epic:x") == L"Games"); // a look that failed changes nothing
      // Steam makes a desktop shortcut for a game that was placed by hand: it takes over that place
      Deskt more = desk; more.push_back({L"D\tAlpha.url", S(L"game", L"steam:2", false, L"steam")}); sortDesktop(l, more, games, true, 105); CHECK(where(l, L"Alpha.url") == L"Favourites" && count(l, L"steam:2") == 0);
      sortDesktop(l, desk, games, true, 106); CHECK(where(l, L"steam:2") == L"Games"); // shortcut deleted, game still there
      // a file that goes away for a moment keeps its box
      Box* n = l.add('N', L"Notes"); for (auto b : l.boxes) for (size_t k = 0; k < b->items.size(); k++) if (b->items[k].id == L"note.txt") { Item t = b->items[k]; t.hand = true; b->items.erase(b->items.begin() + k); n->items.push_back(t); break; }
      Deskt less = desk; less.erase(less.begin() + 3); sortDesktop(l, less, games, true, 107); CHECK(where(l, L"note.txt") == L"-"); sortDesktop(l, desk, games, true, 108); CHECK(where(l, L"note.txt") == L"Notes");
      sortDesktop(l, less, games, true, 200); CHECK(!item(l, L"note.txt"));
      l.gone.push_back(L"epic:x"); for (auto b : l.boxes) for (size_t k = 0; k < b->items.size(); k++) if (b->items[k].id == L"epic:x") b->items.erase(b->items.begin() + k); sortDesktop(l, desk, games, true, 201); CHECK(!item(l, L"epic:x")); }
    { Layout l; fresh(l); sortDesktop(l, desk, games, true, 100); splitGames(l, true, 100); sortDesktop(l, desk, games, true, 100);
      CHECK(where(l, L"steam:2") == L"Steam" && where(l, L"Zed.url") == L"Steam" && where(l, L"epic:x") == L"Epic"); CHECK(!l.byRole(L"games")); CHECK(l.byRole(L"steam")->mon.empty());
      l.remove(l.byRole(L"epic")); CHECK(where(l, L"epic:x") == L"Everything else"); sortDesktop(l, desk, games, true, 100); CHECK(!l.byRole(L"epic")); CHECK(count(l, L"epic:x") == 1);
      splitGames(l, false, 100); sortDesktop(l, desk, games, true, 100); CHECK(where(l, L"steam:2") == L"Games" && where(l, L"epic:x") == L"Games" && !l.byRole(L"steam"));
      l.remove(l.byRole(L"programs")); sortDesktop(l, desk, games, true, 100); CHECK(where(l, L"Word.lnk") == L"Everything else"); l.games = false; sortDesktop(l, desk, games, true, 100); CHECK(!item(l, L"steam:2")); CHECK(count(l, L"Zed.url") == 1); }
    { Layout l; l.add('N', L"Games", L"games"); l.rest(); sortDesktop(l, desk, games, true, 100); CHECK(where(l, L"Word.lnk") == L"Everything else" && where(l, L"Stuff") == L"Everything else" && where(l, L"steam:2") == L"Games"); }

    // what an icon is
    seen.steam = true; seen.epic = true; seen.steamIds = {L"66", L"431960"}; seen.steamPrograms = {L"431960"}; seen.epicLists = "\"AppName\": \"there\"";
    { auto st = [&](const wchar_t* id) { return sortOf(L"x.url", Str(L"steam://rungameid/") + id, L"", false, games, {}); }; auto ep = [&](const wchar_t* app) { return sortOf(L"x.url", Str(L"com.epicgames.launcher://apps/ns%3Ait%3A") + app + L"?action=launch", L"", false, games, {}); };
      CHECK(st(L"77").dead && !st(L"66").dead && !st(L"1").dead); CHECK(st(L"431960").kind == L"program" && !st(L"431960").dead); CHECK(ep(L"gone").dead && !ep(L"there").dead && !ep(L"x").dead);
      seen.steam = seen.epic = false; CHECK(!st(L"77").dead && !ep(L"gone").dead); seen.steam = seen.epic = true; // a drive that can't be read: nothing is called gone
      CHECK(isGone(L"C:\\no such thing\\x.exe") && !isGone(L"C:\\Windows") && !isGone(L"Q:\\no such drive\\x.exe") && !isGone(L"")); }
    Strs played = {L"d:\\play\\quake.exe", L"c:\\program files\\vlc\\vlc.exe"};
    CHECK(sortOf(L"x.url", L"steam://rungameid/1", L"", false, games, played).key == L"steam:1"); CHECK(sortOf(L"x.url", L"steam://rungameid/77", L"", false, games, played).dead); CHECK(!sortOf(L"x.url", L"steam://rungameid/12345678901234567890", L"", false, games, played).dead);
    CHECK(sortOf(L"x.lnk", L"C:\\Steam\\steam.exe", L"-applaunch 2", false, games, played).key == L"steam:2"); CHECK(sortOf(L"x.url", L"com.epicgames.launcher://apps/ns%3Aitem%3Ax?action=launch&silent=true", L"", false, games, played).key == L"epic:x");
    { std::vector<Found> x = {{L"xbox:q", L"xbox", L"Q", L"shell:AppsFolder\\Q_1!Game", L"", L"C:\\XboxGames\\Q\\Content", {}}}; CHECK(sortOf(L"Q.lnk", L"C:\\XboxGames\\Q\\Content\\gamelaunchhelper.exe", L"", false, x, played).key == L"xbox:q"); CHECK(sortOf(L"Q.lnk", L"C:\\XboxGames\\Q\\Content\\CrashReport.exe", L"", false, x, played).key.empty()); }
    { // every way the Xbox app is known to make a shortcut
      std::vector<Found> x = {{L"xbox:studio.quest", L"xbox", L"Quest 2: Back Again", L"shell:AppsFolder\\Studio.Quest_abc!Game", L"", L"C:\\XboxGames\\Quest 2\\Content", {}, {L"studio.quest_abc!", L"\\windowsapps\\studio.quest_", L"9nztkmp36l8j", L"ms-xbl-6feb1234"}}, games[0]}; Str q = L"xbox:studio.quest"; const wchar_t* n = L"C:\\d\\Quest 2 Back Again.url";
      for (auto t : {L"C:\\XboxGames\\Quest 2\\Content\\gamelaunchhelper.exe", L"C:\\XboxGames\\Quest 2\\Quest.exe", L"C:\\Program Files\\WindowsApps\\Studio.Quest_1.2.0.0_x64__abc\\GameLaunchHelper.exe", L"::{4234D49B-0245-4DF3-B780-3893943456E1}\\Studio.Quest_abc!AppQuestShipping", L"msgamelaunch://shortcutLaunch/?ProductId=9NZTKMP36L8J", L"ms-xbl-6feb1234://launch"}) CHECK(sortOf(L"C:\\d\\Any name.lnk", t, L"", false, x, played).key == q);
      CHECK(sortOf(L"C:\\d\\a.lnk", L"C:\\Windows\\explorer.exe", L"shell:AppsFolder\\Studio.Quest_abc!Game", false, x, played).key == q); CHECK(sortOf(n, L"msgamelaunch://something/new?id=1", L"", false, x, played).key == q); CHECK(sortOf(n, L"brandnew://x", L"", false, x, played).key == q && sortOf(L"C:\\d\\Zed.lnk", L"", L"", false, x, played).key == L"steam:1" && sortOf(n, L"D:\\Some launcher\\quest.game", L"", false, x, played).key == q && sortOf(L"C:\\d\\Zed.lnk", L"D:\\Zed\\Zed.exe", L"", false, x, played).key.empty() && sortOf(L"C:\\d\\Zed 2.url", L"brandnew://x", L"", false, x, played).key.empty() && sortOf(L"C:\\d\\Zed.txt", L"C:\\d\\Zed.txt", L"", false, x, played).key.empty()); CHECK(sortOf(L"C:\\d\\a.url", L"brandnew://1", L"", false, x, played, L"C:\\XboxGames\\Quest 2\\Content\\logo.ico").key == q); CHECK(sortOf(n, L"msgamelaunch://x", L"", false, x, played).kind == L"game");
      CHECK(sortOf(n, L"https://www.xbox.com/games/store/quest/9NZTKMP36L8J", L"", false, x, played).key.empty()); CHECK(sortOf(n, L"D:\\Other\\Quest.exe", L"", false, x, played).key.empty()); CHECK(sortOf(L"C:\\d\\Quest 2 mods.lnk", L"D:\\Mods\\mods.exe", L"", false, x, played, L"C:\\XboxGames\\Quest 2\\Content\\logo.ico").key.empty()); CHECK(sortOf(L"C:\\d\\Another.url", L"msgamelaunch://shortcutLaunch/?ProductId=9NAAAAAAAAAA", L"", false, x, played).key.empty()); CHECK(sortOf(n, L"steam://rungameid/1", L"", false, x, played).key == L"steam:1"); } // the same game from two shops is two games
    CHECK(sortOf(L"x.lnk", L"C:\\S\\Zed\\bin\\Zed.exe", L"", false, games, played).key == L"steam:1"); CHECK(sortOf(L"x.lnk", L"D:\\Play\\Quake.exe", L"", false, games, played).kind == L"game"); CHECK(sortOf(L"x.lnk", L"C:\\Program Files\\VLC\\vlc.exe", L"", false, games, played).kind == L"program");
    CHECK(sortOf(L"V.lnk", L"C:\\Riot Games\\Riot Client\\RiotClientServices.exe", L"--launch-product=valorant", false, games, played).kind == L"game"); CHECK(sortOf(L"C:\\d\\a.txt", L"C:\\d\\a.txt", L"", false, games, played).kind == L"file"); CHECK(sortOf(L"C:\\d\\Fo", L"C:\\d\\Fo", L"", true, games, played).kind == L"folder"); CHECK(sortOf(L"x.url", L"https://example.com", L"", false, games, played).kind == L"file");
    CHECK(sortOf(L"x.lnk", L"C:\\Steam\\Steam.exe", L"", false, games, played).shop == L"steam");

    // Steam's notes, in the old and the new form, whole and damaged
    { wchar_t tmp[MAX_PATH]; GetTempPathW(MAX_PATH, tmp);
      for (int kind : {40, 41, 42}) {
        Str s = Str(tmp) + L"cubsteam" + num(kind); makeNotes(s, kind, notes); std::vector<Strs> t = steamTags(s, {520, 500, 7777, 510, 540});
        CHECK(t.size() == 5 && holds(t[0], L"Co-op") && holds(t[0], L"Split screen co-op") && holds(t[0], L"Farming Sim") && holds(t[0], L"Local Co-Op")); CHECK(holds(t[1], L"Online co-op") && holds(t[1], L"Action") && std::count(t[1].begin(), t[1].end(), L"Co-op") == 1); CHECK(t[2].empty()); CHECK(!holds(t[3], L"Co-op") && holds(t[3], L"Single-player") && !holds(t[3], L"MMO")); CHECK(holds(t[4], L"RTS") && holds(t[4], L"Strategy")); CHECK(holds(steamTags(s, {550})[0], L"Co-op")); // only noted as online co-op
        wchar_t f[40]; swprintf(f, 40, L"\\appcache\\appinfo\\appinfo_%02x.vdf", steamShard(500)); Str file = s + (kind == 42 ? f : L"\\appcache\\appinfo.vdf"); std::string whole; CHECK(readFile(file, whole));
        for (size_t cut = 0; cut < whole.size(); cut += 7) { put(file, whole.substr(0, cut)); steamTags(s, {500, 520}); } // half written: no crash
        for (size_t k = 0; k < whole.size(); k += 3) { std::string w = whole; w[k] = (char)0xFF; if (k + 1 < w.size()) w[k + 1] = (char)0x7F; put(file, w); steamTags(s, {500, 520}); }
      } }
    { std::vector<Found> g = games; g[0].tags = {L"Co-op", L"Action"}; g[1].tags = {L"Action"}; Layout l; fresh(l); sortDesktop(l, desk, g, true, 100); CHECK(tagBox(l, L"Co-op", true)); CHECK(!tagBox(l, L"Co-op", true)); sortDesktop(l, desk, g, true, 100);
      CHECK(where(l, L"Zed.url") == L"Co-op" && where(l, L"steam:2") == L"Games" && where(l, L"epic:x") == L"Games"); sortDesktop(l, desk, {}, false, 100); CHECK(where(l, L"Zed.url") == L"Co-op"); // the quick look doesn't move games
      tagBox(l, L"Action", true); sortDesktop(l, desk, g, true, 100); CHECK(where(l, L"Zed.url") == L"Co-op" && where(l, L"steam:2") == L"Action"); splitGames(l, true, 100); sortDesktop(l, desk, g, true, 100); CHECK(where(l, L"steam:2") == L"Action" && where(l, L"epic:x") == L"Epic");
      tagBox(l, L"Action", false); sortDesktop(l, desk, g, true, 100); CHECK(where(l, L"steam:2") == L"Steam"); splitGames(l, false, 100); tagBox(l, L"Co-op", false); sortDesktop(l, desk, g, true, 100); CHECK(where(l, L"Zed.url") == L"Games" && count(l, L"Zed.url") == 1); }

    // asked for by hand: what is known goes at once, also games that were put in Games by hand, but not out of other boxes
    { std::vector<Found> g = games; g[0].tags = {L"Co-op"}; g[1].tags = {L"Online co-op", L"Co-op"}; g[2].tags = {L"Co-op"}; Layout l; fresh(l); sortDesktop(l, desk, g, true, 100); for (auto& i : l.byRole(L"games")->items) i.hand = true;
      Box* fav = l.add('N', L"Favourites"); for (size_t k = 0; k < l.byRole(L"games")->items.size(); k++) if (l.byRole(L"games")->items[k].id == L"epic:x") { fav->items.push_back(l.byRole(L"games")->items[k]); l.byRole(L"games")->items.erase(l.byRole(L"games")->items.begin() + k); break; }
      CHECK(tagBox(l, L"Co-op", true)); CHECK(where(l, L"Zed.url") == L"Co-op" && where(l, L"steam:2") == L"Co-op" && where(l, L"epic:x") == L"Favourites"); sortDesktop(l, desk, g, true, 100); CHECK(where(l, L"Zed.url") == L"Co-op" && count(l, L"steam:2") == 1);
      tagBox(l, L"Co-op", false); CHECK(where(l, L"Zed.url") == L"Games"); l.add('N', L"coop games"); CHECK(tagBox(l, L"Co-op", true, l.boxes.back()->id)); CHECK(where(l, L"Zed.url") == L"coop games" && l.byRole(L"tag:Co-op")->title == L"coop games"); // the box he made himself
      tagBox(l, L"Co-op", false); tagBox(l, L"Co-op", true, fav->id); CHECK(where(l, L"epic:x") == L"Co-op"); }
    // two kinds at once: before a box for one of them, and a game put somewhere by hand stays
    { CHECK(kindFits(L"Co-op|Action", {L"action", L"x", L"Co-op"}) && !kindFits(L"Co-op|Action", {L"Co-op"}) && kindFits(L"Co-op", {L"Co-op"}) && !kindFits(L"", {}) && kindName(L"Co-op|Action") == L"Co-op + Action");
      std::vector<Found> g = games; g[0].tags = {L"Co-op", L"Action"}; g[1].tags = {L"Action", L"Co-op"}; g[2].tags = {L"Co-op"}; Layout l; fresh(l); sortDesktop(l, desk, g, true, 100); tagBox(l, L"Co-op", true); sortDesktop(l, desk, g, true, 100); CHECK(where(l, L"Zed.url") == L"Co-op" && where(l, L"steam:2") == L"Co-op" && where(l, L"epic:x") == L"Co-op");
      Moves m = wouldTake(l, L"Co-op|Action"); CHECK(m.names.size() == 2 && m.from[0] == L"Co-op" && !m.byHand); CHECK(where(l, L"steam:2") == L"Co-op"); CHECK(tagBox(l, L"Co-op|Action", true)); CHECK(where(l, L"Zed.url") == L"Co-op + Action" && where(l, L"steam:2") == L"Co-op + Action" && where(l, L"epic:x") == L"Co-op"); sortDesktop(l, desk, g, true, 101); CHECK(where(l, L"Zed.url") == L"Co-op + Action" && count(l, L"steam:2") == 1);
      tagBox(l, L"Action", true); sortDesktop(l, desk, g, true, 101); CHECK(where(l, L"steam:2") == L"Co-op + Action"); Layout r; CHECK(readLayout(writeLayout(l), r) && r.byRole(L"tag:Co-op|Action")); sortDesktop(r, desk, g, true, 101); CHECK(where(r, L"Zed.url") == L"Co-op + Action");
      tagBox(l, L"Co-op|Action", false); CHECK(where(l, L"steam:2") == L"Co-op" && count(l, L"Zed.url") == 1); item(l, L"steam:2")->hand = true; m = wouldTake(l, L"Co-op|Action"); CHECK(m.names.size() == 1 && m.byHand == 1); tagBox(l, L"Co-op|Action", true); sortDesktop(l, desk, g, true, 101); CHECK(where(l, L"steam:2") == L"Co-op" && where(l, L"Zed.url") == L"Co-op + Action");
      l.rules = {{'N', L"zed", l.byRole(L"programs")->id}}; tagBox(l, L"Co-op|Action", false); sortDesktop(l, desk, g, true, 101); CHECK(wouldTake(l, L"Co-op|Action").names.empty() && where(l, L"Zed.url") == L"Programs"); }
    // going back to an earlier layout
    { Layout l; fresh(l); for (auto b : l.boxes) b->mon = L"A"; sortDesktop(l, desk, games, true, 100); Box* fav = l.add('N', L"Favourites"); fav->mon = L"A"; fav->x = 500; auto move = [&](const wchar_t* id, Box* to) { for (auto b : l.boxes) for (size_t k = 0; k < b->items.size(); k++) if (b->items[k].id == id) { Item i = b->items[k]; i.hand = true; b->items.erase(b->items.begin() + k); to->items.push_back(i); return; } };
      move(L"steam:2", fav); Str was = writeLayout(l), look = lookOf(l); { Layout r; readLayout(was, r); CHECK(lookOf(r) == look); item(l, L"steam:2")->used = 4; CHECK(lookOf(l) == look); } // counts are no difference
      move(L"Zed.url", l.byRole(L"programs")); int favId = fav->id; l.remove(fav); l.key = VK_F9; l.byRole(L"folders")->x = 77; l.icon = 96; Item link; link.kind = 'L'; link.id = L"Q:\\far.txt"; link.hand = true; l.byRole(L"programs")->items.push_back(link); Box* late = l.add('N', L"Late"); late->mon = L"A"; Item second = link; second.id = L"Q:\\near.txt"; late->items.push_back(second);
      Deskt more = desk; more.push_back({L"D\tnew.txt", S(L"file")}); sortDesktop(l, more, games, true, 101); item(l, L"Zed.url")->used = 7; l.gone = {L"steam:9"}; Str now = writeLayout(l), nowLook = lookOf(l); CHECK(nowLook != look);
      Layout t; CHECK(readLayout(was, t)); goBack(l, t); sortDesktop(l, more, {}, false, 101); sortDesktop(l, more, games, true, 101);
      CHECK(where(l, L"steam:2") == L"Favourites" && l.byId(favId) && where(l, L"Zed.url") == L"Games" && item(l, L"Zed.url")->used == 7 && item(l, L"steam:2")->used == 4); CHECK(l.byRole(L"folders")->x != 77 && l.icon == 48 && l.key == VK_F9 && l.gone.empty());
      CHECK(where(l, L"Q:\\far.txt") == L"Programs" && where(l, L"Q:\\near.txt") == L"Everything else" && where(l, L"new.txt") == L"Everything else" && count(l, L"new.txt") == 1); bool lateGone = true; for (auto b : l.boxes) lateGone &= b->title != L"Late"; CHECK(lateGone);
      Layout u; CHECK(readLayout(now, u)); goBack(l, u); sortDesktop(l, more, games, true, 101); CHECK(lookOf(l) == nowLook && where(l, L"Zed.url") == L"Programs" && where(l, L"Q:\\near.txt") == L"Late" && l.icon == 96 && l.gone.size() == 1); // and that can be undone
      Layout x; CHECK(readLayout(was, x)); x.gone = {L"epic:x"}; for (auto b : x.boxes) for (size_t k = 0; k < b->items.size(); k++) if (b->items[k].id == L"epic:x") b->items.erase(b->items.begin() + k--); goBack(l, x); sortDesktop(l, more, games, true, 101); CHECK(!item(l, L"epic:x")); Layout e; CHECK(readLayout(L"stowaway\t1\nend\n", e)); goBack(l, e); sortDesktop(l, more, games, true, 101); CHECK(count(l, L"note.txt") == 1 && count(l, L"Q:\\far.txt") == 1); }
    { Layout l; l.rest(); l.news = false; l.newsAt = 5; l.newest = L"1.2.3"; l.copied = 9; Layout m; CHECK(readLayout(writeLayout(l), m) && !m.news && m.newsAt == 5 && m.newest == L"1.2.3" && m.copied == 9); Layout o; CHECK(readLayout(L"stowaway\t1\nnewest\t1; rm\nend\n", o) && o.news && o.newest.empty()); }
    // games that 0.1.0 left in Everything else, and a Games box made by hand
    { Layout l; Box* own = l.add('N', L"Games"); l.rest(); sortDesktop(l, desk, {}, false, 100); for (auto& i : l.rest()->items) i.hand = true; sortDesktop(l, desk, games, true, 100); CHECK(own->role == L"games" && where(l, L"Zed.url") == L"Games" && where(l, L"steam:2") == L"Games" && where(l, L"note.txt") == L"Everything else"); CHECK(l.mended); }
    // most used first
    { Layout l; fresh(l); sortDesktop(l, desk, games, true, 100); Box* g = l.byRole(L"games"); g->byUse = true; CHECK(!sortByUse(*g)); item(l, L"steam:2")->used = 3; item(l, L"Zed.url")->used = 5; CHECK(sortByUse(*g)); CHECK(g->items[0].id == L"Zed.url" && g->items[1].id == L"steam:2" && g->items[2].id == L"epic:x");
      Layout m; CHECK(readLayout(writeLayout(l), m)); CHECK(m.byRole(L"games")->byUse && item(m, L"Zed.url")->used == 5 && m.mended); Str old = writeLayout(l); Deskt more = desk; more.push_back({L"D\tAlpha.url", S(L"game", L"steam:2", false, L"steam")}); sortDesktop(l, more, games, true, 100); CHECK(where(l, L"Alpha.url") == L"Games" && item(l, L"Alpha.url")->used == 3);
      Layout o; CHECK(readLayout(L"stowaway\t1\nbox\t1\tN\tgames\t0\t0\t0\t1\t1\t340\t260\tm\tGames\t\nitem\tG\t0\t9\tsteam:1\tZed\trun\ticon\tsteam\nend\n", o)); CHECK(o.boxes[0]->items.size() == 1 && !o.boxes[0]->items[0].used && !o.boxes[0]->byUse && !o.mended); } // a layout of 0.1.0

    { long long n = nowSeconds(); CHECK(agoText(n, n) == L"today" && agoText(n + 50, n) == L"today" && agoText(n - 86400, n) == L"yesterday" && agoText(n - 5 * 86400, n) == L"5 days ago" && agoText(n - 200 * 86400, n) == L"6 months ago" && agoText(n - 1100 * 86400, n) == L"3 years ago"); }
    // the games played last, in a row of their own
    { std::vector<std::pair<Str, long long>> v; steamPlayed("\"UserLocalConfigStore\"\n{\n\"Software\"\n{\n\"Valve\"\n{\n\"Steam\"\n{\n\"LastPlayedTimesSyncTime\" \"1700000001\"\n\"apps\"\n{\n\"730\"\n{\n\"LastPlayed\" \"1700000000\"\n\"cloud\"\n{\n\"last_sync_state\" \"synchronized\"\n}\n\"Playtime\" \"5\"\n}\n\"440\"\n{\n\"LastPlayed\" \"0\"\n}\n\"570\"\n{\n\"LaunchOptions\" \"-a \\\"{x}\\\" LastPlayed\"\n\"lastplayed\" \"1600000000\"\n}\n}\n\"LastPlayed\" \"1500000000\"\n}\n}\n}\n}\n", v);
      CHECK(v.size() == 2 && v[0].first == L"730" && v[0].second == 1700000000 && v[1].first == L"570" && v[1].second == 1600000000); steamPlayed("}}\"1\"{\"LastPlayed\" \"99999999999999\"}{{\"", v); CHECK(v.size() == 2); }
    { std::vector<Found> g = games; g[0].last = 1700000000; g[2].last = 1700000500; Deskt d = desk; d[0].second.play = L"C:\\S\\Zed"; Layout l; fresh(l); sortDesktop(l, d, g, true, 100); Box* b = l.byRole(L"games"); CHECK(item(l, L"Zed.url")->last == 1700000000 && item(l, L"epic:x")->last == 1700000500 && !item(l, L"steam:2")->last);
      auto ids = [&](int cols) { Str o; for (int n : orderOf(*b, cols)) o += b->items[n].id + L" "; return o; }; Str plain_ = ids(3); CHECK(rankPlayed(*b) && !rankPlayed(*b)); CHECK(ids(3) == plain_ && topRow(*b, 3) == 0); b->recent = true; CHECK(ids(3) == L"epic:x Zed.url steam:2 " && topRow(*b, 3) == 2 && topRow(*b, 1) == 1); Str one = ids(1); CHECK(one.find(L"epic:x ") == 0 && one.size() == plain_.size());
      CHECK(!notePlayed(l, {{L"", L"steam:2", 1699999999}, {L"C:\\S\\Other\\x.exe", L"", 1800000000}}) == false); CHECK(item(l, L"steam:2")->last == 1699999999); CHECK(!notePlayed(l, {{L"", L"steam:2", 5}})); CHECK(notePlayed(l, {{L"c:\\s\\zed\\bin\\z.exe", L"", 1700000900}})); rankPlayed(*b); CHECK(ids(2) == L"Zed.url epic:x steam:2 ");
      b->byUse = true; item(l, L"steam:2")->used = 9; sortByUse(*b); CHECK(ids(2) == L"Zed.url epic:x steam:2 " && ids(1) == L"Zed.url steam:2 epic:x "); Layout m; CHECK(readLayout(writeLayout(l), m) && m.byRole(L"games")->recent && !m.byRole(L"programs")->recent && item(m, L"Zed.url")->last == 1700000900);
      sortDesktop(l, d, g, true, 101); CHECK(item(l, L"Zed.url")->last == 1700000900); Deskt more = d; more.push_back({L"D\tEp.url", S(L"game", L"epic:x", false, L"epic")}); sortDesktop(l, more, games, true, 101); CHECK(item(l, L"Ep.url")->last == 1700000500 && count(l, L"epic:x") == 0); } // and it goes along to a new shortcut
    { std::vector<Found> g = games; CHECK(sortOf(L"C:\\d\\a.lnk", L"C:\\S\\Zed\\zed.exe", L"", false, g, {}).play == L"C:\\S\\Zed"); CHECK(sortOf(L"C:\\d\\Steam.lnk", L"C:\\P\\Steam\\steam.exe", L"", false, g, {}).play.empty()); CHECK(sortOf(L"C:\\d\\b.lnk", L"D:\\Riot Games\\X\\x.exe", L"", false, g, {}).play == L"D:\\Riot Games\\X\\x.exe"); CHECK(sortOf(L"C:\\d\\c.lnk", L"C:\\W\\word.exe", L"", false, g, {}).play.empty()); }

    // Steam's notes that can't be read for once don't empty the box
    { std::vector<Found> g = games; g[0].tags = g[1].tags = {L"Co-op"}; Layout l; fresh(l); sortDesktop(l, desk, g, true, 100); tagBox(l, L"Co-op", true); sortDesktop(l, desk, games, true, 100); CHECK(where(l, L"Zed.url") == L"Co-op" && where(l, L"steam:2") == L"Co-op");
      Layout m; readLayout(writeLayout(l), m); sortDesktop(m, desk, games, true, 100); CHECK(where(m, L"Zed.url") == L"Co-op" && where(m, L"steam:2") == L"Co-op"); g[0].tags = {L"Action"}; sortDesktop(m, desk, g, true, 100); CHECK(where(m, L"Zed.url") == L"Games" && where(m, L"steam:2") == L"Co-op"); } // also right after a start, and a real change still counts
    // a game that showed twice: ours goes, the shortcut stays, in the place that was chosen for it
    { std::vector<Found> g = games; g.push_back({L"xbox:q", L"xbox", L"Quest", L"shell:AppsFolder\\Q_1!Game", L"", L"C:\\X\\Q", {}}); Deskt d = desk; d.push_back({L"D\tQuest.url", S(L"file")}); Layout l; fresh(l); Box* co = l.add('N', L"Co"); sortDesktop(l, d, g, true, 100); CHECK(count(l, L"xbox:q") == 1 && where(l, L"Quest.url") == L"Everything else"); std::string kept = utf8(writeLayout(l)); d.back().second = S(L"game", L"xbox:q", false, L"xbox");
      auto put_ = [&](Layout& m, const wchar_t* id) { Box* c = m.byId(co->id); for (auto b : m.boxes) for (size_t n = 0; n < b->items.size(); n++) if (b->items[n].id == id && b != c) { Item i = b->items[n]; i.hand = true; i.used = 3; b->items.erase(b->items.begin() + n); c->items.push_back(i); return; } };
      { Layout m; readLayout(wide(kept), m); sortDesktop(m, d, g, true, 101); sortDesktop(m, d, g, true, 101); CHECK(count(m, L"xbox:q") == 0 && count(m, L"Quest.url") == 1 && where(m, L"Quest.url") == L"Games"); }
      { Layout m; readLayout(wide(kept), m); put_(m, L"xbox:q"); sortDesktop(m, d, g, true, 101); sortDesktop(m, d, g, true, 101); CHECK(count(m, L"xbox:q") == 0 && where(m, L"Quest.url") == L"Co" && item(m, L"Quest.url")->used == 3 && item(m, L"Quest.url")->hand); }
      { Layout m; readLayout(wide(kept), m); put_(m, L"xbox:q"); put_(m, L"Quest.url"); sortDesktop(m, d, g, true, 101); sortDesktop(m, d, g, true, 101); CHECK(count(m, L"xbox:q") == 0 && count(m, L"Quest.url") == 1 && where(m, L"Quest.url") == L"Co" && item(m, L"Quest.url")->used == 6); }
      { Layout m; readLayout(wide(kept), m); for (auto b : m.boxes) for (size_t n = b->items.size(); n--;) if (b->items[n].id == L"xbox:q") b->items.erase(b->items.begin() + n); m.gone.push_back(L"xbox:q"); sortDesktop(m, d, g, true, 101); CHECK(count(m, L"xbox:q") == 0 && where(m, L"Quest.url") == L"Games"); } } // hidden meanwhile: the shortcut still shows
    // hundreds of games
    { std::vector<Found> g; Deskt d; for (int k = 0; k < 900; k++) { Str n = num(1000 + k); g.push_back({L"steam:" + n, L"steam", L"Game " + n, L"steam://rungameid/" + n, L"C:\\pics\\" + n + L".ico", L"C:\\S\\" + n, k % 3 ? Strs{L"Action"} : Strs{L"Co-op", L"Action"}}); if (k % 4 == 0) d.push_back({L"D\tGame " + n + L".url", S(L"game", (L"steam:" + n).c_str(), false, L"steam")}); }
      DWORD t = GetTickCount(); Layout l; fresh(l); sortDesktop(l, d, g, true, 100); tagBox(l, L"Co-op", true); sortDesktop(l, d, g, true, 100); Str text = writeLayout(l); Layout m; CHECK(readLayout(text, m)); sortDesktop(m, d, g, true, 101); t = GetTickCount() - t; printf("900 games: %lu ms, layout %u KB\n", t, (unsigned)(text.size() / 1024));
      CHECK(l.byRole(L"tag:Co-op")->items.size() == 300 && l.byRole(L"games")->items.size() == 600 && m.byRole(L"tag:Co-op")->items.size() == 300); CHECK(t < 3000); }

    // the key
    CHECK(keyFits(KEY_FIRST) && keyFits(VK_F9) && keyFits(MOD_ALT << 8 | VK_SPACE) && !keyFits('B') && !keyFits(MOD_SHIFT << 8 | 'B') && !keyFits(MOD_CONTROL << 8 | VK_CONTROL) && !keyFits(MOD_CONTROL << 8 | VK_LWIN) && !keyFits(MOD_CONTROL << 8)); CHECK(keyName(KEY_FIRST) == L"Ctrl + Alt + B" && keyName(MOD_SHIFT << 8 | VK_F9) == L"Shift + F9" && keyName(0) == L"off" && keyName(MOD_WIN << 8 | '1') == L"Win + 1");
    { Layout l; l.rest(); Layout m; CHECK(readLayout(writeLayout(l), m) && m.key == KEY_FIRST); l.key = MOD_ALT << 8 | VK_F2; readLayout(writeLayout(l), m); CHECK(m.key == l.key); l.key = 0; readLayout(writeLayout(l), m); CHECK(m.key == 0); readLayout(L"stowaway\t1\nopt\tkey\t66\nend\n", m); CHECK(m.key == KEY_FIRST); } // B alone would eat a letter

    // newer versions
    { Release r; const char* good = "{\"url\":\"x\",\"tag_name\":\"v0.10.1\",\"draft\":false,\"author\":{\"name\":\"n\",\"tag_name\":\"9\"},\"assets\":[{\"name\":\"Stowaway.zip\",\"digest\":\"sha256:00\",\"browser_download_url\":\"https://no\"},{\"name\":\"Stowaway.exe\",\"uploader\":{\"id\":[1,2,{\"a\":null}]},\"size\":12,\"digest\":\"sha256:AB\",\"browser_download_url\":\"https:\\/\\/github.com\\/r1dik\\/a\"}],\"body\":\"One \\u00e9\\ud83d\\ude00\\r\\n\\\"two\\\"\"}";
      CHECK(readRelease(good, r) && r.version == L"0.10.1" && r.url == L"https://github.com/r1dik/a" && r.sha == "ab" && r.notes == L"One \x00e9\xd83d\xde00\r\n\"two\"");
      std::string g = good; for (size_t cut = 0; cut < g.size(); cut++) CHECK(!readRelease(g.substr(0, cut), r)); for (const char* bad_ : {"", "[]", "nonsense", "{\"message\":\"Not Found\"}", "{\"tag_name\":\"v1; rm\"}", "{\"tag_name\":5}"}) CHECK(!readRelease(bad_, r)); CHECK(!readRelease(std::string(5000, '['), r)); CHECK(readRelease("{\"tag_name\":\"1.0\",\"body\":null,\"assets\":[]}", r) && r.url.empty());
      CHECK(newer(L"0.10.0", L"0.9.9") && newer(L"1", L"0.9") && !newer(L"0.3.0", L"0.3") && !newer(L"0.2.9", L"0.3.0")); CHECK(sha256("abc") == "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad"); }

    // type to find
    CHECK(fits(L"Star Harbor", L"star harbor") == 0 && fits(L"Star Harbor", L"st") == 1 && fits(L"Star Harbor", L"har") == 2 && fits(L"Star Harbor", L"s h") == 2 && fits(L"Star Harbor", L"arb") == 5 && fits(L"Star Harbor", L"harbor star") == 6 && fits(L"Star Harbor", L"xyz") == -1 && fits(L"Star Harbor", L" ") == -1);
    CHECK(fits(L"Marvel's Rivals\x2122", L"marvels") == 1 && fits(L"Marvel\x2019s Rivals", L"marvel's r") == 1 && fits(L"Grand Theft Auto V", L"gta") == 3 && fits(L"Grand Theft Auto V", L"gtav") == 3 && fits(L"Neon Drift: Deluxe", L"neondr") == 4 && fits(L"Neon Drift: Deluxe", L"drift deluxe") == 2 && fits(L"", L"a") == -1 && fits(L"\x9f8d\x4e4b", L"\x9f8d") == 1);

    // tabs
    { Layout l; fresh(l); Box *g = l.byRole(L"games"), *p = l.byRole(L"programs"), *f = l.byRole(L"folders"), *o = l.rest(); Mon a = {L"A", {0, 0, 1920, 1032}, 96, true}; int x = 10; for (auto b : l.boxes) { b->mon = L"A"; b->x = x; b->y = 10; b->w = 300; b->h = 200; x += 310; }
      joinBox(l, *p, *g); CHECK(p->tab && p->tab == g->tab && p->front && !g->front && p->x == 10 && tabsOf(l, *g).size() == 2 && tabsOf(l, *f).size() == 1); showTab(l, *g); CHECK(g->front && !p->front); g->x = 50; g->rolled = true; tidy(l); CHECK(p->x == 50 && p->rolled); g->rolled = false; tidy(l);
      joinBox(l, *f, *p); CHECK(tabsOf(l, *g).size() == 3 && f->front); placeAll(l, {a}, 30); CHECK(EqualRect(&g->rc, &f->rc) && EqualRect(&p->rc, &f->rc) && o->rc.left != f->rc.left);
      Layout m; CHECK(readLayout(writeLayout(l), m) && tabsOf(m, *m.byRole(L"games")).size() == 3 && m.byRole(L"folders")->front && !m.byRole(L"games")->front); joinBox(l, *f, *p); CHECK(tabsOf(l, *g).size() == 3); joinBox(l, *g, *g); CHECK(tabsOf(l, *g).size() == 3);
      std::vector<Found> t = games; t[0].tags = {L"Co-op"}; sortDesktop(l, desk, t, true, 100); tagBox(l, L"Co-op", true); Box* c = l.byRole(L"tag:Co-op"); joinBox(l, *c, *g); CHECK(tabsOf(l, *g).size() == 4); sortDesktop(l, desk, t, true, 101); CHECK(where(l, L"Zed.url") == L"Co-op" && where(l, L"steam:2") == L"Games"); tagBox(l, L"Co-op", false); tidy(l); int fronts = 0; for (auto b : tabsOf(l, *g)) fronts += b->front; CHECK(tabsOf(l, *g).size() == 3 && fronts == 1 && where(l, L"Zed.url") == L"Games");
      splitBox(l, *f); CHECK(!f->tab && f->front && f->mon.empty() && tabsOf(l, *g).size() == 2); f->mon = L"A"; splitBox(l, *p); CHECK(!p->tab && !g->tab && g->front && p->front); joinBox(l, *o, *g); l.remove(g); tidy(l); CHECK(!o->tab && o->front && o->x == 50);
      Layout old; CHECK(readLayout(L"stowaway\t1\nbox\t1\tN\tgames\t0\t0\t0\t1\t1\t340\t260\tm\tGames\t\t1\nend\n", old) && old.boxes[0]->front && !old.boxes[0]->tab && !old.join); } // nothing joins by itself on an update

    // the user's own rules
    { Layout l; fresh(l); Box* mine = l.add('N', L"Texts"); Box* mods = l.add('N', L"Mods"); Deskt d; auto put_ = [&](const wchar_t* n, const wchar_t* kind) { d.push_back({Str(L"D\t") + n, S(kind)}); }; put_(L"a.txt", L"file"); put_(L"My Mod pack.zip", L"file"); put_(L"mod notes.txt", L"file"); put_(L"Mods folder", L"folder"); put_(L"Tool.lnk", L"program"); sortDesktop(l, d, games, true, 100); CHECK(where(l, L"a.txt") == L"Everything else");
      Rule txt = {'E', L"*.TXT, .md", mine->id}, mod = {'N', L"mod", mods->id}, dir = {'F', L"", mine->id}; Moves m = wouldMove(l, txt); CHECK(m.names.size() == 2 && !m.byHand && m.from[0] == L"Everything else"); CHECK(where(l, L"a.txt") == L"Everything else"); CHECK(wouldMove(l, mod).names.size() == 3);
      l.rules = {txt}; CHECK(wouldMove(l, mod).names.size() == 2); l.rules.push_back(mod); item(l, L"a.txt")->hand = true; CHECK(wouldMove(l, {'E', L"txt", mods->id}).names.empty()); sortDesktop(l, d, games, true, 100); CHECK(where(l, L"a.txt") == L"Everything else" && where(l, L"mod notes.txt") == L"Texts" && where(l, L"My Mod pack.zip") == L"Mods" && where(l, L"Mods folder") == L"Mods" && where(l, L"Tool.lnk") == L"Programs");
      item(l, L"a.txt")->hand = false; CHECK(wouldMove(l, dir).names.empty()); put_(L"new mod.lnk", L"game"); sortDesktop(l, d, games, true, 100); CHECK(where(l, L"a.txt") == L"Texts" && where(l, L"new mod.lnk") == L"Mods"); Layout r; CHECK(readLayout(writeLayout(l), r) && r.rules.size() == 2 && r.rules[0].text == L"*.TXT, .md" && r.rules[1].box == mods->id);
      l.rules.clear(); sortDesktop(l, d, games, true, 100); CHECK(where(l, L"a.txt") == L"Everything else" && where(l, L"Mods folder") == L"Folders"); l.rules = {txt}; int id = mine->id; l.remove(mine); Box* next = l.add('N', L"Later"); CHECK(next->id != id); tidy(l); CHECK(l.rules.empty()); } // a rule without its box does nothing

    // the shops' own files, made up here
    wchar_t tmp[MAX_PATH]; GetTempPathW(MAX_PATH, tmp); Str t = Str(tmp) + L"cubunit"; CreateDirectoryW(t.c_str(), nullptr);
    put(t + L"\\a.vdf", "\"libraryfolders\"\n{\n\t\"0\"\n\t{\n\t\t\"path\"\t\t\"D:\\\\Steam Lib\"\n\t\t\"apps\"\n\t\t{\n\t\t\t\"730\"\t\t\"123\"\n\t\t}\n\t}\n\t\"1\"\n\t{\n\t\t\"path\"\t\t\"E:\\\\G\"\n\t}\n}\n");
    std::string b; CHECK(readFile(t + L"\\a.vdf", b)); Strs p = steamValues(b, "path"); CHECK(p.size() == 2 && p[0] == L"D:\\Steam Lib" && p[1] == L"E:\\G"); CHECK(steamValues("\"a\" \"x\" \"b", "a").size() == 1);
    DeleteFileW((t + L"\\a.vdf").c_str());
    CHECK(saveText(t + L"\\l.txt", L"one")); CHECK(saveText(t + L"\\l.txt", L"two")); CHECK(readFile(t + L"\\l.txt", b) && b == "two"); CHECK(!isFile(t + L"\\l.txt.new")); DeleteFileW((t + L"\\l.txt").c_str()); RemoveDirectoryW(t.c_str());

    printf("%d checks, %d failed\n", total, bad);
    return bad != 0;
}
