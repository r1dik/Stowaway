// "Check for updates": asks GitHub for the newest version. Once a day only for its number, for the mark
// on the icon, unless that is switched off; the rest only when the user picks it. Runs in the short-lived
// second copy. Nothing is started that doesn't match the checksum of the release.
#include "common.h"
#include <winhttp.h>
#include <bcrypt.h>
#include <commctrl.h>
#include <algorithm>

static const wchar_t releases[] = L"https://api.github.com/repos/r1dik/Stowaway/releases/latest";
static const wchar_t ours[] = L"https://github.com/r1dik/"; // a download from anywhere else is refused

// ---- just enough of JSON

struct Json { // walks through the text; ok goes false at anything unexpected
    const std::string& t; size_t i = 0; bool ok = true; int deep = 0;
    explicit Json(const std::string& s) : t(s) {}
    void gap() { while (i < t.size() && strchr(" \t\r\n", t[i])) i++; }
    bool eat(char c) { gap(); if (i < t.size() && t[i] == c) { i++; return true; } return false; }
    std::string text() {
        std::string o; if (!eat('"')) { ok = false; return o; }
        for (; i < t.size() && t[i] != '"'; i++) {
            if (t[i] != '\\') { o += t[i]; continue; }
            if (++i >= t.size()) break;
            char c = t[i];
            if (c == 'u') {
                if (i + 4 >= t.size()) break;
                Str w(1, (wchar_t)strtol(t.substr(i + 1, 4).c_str(), nullptr, 16)); i += 4;
                if (w[0] >= 0xD800 && w[0] < 0xDC00 && i + 6 < t.size() && t[i + 1] == '\\' && t[i + 2] == 'u') { w += (wchar_t)strtol(t.substr(i + 3, 4).c_str(), nullptr, 16); i += 6; }
                o += utf8(w);
            } else o += c == 'n' ? '\n' : c == 't' ? '\t' : c == 'r' ? '\r' : c == 'b' || c == 'f' ? ' ' : c;
        }
        if (!eat('"')) ok = false;
        return o;
    }
    // Calls fn for each name of an object, or each place in a list; fn reads the value or leaves it.
    void each(const std::function<void(const std::string&)>& fn) {
        gap(); if (++deep > 50) ok = false;
        bool list = i < t.size() && t[i] == '['; if (!ok || (!eat('{') && !eat('['))) { ok = false; return; }
        if (!eat(list ? ']' : '}')) for (;;) {
            std::string n; if (!list) { n = text(); if (!eat(':')) ok = false; }
            if (!ok) return;
            gap(); size_t was = i; fn(n); if (i == was) skip();
            if (!ok) return;
            if (eat(',')) continue;
            if (!eat(list ? ']' : '}')) ok = false;
            break;
        }
        deep--;
    }
    void skip() {
        gap(); if (i >= t.size()) { ok = false; return; }
        if (t[i] == '"') text();
        else if (t[i] == '{' || t[i] == '[') each([](const std::string&) {});
        else { size_t was = i; while (i < t.size() && !strchr(",]} \t\r\n", t[i])) i++; if (i == was) ok = false; }
    }
};

static bool isSha(const std::string& s) { return s.size() == 64 && s.find_first_not_of("0123456789abcdef") == std::string::npos; }

