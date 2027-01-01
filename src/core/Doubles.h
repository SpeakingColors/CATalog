// Finds folders and sounds you have more than once. Files are compared by what is in them, never by name. Pure C++17, no JUCE, tested in tests/test_doubles.cpp.
//  - walk() lists every file (also presets and projects: a folder is only "the same" when those are the same too);
//  - compare() reads the files that have the same size;
//  - use() is told which sounds every project or rack points to, so a copy that is in use is kept;
//  - groups() makes the list for the screen; protect() makes sure that one copy of every sound always stays.
#pragma once
#include "Library.h"
#include <array>
#include <cstdint>
#include <cstring>
#include <functional>
#include <mutex>
#include <thread>

namespace catalog {

// BLAKE2b (RFC 7693), 128 bit result
class Blake {
public:
    Blake() { static const uint64_t iv[8] = { 0x6a09e667f3bcc908ull, 0xbb67ae8584caa73bull, 0x3c6ef372fe94f82bull, 0xa54ff53a5f1d36f1ull, 0x510e527fade682d1ull, 0x9b05688c2b3e6c1full, 0x1f83d9abfb41bd6bull, 0x5be0cd19137e2179ull }; for (int i = 0; i < 8; ++i) h[i] = IV[i] = iv[i]; h[0] ^= 0x01010000 ^ 16; }
    void add(const void* p, size_t n) { auto* b = (const unsigned char*) p; while (n > 0) { if (at == 128) { total += 128; mix(false); at = 0; } const size_t k = std::min(n, (size_t) 128 - at); std::memcpy(buf + at, b, k); at += k; b += k; n -= k; } }
    std::string end() { total += at; std::memset(buf + at, 0, 128 - at); mix(true); static const char* x = "0123456789abcdef"; std::string s; for (int i = 0; i < 16; ++i) { const unsigned char c = (unsigned char) (h[i / 8] >> (8 * (i % 8))); s += x[c >> 4]; s += x[c & 15]; } return s; }
private:
    uint64_t h[8], IV[8], total = 0; unsigned char buf[128] = {}; size_t at = 0;
    static uint64_t rot(uint64_t v, int n) { return (v >> n) | (v << (64 - n)); }
    void mix(bool last) {
        static const unsigned char S[12][16] = { { 0,1,2,3,4,5,6,7,8,9,10,11,12,13,14,15 }, { 14,10,4,8,9,15,13,6,1,12,0,2,11,7,5,3 }, { 11,8,12,0,5,2,15,13,10,14,3,6,7,1,9,4 }, { 7,9,3,1,13,12,11,14,2,6,5,10,4,0,15,8 }, { 9,0,5,7,2,4,10,15,14,1,11,12,6,8,3,13 }, { 2,12,6,10,0,11,8,3,4,13,7,5,15,14,1,9 }, { 12,5,1,15,14,13,4,10,0,7,6,3,9,2,8,11 }, { 13,11,7,14,12,1,3,9,5,0,15,4,8,6,2,10 }, { 6,15,14,9,11,3,0,8,12,2,13,7,1,4,10,5 }, { 10,2,8,4,7,6,1,5,15,11,9,14,3,12,13,0 }, { 0,1,2,3,4,5,6,7,8,9,10,11,12,13,14,15 }, { 14,10,4,8,9,15,13,6,1,12,0,2,11,7,5,3 } };
        uint64_t m[16], v[16]; for (int i = 0; i < 16; ++i) { m[i] = 0; for (int k = 7; k >= 0; --k) m[i] = (m[i] << 8) | buf[i * 8 + k]; } for (int i = 0; i < 8; ++i) { v[i] = h[i]; v[i + 8] = IV[i]; } v[12] ^= total; if (last) v[14] = ~v[14];
        auto G = [&](int a, int b, int c, int d, uint64_t x, uint64_t y) { v[a] += v[b] + x; v[d] = rot(v[d] ^ v[a], 32); v[c] += v[d]; v[b] = rot(v[b] ^ v[c], 24); v[a] += v[b] + y; v[d] = rot(v[d] ^ v[a], 16); v[c] += v[d]; v[b] = rot(v[b] ^ v[c], 63); };
        for (auto& s : S) { G(0, 4, 8, 12, m[s[0]], m[s[1]]); G(1, 5, 9, 13, m[s[2]], m[s[3]]); G(2, 6, 10, 14, m[s[4]], m[s[5]]); G(3, 7, 11, 15, m[s[6]], m[s[7]]); G(0, 5, 10, 15, m[s[8]], m[s[9]]); G(1, 6, 11, 12, m[s[10]], m[s[11]]); G(2, 7, 8, 13, m[s[12]], m[s[13]]); G(3, 4, 9, 14, m[s[14]], m[s[15]]); }
        for (int i = 0; i < 8; ++i) h[i] ^= v[i] ^ v[i + 8];
    }
};

// One spelling for names that come from a Mac, Windows or Linux project: lower case, '/' between folders, accents dropped.
inline std::string foldName(const std::string& s) {
    static const char* A = "aaaaaaaceeeeiiiidnooooo*ouuuuypsaaaaaaaceeeeiiiidnooooo/ouuuuypy"; std::string o; o.reserve(s.size());
    for (size_t i = 0; i < s.size(); ++i) {
        const unsigned char c = (unsigned char) s[i], d = i + 1 < s.size() ? (unsigned char) s[i + 1] : 0;
        if (c < 0x80) o += c == '\\' ? '/' : (char) std::tolower(c);
        else if (c == 0xC3 && d >= 0x80 && d < 0xC0) { const char a = A[d - 0x80]; o += a == '/' || a == '*' ? 'o' : a; ++i; }      // e with an accent, in one piece
        else if ((c == 0xCC || c == 0xCD) && d >= 0x80 && d < 0xC0) ++i;                                                              // only the accent: a Mac writes it after the letter
        else if (c >= 0xC0 && ! (d >= 0x80 && d < 0xC0)) { const char a = A[c - 0xC0]; o += a == '/' || a == '*' ? 'o' : a; }          // old Windows text
        else o += (char) c;
    }
    return o;
}
// Every sound file named in the raw contents of a project: text, or text in two bytes per letter.
inline void soundNamesIn(const std::string& raw, std::set<std::string>& out, bool wide = true) {
    auto decode = [](const std::string& s) { std::string o; for (size_t i = 0; i < s.size(); ++i) {
        if (s[i] == '%' && i + 2 < s.size() && std::isxdigit((unsigned char) s[i + 1]) && std::isxdigit((unsigned char) s[i + 2])) { o += (char) std::strtol(s.substr(i + 1, 2).c_str(), nullptr, 16); i += 2; } else o += s[i]; } return o; };
    auto xml = [](std::string s) { static const std::pair<const char*, const char*> k[] = { { "&apos;", "'" }, { "&#39;", "'" }, { "&quot;", "\"" }, { "&amp;", "&" } }; if (s.find('&') != std::string::npos) for (auto& r : k) for (size_t p; (p = s.find(r.first)) != std::string::npos;) s.replace(p, std::strlen(r.first), r.second); return s; };
    auto scan = [&](const std::string& t) {
        static const char* ext[] = { "wav", "aif", "aiff", "aifc", "flac", "mp3", "ogg", "rx2", "rex", "m4a", "wma", "wave" };
        for (size_t dot = t.find('.'); dot != std::string::npos; dot = t.find('.', dot + 1)) {
            size_t e = dot + 1; std::string x; while (e < t.size() && x.size() < 5 && std::isalnum((unsigned char) t[e])) x += (char) std::tolower((unsigned char) t[e++]);
            bool ok = false; for (auto* k : ext) ok = ok || x == k; if (! ok) continue;
            size_t a = dot; while (a > 0 && dot - a < 400 && (unsigned char) t[a - 1] >= 32 && ! std::strchr("\"<>|?*", t[a - 1])) --a;
            const std::string s = xml(t.substr(a, e - a)); out.insert(foldName(s)); if (s.find('%') != std::string::npos) out.insert(foldName(decode(s)));
        }
    };
    scan(raw); if (! wide) return;
    for (size_t off = 0; off < 2; ++off) {
        std::string t; t.reserve(raw.size() / 2); for (size_t i = off; i + 1 < raw.size(); i += 2) { const unsigned u = (unsigned char) raw[i] | ((unsigned) (unsigned char) raw[i + 1] << 8); if (u < 0x80) t += (char) u; else if (u < 0x800) { t += (char) (0xC0 | (u >> 6)); t += (char) (0x80 | (u & 63)); } else t += '\1'; } scan(t);
    }
}

class Doubles {
public:
    static constexpr const char* kBin = "Removed by CATalog";      // never read, never compared
    struct File { std::string path, id; double bytes = 0; long long time = 0; int dir = -1; bool audio = false; std::vector<int> uses; };
    struct Folder { std::string path; int up = -1, depth = 0; std::vector<int> files; double bytes = 0; int count = 0; };      // bytes and count: with everything below it
    struct Project { std::string path; bool inside = false; };
    struct Copy { std::string path, name, in; int used = 0; bool keep = false, fixed = false, rack = false; int more = 0; std::vector<std::string> sounds; };      // fixed: holds more than the others, so it cannot go
    struct Group { std::string title, why; double bytes = 0; std::vector<Copy> copies; bool folder = false; };
    struct Result { std::vector<Group> folders, sounds, names; int projects = 0, racks = 0, unread = 0, songs = 0; bool manyNames = false; };
    struct Progress { std::atomic<int> step { 0 }; std::atomic<double> part { 0 }, bytes { 0 }; std::atomic<long long> done { 0 }; } progress;      // 0 looking, 1 comparing, 2 reading projects, 3 sorting out
    const std::atomic<bool>* stop = nullptr; std::vector<File> files; std::vector<Folder> folders; std::vector<Project> projects; int unread = 0;

