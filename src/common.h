// Stowaway: boxes for the desktop. Plain Windows calls only, no outside code.
#pragma once
#ifndef UNICODE
#define UNICODE
#endif
#ifndef _UNICODE
#define _UNICODE
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef _WIN32_WINNT
#define _WIN32_WINNT 0x0A00
#endif
#include <windows.h>
#include <windowsx.h>
#include <shellapi.h>
#include <shlobj.h>
#include <shlwapi.h>
#include <stdint.h>
#include <string>
#include <vector>
#include <functional>

#include "version.h"

typedef std::wstring Str;
typedef std::vector<Str> Strs;

// ---- text (text.cpp)
Str lower(Str s);
bool same(const Str& a, const Str& b);              // ignoring case
bool has(const Str& hay, const wchar_t* needle);    // hay is lower case already
bool starts(const Str& s, const wchar_t* head);     // ignoring case
bool ends(const Str& s, const wchar_t* tail);       // ignoring case
Strs split(const Str& s, wchar_t c);
Str trim(const Str& s);
Str baseName(const Str& path);
Str dirName(const Str& path);
bool inside(const Str& path, const Str& dir);       // path is somewhere under dir
Str escape(const Str& s);                           // for one tab-separated field
Str unescape(const Str& s);
std::string utf8(const Str& s);
Str wide(const std::string& s);
Str num(long long n);
Str env(const wchar_t* name);
bool readFile(const Str& path, std::string& out, size_t most = 4 << 20);
bool isFile(const Str& path);
bool isDir(const Str& path);
bool isGone(const Str& path);                       // certainly not there: its drive is, the file isn't
int today();                                        // days, for "last seen"
int fits(const Str& name, const Str& typed);        // how well a name fits what was typed: 0 best, -1 not at all
Str regText(HKEY root, const wchar_t* key, const wchar_t* name);
DWORD regNum(HKEY root, const wchar_t* key, const wchar_t* name, DWORD otherwise);
void eachRegKey(HKEY root, const wchar_t* path, REGSAM view, const std::function<void(const Str&, HKEY)>& fn);
Str regText(HKEY k, const wchar_t* name);

// ---- what is kept (model.cpp)
// An item is one icon. Its kind says where the real thing is:
//   D  a file in the user's desktop folder     P  a file in the shared desktop folder
//   S  one of Windows' own (Recycle Bin)       L  a link to something elsewhere
//   G  an installed game, by its shop's number
struct Item {
    wchar_t kind = 'D';
    Str id;            // D, P: file name. S, L: what Windows calls it. G: "steam:730"
    Str name;          // L, G: the label
    Str run, icon;     // G: what starts it, and where its picture is
    bool hand = false; // the user put it where it is, so nothing moves it by itself
    int seen = 0;      // the day it was last there; one that is gone stays remembered for a while
    int used = 0;      // how often it was opened from a box
    long long last = 0; // a game: when it was last played, in seconds since 1970; 0 when nobody knows

    bool here = true, folder = false, dead = false, sorted = false;
    Str shop;          // for a game: steam, epic, gog, xbox, other
    Str dir;           // for a game: its folder
    Str key, play;     // what a shortcut stands for, like "steam:730", and what runs when it is played: a folder or a program; nothing for a launcher
    int rank = 0;      // 1 was played last, 2 the one before; 0 never, as far as anyone knows
    Strs tags;         // for a Steam game: what kind it is
    int askedPx = 0, w = 0, h = 0;
    std::vector<uint32_t> px;
    bool sel = false;
};

struct Box {
    int id = 0;
    wchar_t kind = 'N';     // N ordinary, R the one that holds whatever is in no other box, F shows a folder, O one loose icon
    Str role;               // games, steam, epic, gog, xbox, other, programs, folders or nothing
    Str title;
    int color = 0;
    bool rolled = false, keep = false, byUse = false, recent = false; // byUse: what is opened most comes first; recent: the top row holds the games played last
    Str mon;                // the screen it lives on
    double x = 0, y = 0, w = 340, h = 260; // from that screen's top left, in units of 1/96 inch
    Str path;               // F: the folder
    int tab = 0;            // boxes with the same number here share one place, as tabs
    bool front = true;      // the tab that shows
    std::vector<Item> items;