bool readRelease(const std::string& json, Release& r) {
    r = {}; Json j(json); std::string tag, notes;
    j.each([&](const std::string& n) {
        if (n == "tag_name") tag = j.text();
        else if (n == "body" && j.i < json.size() && json[j.i] == '"') notes = j.text();
        else if (n == "assets") j.each([&](const std::string&) {
            std::string name, url, sum;
            j.each([&](const std::string& k) { if (j.i >= json.size() || json[j.i] != '"') return; if (k == "name") name = j.text(); else if (k == "browser_download_url") url = j.text(); else if (k == "digest") sum = j.text(); });
            if (name == "Stowaway.exe" && sum.compare(0, 7, "sha256:") == 0) { r.url = wide(url); r.sha = sum.substr(7); for (auto& c : r.sha) c = (char)tolower(c); }
        });
    });
    if (!tag.empty() && (tag[0] == 'v' || tag[0] == 'V')) tag.erase(0, 1);
    r.version = wide(tag); r.notes = wide(notes);
    return j.ok && !tag.empty() && tag.find_first_not_of("0123456789.") == std::string::npos;
}
bool newer(const Str& a, const Str& b) { // is a a later version than b
    Strs x = split(a, '.'), y = split(b, '.');
    for (size_t k = 0; k < std::max(x.size(), y.size()); k++) { int p = k < x.size() ? _wtoi(x[k].c_str()) : 0, q = k < y.size() ? _wtoi(y[k].c_str()) : 0; if (p != q) return p > q; }
    return false;
}
std::string sha256(const std::string& data) {
    BCRYPT_ALG_HANDLE a = nullptr; unsigned char h[32]; std::string o;
    if (BCryptOpenAlgorithmProvider(&a, BCRYPT_SHA256_ALGORITHM, nullptr, 0)) return o;
    BCRYPT_HASH_HANDLE x = nullptr;
    if (!BCryptCreateHash(a, &x, nullptr, 0, nullptr, 0, 0)) {
        if (!BCryptHashData(x, (PUCHAR)data.data(), (ULONG)data.size(), 0) && !BCryptFinishHash(x, h, 32, 0)) for (unsigned char c : h) { char t[3]; sprintf(t, "%02x", c); o += t; }
        BCryptDestroyHash(x);
    }
    BCryptCloseAlgorithmProvider(a, 0); return o;
}

// ---- fetching

static int fetch(const Str& url, std::string& out, size_t most) { // the server's answer number, or 0 when it wasn't reached
    URL_COMPONENTS u = {}; u.dwStructSize = sizeof u; wchar_t host[256] = L""; u.lpszHostName = host; u.dwHostNameLength = 256; u.dwUrlPathLength = (DWORD)-1; u.dwExtraInfoLength = (DWORD)-1;
    if (!WinHttpCrackUrl(url.c_str(), 0, 0, &u)) return 0;
    bool safe = u.nScheme == INTERNET_SCHEME_HTTPS;
#ifndef STOWAWAY_TEST
    if (!safe) return 0;
#endif
    int code = 0; out.clear();
    HINTERNET s = WinHttpOpen(L"Stowaway/" VERSION, WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY, nullptr, nullptr, 0), c = s ? WinHttpConnect(s, host, u.nPort, 0) : nullptr;
    HINTERNET r = c ? WinHttpOpenRequest(c, L"GET", u.lpszUrlPath, nullptr, nullptr, nullptr, safe ? WINHTTP_FLAG_SECURE : 0) : nullptr;
    if (r) {
        WinHttpSetTimeouts(r, 10000, 10000, 15000, 30000); // a redirect from https to http is refused by Windows itself
        if (WinHttpSendRequest(r, L"Accept: application/vnd.github+json, application/octet-stream", (DWORD)-1, nullptr, 0, 0, 0) && WinHttpReceiveResponse(r, nullptr)) {
            DWORD n = sizeof code; WinHttpQueryHeaders(r, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER, nullptr, &code, &n, nullptr);
            char b[16384]; DWORD got = 0;
            for (;;) { if (!WinHttpReadData(r, b, sizeof b, &got)) { code = 0; break; } if (!got) break; out.append(b, got); if (out.size() > most) { code = 0; break; } }
        }
        WinHttpCloseHandle(r);
    }
    if (c) WinHttpCloseHandle(c);
    if (s) WinHttpCloseHandle(s);
    return code;
}

static int ask(HWND w, const wchar_t* head, const Str& text, const wchar_t* button) {
    TASKDIALOGCONFIG t = {}; t.cbSize = sizeof t; t.hwndParent = w; t.hInstance = GetModuleHandleW(nullptr); t.pszWindowTitle = L"Stowaway"; t.pszMainIcon = MAKEINTRESOURCEW(1); t.pszMainInstruction = head; t.pszContent = text.c_str();
    TASKDIALOG_BUTTON b[] = {{10, button}}; t.dwFlags = TDF_ALLOW_DIALOG_CANCELLATION | TDF_SIZE_TO_CONTENT; t.dwCommonButtons = button ? TDCBF_CANCEL_BUTTON : TDCBF_OK_BUTTON;
    if (button) { t.pButtons = b; t.cButtons = 1; t.nDefaultButton = 10; }
    int pick = 0; TaskDialogIndirect(&t, &pick, nullptr, nullptr); return pick;
}