    static bool isProject(const std::string& file) { static const std::set<std::string> e { ".als", ".alc", ".adg", ".adv", ".flp", ".fst", ".bwproject", ".bwclip", ".bwpreset", ".dawproject", ".song", ".cpr", ".rpp", ".sfz", ".exs", ".dspreset", ".xrni" }; const auto p = pathOf(file); const auto n = lower(utf8(p.filename())); return e.count(lower(utf8(p.extension()))) > 0 || n == "projectdata" || n == "documentdata"; }
    static bool isSong(const std::string& file) { static const std::set<std::string> e { ".als", ".flp", ".bwproject", ".dawproject", ".song", ".cpr", ".rpp" }; const auto p = pathOf(file); const auto n = lower(utf8(p.filename())); return e.count(lower(utf8(p.extension()))) > 0 || n == "projectdata" || n == "documentdata"; }
    static std::vector<std::string> projectsIn(const std::string& dir, const std::atomic<bool>* stop) { std::vector<std::string> v; each(dir, stop, [&](const std::filesystem::path& p, const std::filesystem::directory_entry&) { auto s = utf8(p); if (isProject(s)) v.push_back(std::move(s)); }); return v; }

    void walk(const std::vector<std::string>& roots) {
        std::set<std::string> mine; for (auto& r : roots) mine.insert(Library::canonical(r));
        for (auto& r : mine) {
            bool inner = false; for (auto& o : mine) inner = inner || (o != r && Library::isInside(r, o)); if (inner) continue;      // already read with the folder around it
            const int top = folderFor(r, -1); tops.insert(top);
            each(r, stop, [&](const std::filesystem::path& p, const std::filesystem::directory_entry& e) {
                const auto leaf = utf8(p.filename()); if (clutter(leaf)) return; std::error_code ec; File f; f.path = utf8(p); f.bytes = (double) e.file_size(ec); if (ec || f.bytes <= 0) return; f.time = (long long) e.last_write_time(ec).time_since_epoch().count();
                f.audio = isAudioFile(utf8(p.extension())); f.dir = folderFor(utf8(p.parent_path()), top); files.push_back(std::move(f)); ++progress.done; });
        }
        for (int i = 0; i < (int) files.size(); ++i) { folders[(size_t) files[(size_t) i].dir].files.push_back(i); for (int d = files[(size_t) i].dir; d >= 0; d = folders[(size_t) d].up) { folders[(size_t) d].bytes += files[(size_t) i].bytes; ++folders[(size_t) d].count; } }
        for (int i = 0; i < (int) files.size(); ++i) if (files[(size_t) i].audio) byName[foldName(utf8(pathOf(files[(size_t) i].path).filename()))].push_back(i);
    }
    // Same size first, then the start and the end, then everything. What was read is remembered in `known`, so the next time is quick.
    void compare(std::map<std::string, std::string>& known, int threads = 3) {
        progress.step = 1; progress.part = 0; progress.done = 0; std::map<double, std::vector<int>> size; for (int i = 0; i < (int) files.size(); ++i) size[files[(size_t) i].bytes].push_back(i);
        std::vector<int> todo; for (auto& s : size) if (s.second.size() > 1) todo.insert(todo.end(), s.second.begin(), s.second.end()); double all = 0; for (int i : todo) all += files[(size_t) i].bytes;
        std::vector<std::string> quick(files.size()); std::mutex lock;
        auto keyOf = [](const File& f) { return f.path + "|" + std::to_string((long long) f.bytes) + "|" + std::to_string(f.time); };
        auto run = [&](const std::vector<int>& list, double base, double share, const std::function<void(int)>& job) { std::atomic<size_t> next { 0 }; std::vector<std::thread> t; auto work = [&] { for (size_t k; (k = next++) < list.size() && ! stopped(stop);) { try { job(list[k]); } catch (...) {} ++progress.done; progress.part = base + share * (double) (k + 1) / (double) list.size(); } }; for (int i = 1; i < threads; ++i) t.emplace_back(work); work(); for (auto& x : t) x.join(); };
        run(todo, 0, 0.3, [&](int i) { auto& f = files[(size_t) i]; { const std::lock_guard<std::mutex> k(lock); auto it = known.find(keyOf(f)); if (it != known.end()) { quick[(size_t) i] = it->second.substr(0, 32); return; } } quick[(size_t) i] = read(f.path, f.bytes, true); });
        std::map<std::pair<double, std::string>, std::vector<int>> near; for (int i : todo) if (! quick[(size_t) i].empty()) near[{ files[(size_t) i].bytes, quick[(size_t) i] }].push_back(i); std::vector<int> deep; for (auto& n : near) if (n.second.size() > 1) deep.insert(deep.end(), n.second.begin(), n.second.end());
        run(deep, 0.3, 0.7, [&](int i) { auto& f = files[(size_t) i]; const auto key = keyOf(f); { const std::lock_guard<std::mutex> k(lock); auto it = known.find(key); if (it != known.end() && it->second.size() == 64) { f.id = it->second.substr(32); progress.bytes = progress.bytes + f.bytes; return; } }
            f.id = f.bytes <= 131072 ? quick[(size_t) i] : read(f.path, f.bytes, false); if (f.id.empty()) return; const std::lock_guard<std::mutex> k(lock); known[key] = quick[(size_t) i] + f.id; progress.bytes = progress.bytes + f.bytes; });
        (void) all; same.clear(); for (int i : deep) if (! files[(size_t) i].id.empty()) { files[(size_t) i].id += ":" + std::to_string((long long) files[(size_t) i].bytes); same[files[(size_t) i].id].push_back(i); }
        for (auto it = same.begin(); it != same.end();) { if (it->second.size() < 2) { files[(size_t) it->second[0]].id.clear(); it = same.erase(it); } else ++it; }
    }
    // A project points to these sounds (names from soundNamesIn). The copy whose folders match the written path best is the one in use; no clear winner = all of them.
    void use(const std::string& project, bool inside, const std::set<std::string>& names) {
        const int id = (int) projects.size(); projects.push_back({ project, inside }); std::set<int> hit; const auto mine = split(foldName(project));
        for (auto& x : names) {
            auto parts = split(x); parts.erase(std::remove_if(parts.begin(), parts.end(), [](auto& p) { return p == "." || p == ".."; }), parts.end()); if (parts.empty()) continue; const bool bare = x.find('/') == std::string::npos;
            auto it = byName.find(parts.back()); for (size_t cut = 1; bare && it == byName.end() && cut < 3 && cut < x.size(); ++cut) it = byName.find(x.substr(cut)); if (it == byName.end()) continue;      // a stray letter in front: the length byte
            std::vector<std::array<int, 3>> r; for (int i : it->second) { const auto& q = partsOf(i); int n = 0, c = 0; while (n < (int) std::min(q.size(), parts.size()) && q[q.size() - 1 - (size_t) n] == parts[parts.size() - 1 - (size_t) n]) ++n; if (inside) { const int top = folders[(size_t) topOf(files[(size_t) i].dir)].depth; while (c < (int) std::min(q.size(), mine.size()) - 1 && q[(size_t) c] == mine[(size_t) c]) ++c; c -= top; } r.push_back({ n, c, i }); }
            if (! inside) { int best = 0; for (auto& a : r) best = std::max(best, a[0]); if (bare || best > 1) for (auto& a : r) if (bare || a[0] == best) hit.insert(a[2]); continue; }
            std::pair<int, int> nearBest { -1, -1 }, nameBest { -1, -1 }; for (auto& a : r) if (a[1] > 0 || a[0] > 1) { nearBest = std::max(nearBest, { a[1], a[0] }); nameBest = std::max(nameBest, { a[0], a[1] }); }
            for (auto& a : r) if (a[1] > 0 || a[0] > 1) if (std::make_pair(a[1], a[0]) == nearBest || (std::make_pair(a[0], a[1]) == nameBest && a[0] > 1)) hit.insert(a[2]);
        }
        for (int i : hit) files[(size_t) i].uses.push_back(id);
    }
    Result groups() {
        progress.step = 3; Result R; R.unread = unread; for (auto& p : projects) { ++(p.inside ? R.racks : R.projects); R.songs += ! p.inside && isSong(p.path); }
        findKits(); std::vector<char> taken(folders.size(), 0); auto gone = [&](int d) { for (; d >= 0; d = folders[(size_t) d].up) if (taken[(size_t) d]) return true; return false; };
        // a folder can only be a double when every file in it is also somewhere outside it
        std::vector<int> covered(folders.size(), 0); std::vector<std::array<uint64_t, 2>> sum(folders.size(), { 0, 0 });
        for (auto& s : same) { int c = files[(size_t) s.second[0]].dir; for (int i : s.second) c = meet(c, files[(size_t) i].dir); const uint64_t a = std::strtoull(s.first.substr(0, 16).c_str(), nullptr, 16), b = std::strtoull(s.first.substr(16, 16).c_str(), nullptr, 16);
            for (int i : s.second) for (int d = files[(size_t) i].dir; d >= 0 && d != c; d = folders[(size_t) d].up) { ++covered[(size_t) d]; sum[(size_t) d][0] += a; sum[(size_t) d][1] += b; } }
        std::vector<int> order; for (int d = 0; d < (int) folders.size(); ++d) if (! tops.count(d) && folders[(size_t) d].count > 1 && covered[(size_t) d] == folders[(size_t) d].count) order.push_back(d);
        std::sort(order.begin(), order.end(), [&](int a, int b) { auto& x = folders[(size_t) a]; auto& y = folders[(size_t) b]; return x.depth != y.depth ? x.depth < y.depth : x.bytes != y.bytes ? x.bytes > y.bytes : x.path < y.path; });
        std::vector<char> wrap(folders.size(), 0); for (auto& x : folders) if (x.up >= 0 && folders[(size_t) x.up].count == x.count) wrap[(size_t) x.up] = 1;      // a folder with nothing but one folder in it: the inner one has the pack's name
        std::map<std::array<uint64_t, 3>, std::vector<int>> twins; for (int d : order) if (! wrap[(size_t) d]) twins[{ sum[(size_t) d][0], sum[(size_t) d][1], (uint64_t) folders[(size_t) d].count }].push_back(d);
        for (int d : order) {
            if (stopped(stop)) return R; if (gone(d) || wrap[(size_t) d]) continue; auto& F = folders[(size_t) d];
            std::vector<int> all; for (int o : twins[{ sum[(size_t) d][0], sum[(size_t) d][1], (uint64_t) F.count }]) if (! gone(o)) all.push_back(o);
            Group g; g.folder = true; g.bytes = F.bytes; int sounds = 0; eachFile(d, [&](int i) { sounds += files[(size_t) i].audio; }); if (sounds == 0) continue;
            if (all.size() > 1 && std::find(all.begin(), all.end(), d) != all.end()) { bool oneName = true; for (int o : all) { g.copies.push_back(copyOf(o, d)); oneName = oneName && leafOf(o) == leafOf(d); } g.why = std::string(oneName ? "exactly the same" : "the same files, other folder name") + ", " + number(F.count, "file"); }
            else { const int o = hostOf(d, gone); if (o < 0) continue; g.copies.push_back(copyOf(o, d)); g.copies[0].fixed = true; g.copies[0].more = folders[(size_t) o].count - F.count; g.copies.push_back(copyOf(d, d)); all = { d };
                g.why = "the first one holds the same " + number(F.count, "file") + ", and " + countWords2(g.copies[0].more) + " more"; }
            choose(g); bool some = false, inner = false; for (auto& c : g.copies) some = some || ! c.keep; eachFile(d, [&](int i) { inner = inner || files[(size_t) i].dir != d; }); if (! some && inner) continue;      // in use as a whole: look at the folders inside one by one
            g.title = g.copies[0].name; for (int o : all) taken[(size_t) o] = 1; R.folders.push_back(std::move(g));
        }
        for (auto& s : same) { std::vector<int> v; for (int i : s.second) if (files[(size_t) i].audio && ! gone(files[(size_t) i].dir)) v.push_back(i); if (v.size() < 2) continue;
            Group g; g.bytes = files[(size_t) v[0]].bytes; bool oneName = true; const auto first = utf8(pathOf(files[(size_t) v[0]].path).filename()); for (int i : v) { Copy c; fill(c, files[(size_t) i].path, files[(size_t) i].dir); std::set<int> u(files[(size_t) i].uses.begin(), files[(size_t) i].uses.end()); c.used = (int) u.size(); c.rack = hold.count(files[(size_t) i].dir) > 0; oneName = oneName && c.name == first; g.copies.push_back(std::move(c)); }
            g.why = oneName ? "the same sound " + times((int) v.size()) : "the same sound under other names"; choose(g); g.title = utf8(pathOf(g.copies[0].name).stem()); R.sounds.push_back(std::move(g)); }
        auto big = [](const Group& a, const Group& b) { return a.bytes != b.bytes ? a.bytes > b.bytes : a.copies[0].path < b.copies[0].path; }; std::sort(R.folders.begin(), R.folders.end(), big); std::sort(R.sounds.begin(), R.sounds.end(), big);
        for (auto& n : byName) { std::map<std::string, int> kinds; for (int i : n.second) { auto& f = files[(size_t) i]; kinds.emplace(f.id.empty() ? f.path : f.id, i); } if (kinds.size() < 2 || kinds.size() > 6) continue; if (R.names.size() >= 300) { R.manyNames = true; break; }
            Group g; for (auto& k : kinds) { Copy c; auto& f = files[(size_t) k.second]; fill(c, f.path, f.dir); c.keep = c.fixed = true; std::set<int> u(f.uses.begin(), f.uses.end()); c.used = (int) u.size(); g.copies.push_back(std::move(c)); } g.title = g.copies[0].name; g.why = "same name, but " + std::to_string(kinds.size()) + " different sounds: not doubles"; R.names.push_back(std::move(g)); }
        protect(R.folders, R.sounds); return R;
    }
    // Of every sound one copy must stay. Anything whose removal would break that is set back to Keep. Returns how many were set back.
    int protect(std::vector<Group>& a, std::vector<Group>& b) const {
        std::map<std::string, int> at; for (int i = 0; i < (int) files.size(); ++i) at[files[(size_t) i].path] = i; std::map<std::string, int> dirs; for (int d = 0; d < (int) folders.size(); ++d) dirs[folders[(size_t) d].path] = d; int back = 0;
        auto list = [&](const Group& g, const Copy& c) { std::vector<int> v; if (g.folder) { auto d = dirs.find(c.path); if (d != dirs.end()) eachFile(d->second, [&](int i) { v.push_back(i); }); } else { auto f = at.find(c.path); if (f != at.end()) v.push_back(f->second); } return v; };
        std::vector<int> out(files.size(), 0); for (auto* l : { &a, &b }) for (auto& g : *l) for (auto& c : g.copies) if (! c.keep) for (int i : list(g, c)) ++out[(size_t) i];
        for (auto* l : { &b, &a }) for (auto& g : *l) for (size_t k = g.copies.size(); k-- > 0;) { auto& c = g.copies[k]; if (c.keep) continue; const auto v = list(g, c); bool bad = v.empty(); std::set<int> own(v.begin(), v.end());
            for (int i : v) { const auto s = same.find(files[(size_t) i].id); bool stays = false; if (s != same.end()) for (int o : s->second) stays = stays || (out[(size_t) o] == 0 && ! own.count(o)); if (! stays) { bad = true; break; } }
            if (bad) { c.keep = true; ++back; for (int i : v) --out[(size_t) i]; } }
        return back;
    }
    // Right before a move: is every file that leaves still on the disk somewhere else, not touched since it was compared?
    bool stillSafe(const std::vector<std::string>& leaving) const {
        auto leaves = [&](const std::string& p) { for (auto& l : leaving) if (Library::isInside(p, l)) return true; return false; };
        auto ok = [](const File& f) { std::error_code ec; const auto p = pathOf(f.path); return (double) std::filesystem::file_size(p, ec) == f.bytes && ! ec && (long long) std::filesystem::last_write_time(p, ec).time_since_epoch().count() == f.time && ! ec; };
        std::set<std::string> seen; for (auto& f : files) if (leaves(f.path)) { seen.insert(f.path); if (! ok(f)) return false; const auto s = same.find(f.id); bool stays = false; if (s != same.end()) for (int o : s->second) if (! leaves(files[(size_t) o].path) && ok(files[(size_t) o])) { stays = true; break; } if (! stays) return false; }
        for (auto& l : leaving) { bool fresh = false; std::error_code ec; if (std::filesystem::is_directory(pathOf(l), ec)) each(l, stop, [&](const std::filesystem::path& p, const std::filesystem::directory_entry& e) { std::error_code x; if (! clutter(utf8(p.filename())) && e.file_size(x) > 0 && ! seen.count(utf8(p))) fresh = true; }); if (fresh) return false; }      // something new was put in there
        return ! leaving.empty();
    }
private:
    std::map<std::string, std::vector<int>> same; std::unordered_map<std::string, std::vector<int>> byName; std::unordered_map<std::string, int> ids; std::set<int> tops, hold; mutable std::unordered_map<int, std::vector<std::string>> parts_;
    static bool clutter(const std::string& n) { const auto l = lower(n); return l.compare(0, 2, "._") == 0 || l == ".ds_store" || l == "desktop.ini" || l == "thumbs.db" || l == ".nextcloudsync.log" || l.compare(0, 6, ".sync_") == 0 || l.compare(0, 2, ".~") == 0 || (l.size() > 4 && l.compare(l.size() - 4, 4, ".asd") == 0) || (l.size() > 10 && l.compare(l.size() - 10, 10, ".reapeaks") == 0); }
    template <class F> static void each(const std::string& dir, const std::atomic<bool>* stop, F f) {
        namespace fs = std::filesystem; std::vector<fs::path> todo { pathOf(dir) };
        while (! todo.empty() && ! stopped(stop)) { const auto here = todo.back(); todo.pop_back(); std::error_code ec; fs::directory_iterator it(here, ec), end; if (ec) continue;
            for (; it != end && ! ec && ! stopped(stop); it.increment(ec)) { std::error_code x; if (it->is_symlink(x)) continue; if (it->is_directory(x)) { const auto n = utf8(it->path().filename()); if (n != kBin && n != "__MACOSX" && n != "$RECYCLE.BIN" && n != "System Volume Information") todo.push_back(it->path()); } else if (it->is_regular_file(x)) f(it->path(), *it); } }
    }
    static std::vector<std::string> split(const std::string& s) { std::vector<std::string> v; std::string c; for (char x : s + "/") if (x == '/') { if (! c.empty()) v.push_back(c); c.clear(); } else c += x; return v; }
    const std::vector<std::string>& partsOf(int i) const { auto& p = parts_[i]; if (p.empty()) p = split(foldName(files[(size_t) i].path)); return p; }
    int folderFor(const std::string& path, int top) { auto it = ids.find(path); if (it != ids.end()) return it->second; int up = -1; if (top >= 0) up = folderFor(utf8(pathOf(path).parent_path()), top); const int id = (int) folders.size(); Folder f; f.path = path; f.up = up; f.depth = up < 0 ? (int) split(path).size() : folders[(size_t) up].depth + 1; folders.push_back(f); ids[path] = id; return id; }
    int topOf(int d) const { while (folders[(size_t) d].up >= 0) d = folders[(size_t) d].up; return d; }
    int meet(int a, int b) const { while (a != b && a >= 0 && b >= 0) { if (folders[(size_t) a].depth >= folders[(size_t) b].depth) a = folders[(size_t) a].up; else b = folders[(size_t) b].up; } return a == b ? a : -1; }
    bool within(int d, int of) const { for (; d >= 0; d = folders[(size_t) d].up) if (d == of) return true; return false; }
    std::string leafOf(int d) const { return utf8(pathOf(folders[(size_t) d].path).filename()); }
    mutable std::vector<std::vector<int>> kids;
    template <class F> void eachFile(int d, F f) const { if (kids.size() != folders.size()) { kids.assign(folders.size(), {}); for (int i = 0; i < (int) folders.size(); ++i) if (folders[(size_t) i].up >= 0) kids[(size_t) folders[(size_t) i].up].push_back(i); } std::vector<int> t { d }; while (! t.empty()) { const int x = t.back(); t.pop_back(); for (int i : folders[(size_t) x].files) f(i); for (int k : kids[(size_t) x]) t.push_back(k); } }
    static std::string read(const std::string& path, double bytes, bool quick) {
        std::ifstream in(pathOf(path), std::ios::binary); if (! in) return ""; Blake h; std::vector<char> b(quick ? 65536 : 1 << 20);
        if (quick) { in.read(b.data(), (std::streamsize) b.size()); h.add(b.data(), (size_t) in.gcount()); if (bytes > 65536) { in.clear(); in.seekg(bytes > 131072 ? -65536 : 65536, bytes > 131072 ? std::ios::end : std::ios::beg); in.read(b.data(), (std::streamsize) b.size()); h.add(b.data(), (size_t) in.gcount()); } return h.end(); }
        double n = 0; while (in) { in.read(b.data(), (std::streamsize) b.size()); h.add(b.data(), (size_t) in.gcount()); n += (double) in.gcount(); } return n == bytes ? h.end() : std::string();
    }
    static std::string countWords2(long long n) { std::string s = std::to_string(n); for (int i = (int) s.size() - 3; i > 0; i -= 3) s.insert((size_t) i, ","); return s; }
    static std::string number(int n, const char* w) { return countWords2(n) + " " + w + (n == 1 ? "" : "s"); }
    static std::string times(int n) { return n == 2 ? "twice" : std::to_string(n) + " times"; }
    void fill(Copy& c, const std::string& path, int dir) const { const auto p = pathOf(path); c.path = path; c.name = utf8(p.filename()); const auto top = pathOf(folders[(size_t) topOf(dir)].path); const auto rel = p.parent_path().lexically_relative(top.parent_path()).generic_u8string(); for (char x : rel) if (x == '/') c.in += " / "; else c.in += x; }
    Copy copyOf(int d, int listFrom) const {
        Copy c; fill(c, folders[(size_t) d].path, d); std::set<int> u; eachFile(d, [&](int i) { for (int p : files[(size_t) i].uses) if (! Library::isInside(projects[(size_t) p].path, folders[(size_t) d].path)) u.insert(p); }); c.used = (int) u.size();
        for (int up = folders[(size_t) d].up, k = 0; up >= 0 && k < 2; up = folders[(size_t) up].up, ++k) c.rack = c.rack || (hold.count(up) > 0 && ! tops.count(up));
        std::set<std::string> want; eachFile(listFrom, [&](int i) { if (files[(size_t) i].audio) want.insert(files[(size_t) i].id); }); std::map<std::string, std::string> have; eachFile(d, [&](int i) { if (want.count(files[(size_t) i].id)) have.emplace(files[(size_t) i].id, files[(size_t) i].path); }); for (auto& h : have) { c.sounds.push_back(h.second); if (c.sounds.size() >= 400) break; } return c;      // the same order in every copy, so you compare the same sound
    }
    template <class G> int hostOf(int d, G gone) const {
        std::unordered_map<int, int> n; int count = 0; eachFile(d, [&](int i) { ++count; std::set<int> u; const auto s = same.find(files[(size_t) i].id); if (s == same.end()) return; for (int o : s->second) if (! within(files[(size_t) o].dir, d) && ! gone(files[(size_t) o].dir)) for (int x = files[(size_t) o].dir; x >= 0 && ! tops.count(x) && ! within(d, x); x = folders[(size_t) x].up) u.insert(x); for (int x : u) ++n[x]; });
        int best = -1; for (auto& k : n) if (k.second == count && (best < 0 || folders[(size_t) k.first].depth > folders[(size_t) best].depth || (folders[(size_t) k.first].depth == folders[(size_t) best].depth && folders[(size_t) k.first].path < folders[(size_t) best].path))) best = k.first; return best;
    }
    // Kits of samplers that nobody else can read (Kontakt, Maschine, MPC...): the sounds beside them must stay beside them.
    void findKits() {
        static const std::set<std::string> e { ".nki", ".nkm", ".nkb", ".nksn", ".sxt", ".rcy", ".mxgrp", ".mxprj", ".mxsnd", ".kit", ".patch", ".xpm", ".pgm", ".xpj", ".tci" }; hold.clear(); std::map<int, int> subs; for (auto& f : folders) if (f.up >= 0) ++subs[f.up];
        for (auto& f : files) if (! f.audio && e.count(lower(utf8(pathOf(f.path).extension())))) { hold.insert(f.dir); const int u = folders[(size_t) f.dir].up; if (u >= 0 && ! tops.count(u) && subs[u] <= 12) hold.insert(u); }
    }
    // Keep the copy in use, else the one in the tidiest place; the others may go, unless something uses them too.
    static void choose(Group& g) {
        auto messy = [](const Copy& c) { const auto l = lower(c.path), n = lower(c.name); int m = 0; for (auto* w : { "copy", "backup", "to sort", "(1)", "(2)", " old" }) m += l.find(w) != std::string::npos; return std::make_pair(m + (n.find("(1)") != std::string::npos), (int) std::count(c.path.begin(), c.path.end(), '/') + (int) std::count(c.path.begin(), c.path.end(), '\\')); };
        std::stable_sort(g.copies.begin(), g.copies.end(), [&](const Copy& a, const Copy& b) { if (a.fixed != b.fixed) return a.fixed; if ((a.used > 0) != (b.used > 0)) return a.used > 0; if (a.rack != b.rack) return a.rack; return messy(a) < messy(b); });
        for (size_t i = 0; i < g.copies.size(); ++i) g.copies[i].keep = i == 0 || g.copies[i].fixed || g.copies[i].used > 0 || g.copies[i].rack;
    }
};
}