    HWND wnd = nullptr;
    RECT rc = {};           // where it is now, in pixels
    int dpi = 96;
    int scroll = 0, hot = -1, hotPart = 0, focus = -1;
    bool open = false, over = false, away = false; // away: its screen isn't there
    Str ask;
};

enum { KEY_FIRST = (MOD_CONTROL | MOD_ALT) << 8 | 'B' };
Str keyName(int key);       // "Ctrl + Alt + B"
bool keyFits(int key);      // enough of a combination not to get in the way of typing
struct Rule {               // the user's own: what goes in which box; the first that fits wins
    wchar_t kind;           // N the name contains, E the file type is, F it's a folder
    Str text;               // several with commas in between
    int box;
};
struct Layout {
    int icon = 48, see = 62;
    bool split = false, games = true, lock = false, single = false, sort = true, join = false, welcomed = false, mended = false; // mended: put right what 0.1.0 left in the wrong box
    int key = KEY_FIRST;    // what brings the boxes up over the windows: MOD_ bits times 256, plus the key; 0 for none
    std::vector<Box*> boxes;
    Strs gone;              // games the user took out
    std::vector<Rule> rules;
    int last = 0;           // the highest number a box ever had since the start, so none is used twice
    int copied = 0;         // the day the last daily copy was made
    bool news = true;       // ask once a day whether there is a newer version
    int newsAt = 0;         // when it last did, in hours since 1970
    Str newest;             // what the answer was
    ~Layout() { clear(); }
    void clear() { for (auto b : boxes) delete b; boxes.clear(); gone.clear(); rules.clear(); }
    Box* add(wchar_t kind, const Str& title, const Str& role = L"");
    Box* rest();
    Box* byRole(const Str& role);
    Box* byId(int id);
    void remove(Box* b);    // its icons go to the box for everything else
};
std::vector<Box*> tabsOf(const Layout& l, const Box& b); // the boxes that share its place, itself too, in order
void joinBox(Layout& l, Box& b, Box& to);   // becomes a tab in the other one's place
void splitBox(Layout& l, Box& b);           // a box of its own again; the caller finds it a spot
void showTab(Layout& l, Box& b);
void tidy(Layout& l);       // after boxes came or went: tabs and rules that no longer mean anything
bool ruleFits(const Rule& r, const Item& i, bool folder);
struct Moves { Strs names, from; int byHand = 0; }; // byHand: fit too, but the user put them where they are
Moves wouldMove(const Layout& l, const Rule& r); // what a rule would do if it came after the ones there are
Str writeLayout(const Layout& l);
bool readLayout(const Str& text, Layout& l);
Str lookOf(const Layout& l);  // all that the user arranged, without counts and dates: the same for two layouts that look the same
void goBack(Layout& now, Layout& then); // the boxes and icons as they were then; what came since isn't lost, and then gets what there was
bool saveText(const Str& path, const Str& text);    // never leaves a half-written file

struct Mon { Str id; RECT work; int dpi; bool primary; };
int monOf(const std::vector<Mon>& ms, const Str& id); // -1 if it isn't there
RECT placeBox(const Box& b, const Mon& m, double h);
void placeAll(Layout& l, const std::vector<Mon>& ms, double titleH); // fills rc and dpi, changes nothing that is saved
void keepPlace(Box& b, const RECT& rc, const Mon& m, bool size);
void snapMove(RECT& r, const RECT& work, const std::vector<RECT>& others, int reach);
void snapSize(RECT& r, int edges, const RECT& work, const std::vector<RECT>& others, int reach, int minW, int minH);
RECT freeSpot(const std::vector<RECT>& taken, const RECT& work, int w, int h, int gap);
enum { EL = 1, ET = 2, ER = 4, EB = 8 };

struct DoubleClick {        // two presses close together in time and place
    DWORD at = 0; POINT p = {}; bool one = false, guess = false;
    void front(DWORD t, POINT q);   // the desktop came to the front, most likely by a click that wasn't seen itself
    bool press(DWORD t, POINT q, DWORD within, int dx, int dy);
};