static void where(Str& from, Str& allowed) {
    from = releases; allowed = ours;
#ifdef STOWAWAY_TEST
    if (!env(L"STOWAWAY_RELEASES").empty()) { from = env(L"STOWAWAY_RELEASES"); allowed = L"http://127.0.0.1:"; }
#endif
}

Str newsText() {
    Str from, allowed; where(from, allowed); std::string t; Release r; int code = fetch(from, t, 4 << 20);
    if (code == 404) return L"ok";
    if (code != 200 || !readRelease(t, r)) return L"";
    return starts(r.url, allowed.c_str()) && isSha(r.sha) ? L"ok\t" + r.version : L"ok"; // one that couldn't be installed gets no mark
}

void checkForUpdate(HWND w) {
    SetForegroundWindow(w);
    Str from, allowed; where(from, allowed);
    std::string t; Release r; int code = fetch(from, t, 4 << 20);
    if (code == 404) { ask(w, L"There is nothing to update from yet", L"Stowaway's page on GitHub is private or has no versions on it, so there's nothing to look at. You have version " VERSION L".", nullptr); return; }
    if (code == 403 || code == 429) { ask(w, L"GitHub is busy", L"It asks to try again later. You have version " VERSION L".", nullptr); return; }
    if (code == 0) { ask(w, L"GitHub couldn't be reached", L"Check that this PC is online, then try again. You have version " VERSION L".", nullptr); return; }
    if (code != 200 || !readRelease(t, r)) { ask(w, L"GitHub gave an answer that makes no sense", L"Nothing was changed. You have version " VERSION L".", nullptr); return; }
    if (!newer(r.version, VERSION)) { ask(w, L"You have the newest version", L"That's " VERSION L".", nullptr); return; }
    Str notes = r.notes.size() > 1500 ? r.notes.substr(0, 1500) + L"..." : r.notes;
    if (!starts(r.url, allowed.c_str()) || !isSha(r.sha)) { ask(w, L"There is a newer version, but its download can't be checked", L"Version " + r.version + L" is out, but without what's needed to make sure that the download is the real one. Nothing was changed.", nullptr); return; }
    if (ask(w, (L"Version " + r.version + L" is out").c_str(), L"You have " VERSION L". Your boxes, counts and settings stay as they are.\n\n" + notes, L"Update now") != 10) return;
    if (fetch(r.url, t, 64 << 20) != 200) { ask(w, L"The download didn't work", L"Nothing was changed. Try again in a moment.", nullptr); return; }
    if (sha256(t) != r.sha || t.compare(0, 2, "MZ")) { ask(w, L"The download isn't what it should be", L"It doesn't match the checksum of the release, so it was thrown away. Nothing was changed.", nullptr); return; }
    Str dir = homeDir() + L"\\update", file = dir + L"\\Stowaway.exe"; CreateDirectoryW(homeDir().c_str(), nullptr); CreateDirectoryW(dir.c_str(), nullptr);
    DWORD n = 0; HANDLE f = CreateFileW(file.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, 0, nullptr); bool ok = f != INVALID_HANDLE_VALUE && WriteFile(f, t.data(), (DWORD)t.size(), &n, nullptr) && n == t.size();
    if (f != INVALID_HANDLE_VALUE) CloseHandle(f);
    Str cmd = L"\"" + file + L"\" /update"; STARTUPINFOW s = {}; s.cb = sizeof s; PROCESS_INFORMATION p;
    if (ok && CreateProcessW(file.c_str(), &cmd[0], nullptr, nullptr, FALSE, 0, nullptr, dir.c_str(), &s, &p)) { CloseHandle(p.hThread); CloseHandle(p.hProcess); }
    else ask(w, L"The new version couldn't be put in place", L"Nothing was changed.", nullptr);
}