// What a look at the desktop and the shops found.
struct Found { Str key, shop, name, run, icon, dir; Strs tags; Strs also; long long last = 0, size = 0; }; // also: other ways a shortcut can name it, in lower case
struct Sorted { Str kind; Str key; bool dead = false; Str shop; Str play; }; // kind: game, program, folder, file
// Puts new icons where they belong and takes away games that are no longer installed.
void sortDesktop(Layout& l, const std::vector<std::pair<Str, Sorted>>& desk, const std::vector<Found>& games, bool looked, int day);
void splitGames(Layout& l, bool split, int day);
bool tagBox(Layout& l, const Str& tag, bool on, int from = 0); // a box for one kind of game, like co-op; from: the box whose menu it was picked in
// A box can be for games of two kinds at once: its role is then "tag:Co-op|Action".
Str kindName(const Str& tag);   // "Co-op + Action"
bool kindFits(const Str& tag, const Strs& tags);
Moves wouldTake(const Layout& l, const Str& tag); // what such a box would get now, and from where
bool sortByUse(Box& b);     // true when something moved
bool rankPlayed(Box& b);    // true when the order of what was played last changed
std::vector<int> orderOf(const Box& b, int cols); // the items that are there, as they show in a box this many icons wide
int topRow(const Box& b, int cols); // how many of them stand there because they were played last
struct Played { Str exe, key; long long at; }; // a program that ran as a game, or a game by its shop's number
bool notePlayed(Layout& l, const std::vector<Played>& v); // true when one of them is in a box and wasn't known yet
extern const wchar_t* const shopNames[5][2];

// ---- games (games.cpp)
Strs steamValues(const std::string& text, const char* key);
Strs steamLibraries();
Str epicFolder();
Strs xboxFolders();
std::vector<Found> findGames(const Strs& startMenu, const std::vector<Found>& known);
Sorted sortOf(const Str& path, const Str& target, const Str& args, bool folder, const std::vector<Found>& games, const Strs& played, const Str& icon = L"");
Str plain(const Str& s); // only its letters and digits, in lower case
// What the last findGames could be sure of. Nothing is called gone on a guess.
struct Seen { bool steam = false, epic = false; Strs steamIds, steamPrograms; std::string epicLists; Strs notes; };
extern Seen seen;
extern Str steamNotes;                              // how Steam's notes on the games were read, for the report
Strs playedGames();
std::vector<Played> playedTimes();                  // when Windows last saw them run
void steamPlayed(const std::string& text, std::vector<std::pair<Str, long long>>& out); // from Steam's own notes for one account
long long nowSeconds();
Str agoText(long long at, long long now);             // "yesterday", "12 days ago"
std::vector<Strs> steamTags(const Str& steam, const std::vector<uint32_t>& ids); // (steamtags.cpp)
int steamShard(uint32_t id);
const std::vector<Str>& featureNames();

// ---- the other process (helper.cpp)
// Anything that lets other companies' code in (icons, right-click menus, opening things) happens in
// a short-lived second copy of the program, so it can't slow down, bloat or crash the boxes.
enum JobKind { JobIcons = 1, JobScan, JobMenu, JobOpen, JobRename, JobPick, JobUpdate, JobSpace, JobNews };
enum { WM_JOB = WM_APP + 1, WM_TRAY, WM_AGAIN, WM_STOP, WM_DUMP, WM_LATER, WM_PICTURE };
enum { AskRename = 1, AskTakeOut, AskLoose, AskOpened, AskMoveTo = 100 };
struct Slot { int px, w, h; LONG state; DWORD off; };
struct Job {
    DWORD magic, kind, size, id;
    HWND main; int x, y; DWORD flags;
    DWORD inOff, inLen, outOff, outMax, outLen, slots, slotOff;
};
int helperMain(const wchar_t* arg);
int guardMain(const wchar_t* arg);
void spaceWindow(POINT at, std::function<std::vector<Found>()> games); // (space.cpp)

// ---- newer versions (update.cpp)
struct Release { Str version, notes, url; std::string sha; };
bool readRelease(const std::string& json, Release& r);
bool newer(const Str& a, const Str& b);
std::string sha256(const std::string& data);
void checkForUpdate(HWND w);
Str newsText();             // "ok", and the newest version if there is one that can be had; nothing when GitHub couldn't be asked

// ---- getting in and out (setup.cpp)
Str homeDir();              // where the layout is kept
Str installedExe();
Str selfExe();
bool startsWithWindows();
void startWithWindows(bool on);
bool install(bool startup);
int removeMain(const wchar_t* arg);
void beginRemove();
void darkMenus();
void showDesktopIcons(bool on);
struct Desk { HWND top, view, list; DWORD pid, tid; };
Desk findDesk();
