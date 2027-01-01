// CATalog: the sample library model (pure C++17, no JUCE). Scans folders, guesses BPM and key from file and folder names,
// keeps your tags / favourites / ratings, and answers search, tag, folder and sort queries.
#pragma once
#include <string>
#include <vector>
#include <map>
#include <set>
#include <algorithm>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <cctype>
#include <cstdlib>
#include <atomic>
#include <unordered_map>
#include "Analysis.h"

namespace catalog {

// File names are UTF-8 everywhere in here, on Windows too (accents in folder and file names).
inline std::string utf8(const std::filesystem::path& p) { return p.u8string(); }
inline std::filesystem::path pathOf(const std::string& s) { return std::filesystem::u8path(s); }
inline bool stopped(const std::atomic<bool>* stop) { return stop != nullptr && stop->load(std::memory_order_relaxed); }

inline std::string lower(std::string s) { std::transform(s.begin(), s.end(), s.begin(), [](unsigned char c) { return (char) std::tolower(c); }); return s; }

struct Sample {
    std::string path;            // full path
    std::string rel;             // path relative to the library root, with '/' separators (this is the identity of the sample)
    std::string name;            // file name without extension
    std::string folder;          // relative folder, '' for the root
    std::vector<std::string> tags;
    bool fav = false; int rating = 0;
    double bpm = 0;              // 0 = unknown
    std::string key;             // e.g. "Am", "C#", "" = unknown
    double bytes = 0;
    std::string type;            // kick, snare, hat, perc, bass, synth, stab, pad, lead, vocal, fx, loop, drum loop ("" = unknown)
    std::string typeSrc;         // where the type came from: "name" (file or folder words), "audio" (analysed) or "user"
    std::string genre;           // house, techno, trap... only from words in the file or folder name; "" = unknown
    double duration = 0;         // seconds, 0 until analysed
    bool analysed = false;
    std::string bank;            // name of the imported folder this sample came from ("" for a plain scan)
};

inline bool isAudioFile(const std::string& ext) {
    static const std::set<std::string> e { ".wav", ".wave", ".bwf", ".aif", ".aiff", ".aifc", ".flac", ".ogg", ".oga", ".opus", ".mp3", ".m4a", ".mp4", ".aac", ".wma", ".caf", ".w64", ".webm" };
    return e.count(lower(ext)) > 0;
}

// "Kick_128bpm_Am.wav" -> bpm 128, key Am. Only plausible values are taken (60..200 BPM).
inline double guessBpm(const std::string& name) {
    const std::string s = lower(name);
    for (size_t i = 0; i < s.size(); ++i) {
        if (!std::isdigit((unsigned char) s[i]) || (i > 0 && std::isdigit((unsigned char) s[i - 1]))) continue;
        size_t j = i; while (j < s.size() && std::isdigit((unsigned char) s[j])) ++j;
        if (j - i > 3) continue;
        size_t k = j; if (k < s.size() && (s[k] == ' ' || s[k] == '_' || s[k] == '-')) ++k;
        if (s.compare(k, 3, "bpm") == 0) { const int v = std::atoi(s.substr(i, j - i).c_str()); if (v >= 60 && v <= 200) return v; }
        if (i >= 4 && s.compare(i - 4, 3, "bpm") == 0 && (s[i - 1] == '_' || s[i - 1] == '-' || s[i - 1] == ' ')) { const int v = std::atoi(s.substr(i, j - i).c_str()); if (v >= 60 && v <= 200) return v; }
    }
    return 0;
}
// A key token set apart by _ - space . or brackets: Am, C#, C#m, Dbmin, F#maj. The note letter must be a capital (so "am" or "fm" in a
// word is not taken), minor needs a lower case m / min / minor, and a bare note ("A", "Kick_A") only counts if the name also says "key".
inline std::string guessKey(const std::string& name) {
    std::vector<std::string> tok; std::string cur;
    for (char c : name) { if (c == '_' || c == '-' || c == ' ' || c == '.' || c == '(' || c == ')') { if (!cur.empty()) tok.push_back(cur); cur.clear(); } else cur += c; }
    if (!cur.empty()) tok.push_back(cur);
    const bool keyWord = lower(name).find("key") != std::string::npos;
    for (const auto& t : tok) {
        if (t.empty() || t[0] < 'A' || t[0] > 'G') continue;
        std::string note(1, t[0]); size_t p = 1;
        if (p < t.size() && t[p] == '#') { note += '#'; ++p; } else if (p < t.size() && t[p] == 'b') { note += 'b'; ++p; }
        const std::string rest = t.substr(p);
        if (rest == "m" || rest == "min" || rest == "minor") return note + "m";
        if (rest == "maj" || rest == "major") return note;
        if (rest.empty() && (note.size() == 2 || keyWord)) return note;
    }
    return "";
}


// Words in a file or folder name (split on punctuation and camelCase), lower case.
inline std::vector<std::string> words(const std::string& s) {
    std::vector<std::string> w; std::string cur;
    for (size_t i = 0; i <= s.size(); ++i) {
        const char c = i < s.size() ? s[i] : ' ';
        if (std::isalnum((unsigned char) c)) { if (!cur.empty() && std::isupper((unsigned char) c) && std::islower((unsigned char) cur.back())) { w.push_back(lower(cur)); cur.clear(); } cur += c; }
        else { if (!cur.empty()) w.push_back(lower(cur)); cur.clear(); }
    }
    return w;
}
inline bool hasWord(const std::vector<std::string>& w, std::initializer_list<const char*> any) { for (auto& x : w) for (auto a : any) if (x == a) return true; return false; }
// Type from words in the file name first, then the folder names. "" if no word says.
inline std::string guessType(const std::string& name, const std::string& folder) {
    struct R { const char* type; std::initializer_list<const char*> k; };
    static const R rules[] = {
        { "kick", { "kick", "kicks", "bd", "bassdrum" } }, { "snare", { "snare", "snares", "sn", "rimshot", "rim" } }, { "clap", { "clap", "claps" } },
        { "hat", { "hat", "hats", "hihat", "hihats", "hh", "ohh", "chh", "cymbal", "cymbals", "ride", "shaker", "shakers" } },
        { "perc", { "perc", "percussion", "tom", "toms", "conga", "bongo", "tambourine", "cowbell", "clave" } },
        { "vocal", { "vocal", "vocals", "vox", "voice", "acapella", "acappella", "chant", "choir", "adlib", "adlibs" } },
        { "bass", { "bass", "808", "808s", "sub", "reese" } }, { "stab", { "stab", "stabs", "chord", "chords", "hit", "hits" } },
        { "pad", { "pad", "pads", "atmosphere", "atmos", "drone", "ambience" } }, { "lead", { "lead", "leads", "pluck", "plucks", "arp", "arps" } },
        { "fx", { "fx", "sfx", "riser", "risers", "impact", "impacts", "sweep", "sweeps", "downlifter", "uplifter", "noise", "whoosh", "transition", "transitions", "foley" } },
        { "synth", { "synth", "synths", "keys", "piano", "organ", "rhodes", "strings", "guitar" } },
    };
    const auto nw = words(name), fw = words(folder);
    const bool loop = hasWord(nw, { "loop", "loops" }) || hasWord(fw, { "loop", "loops" });
    const bool drumWord = hasWord(nw, { "drum", "drums", "break", "breaks", "breakbeat" }) || hasWord(fw, { "drum", "drums", "break", "breaks", "breakbeat" });
    for (const auto* w : { &nw, &fw }) {
        for (auto& r : rules) if (hasWord(*w, r.k)) {
            const std::string t = r.type;
            if (loop && (t == "kick" || t == "snare" || t == "hat" || t == "perc" || t == "clap")) return "drum loop";
            return t;
        }
    }
    if (loop) return drumWord ? "drum loop" : "loop";
    return "";
}
inline std::string guessGenre(const std::string& name, const std::string& folder) {
    struct R { const char* genre; std::initializer_list<const char*> k; };
    static const R rules[] = {
        { "drum and bass", { "dnb", "drumnbass", "jungle", "neurofunk" } }, { "dubstep", { "dubstep", "riddim", "brostep" } },
        { "trap", { "trap", "drill", "phonk" } }, { "hip hop", { "hiphop", "boombap", "lofi" } },
        { "techno", { "techno", "hardtechno" } }, { "house", { "house", "deephouse", "disco" } },
        { "trance", { "trance", "psytrance" } }, { "hardstyle", { "hardstyle", "hardcore", "gabber" } }, { "ambient", { "ambient", "cinematic", "soundscape" } },
        { "edm", { "edm", "bigroom", "futurebass" } }, { "pop", { "pop", "kpop" } }, { "rock", { "rock", "metal", "punk" } },
        { "r&b", { "rnb", "soul", "funk" } }, { "reggaeton", { "reggaeton", "dancehall", "afrobeat" } }, { "synthwave", { "synthwave", "retrowave", "vaporwave" } },
    };
    const auto fw = words(folder), nw = words(name);
    for (const auto* w : { &nw, &fw }) {
        for (auto& r : rules) if (hasWord(*w, r.k)) return r.genre;
        for (size_t i = 0; i + 1 < w->size(); ++i) {
            const auto& a = (*w)[i]; const auto& b = (*w)[i + 1];
            if (a == "drum" && (b == "bass" || b == "and")) return "drum and bass";
            if (a == "hip" && b == "hop") return "hip hop"; if (a == "dn" && b == "b") return "drum and bass"; if ((a == "deep" || a == "tech") && b == "house") return "house";
        }
    }
    return "";
}
// Stem files: "Loop_drums.wav", "Loop - Bass.wav", "Loop (Vocals).wav", or a folder "Loop stems/" holding "drums.wav", "bass.wav"...
inline std::string stemKindOf(const std::string& w) {
    static const std::map<std::string, std::string> m { { "drums", "drums" }, { "drum", "drums" }, { "bass", "bass" }, { "vocals", "vocals" }, { "vocal", "vocals" }, { "vox", "vocals" }, { "other", "other" }, { "piano", "piano" }, { "guitar", "guitar" }, { "synth", "synth" }, { "perc", "perc" }, { "percussion", "perc" }, { "fx", "fx" }, { "instrumental", "instrumental" }, { "inst", "instrumental" }, { "melody", "melody" } };
    auto it = m.find(w); return it == m.end() ? "" : it->second;
}

struct Query {
    std::string text;                // every word must be found in name, tags, key, bpm or folder
    std::vector<std::string> tags;   // every tag must be on the sample
    std::string folder;              // '' = all; otherwise this folder and everything under it
    bool favOnly = false;
    int minRating = 0;
    double bpmMin = 0, bpmMax = 0;   // 0 = no limit
    std::string type;                // '' = any; kick, snare, hat, ... ("unknown" = not classified)
    std::string genre;               // '' = any
    std::string key;                 // '' = any; exact key like "Am"
    std::string sort = "name";       // name, bpm, key, rating, size
};

class Library {
public:
    std::vector<Sample> samples;
    std::string root;
    std::vector<std::string> roots;      // imported folders (banks); each is scanned recursively, subfolders included
    const std::atomic<bool>* stop = nullptr;   // set it to end a long folder scan early (the plugin is closing)
    struct Stem { std::string kind, rel; };
    // Live numbers while folders are read, for the screen: sounds found so far, and folders that could not be opened (they are skipped, the rest is read).
    struct Progress
    {
        std::atomic<int> found { 0 }, unread { 0 }, folders { 0 }; std::atomic<double> bytes { 0 }, part { 0 };
        double base = 0, share = 1;      // this folder's piece of the whole bar, set before each import
        void reset() { found = 0; unread = 0; folders = 0; bytes = 0; part = 0; base = 0; share = 1; }
    };
    Progress* progress = nullptr;

    // Scan one folder tree (all subfolders) and make it the whole library. Relative paths are relative to that folder. Tags, favourites,
    // ratings and analysis for the same relative path are kept; folder names become tags once.
    int scan(const std::string& dir, bool folderTags = true) {
        root = dir; roots.assign(1, dir); std::map<std::string, Sample> old; for (auto& s : samples) old[s.rel] = s;
        samples = collect(dir, "", folderTags, old); return (int) samples.size();
    }
    // One spelling per folder: links followed, no slash at the end ("/home/me" and "/var/home/me" are the same place on some systems).
    static std::string canonical(const std::string& dir) {
        namespace fs = std::filesystem; std::error_code ec; auto c = utf8(fs::weakly_canonical(pathOf(dir), ec)); if (ec || c.empty()) c = dir;
        while (c.size() > 1 && (c.back() == '/' || c.back() == '\\') && c[c.size() - 2] != ':') c.pop_back(); return c;
    }
    static bool isInside(const std::string& path, const std::string& dir) {      // both canonical; a folder is inside itself
        return path.size() >= dir.size() && path.compare(0, dir.size(), dir) == 0 && (path.size() == dir.size() || dir.back() == '/' || path[dir.size()] == '/' || path[dir.size()] == '\\');
    }
    // Tell the library about every folder you added, in the order you added them, also those on a drive that is not plugged in. Two folders called
    // "SAMPLES" then keep a name of their own ("SAMPLES", "SAMPLES (USB disk)"), always the same one, so no sound hides another and your tags stay put.
    void announce(const std::vector<std::string>& dirs) { for (auto& d : dirs) bankFor(canonical(d)); }

    // Add a folder (a bank) to the library and keep what is already there. Every subfolder at any depth is scanned. The bank's own name is the first
    // folder level ("MyPacks/Drums/Kicks/k1.wav") so two banks can hold the same file names. Returns how many samples are new; adding it twice adds none.
    int importFolder(const std::string& dir, bool folderTags = true) {
        namespace fs = std::filesystem; std::error_code ec; if (!fs::is_directory(pathOf(dir), ec)) return 0;
        const std::string use = canonical(dir); const std::string bank = bankFor(use);
        if (std::find(roots.begin(), roots.end(), use) == roots.end()) roots.push_back(use);
        if (root.empty()) root = use;
        std::map<std::string, Sample> old; for (auto& s : samples) old[s.rel] = s;
        std::set<std::string> have; for (auto& s : samples) have.insert(s.rel);
        int n = 0; for (auto& s : collect(use, bank, folderTags, old)) if (!have.count(s.rel)) { samples.push_back(std::move(s)); ++n; }
        sortSamples(); return n;
    }
    // Look again at every imported folder: new files appear, deleted ones go, your tags and analysis stay. This is what "watch this folder" calls.
    int rescanAll(bool folderTags = true) {
        std::map<std::string, Sample> old; for (auto& s : samples) old[s.rel] = s;
        const bool banks = roots.size() > 1 || (!samples.empty() && !samples.front().bank.empty());
        std::vector<Sample> out; std::set<std::string> seen;
        for (auto& r : roots) { for (auto& s : collect(r, banks ? bankFor(r) : std::string(), folderTags, old)) if (seen.insert(s.rel).second) out.push_back(std::move(s)); if (progress) progress->base += progress->share; }
        samples = std::move(out); sortSamples(); return (int) samples.size();
    }
    void sortSamples() { std::sort(samples.begin(), samples.end(), [](const Sample& a, const Sample& b) { return a.rel < b.rel; }); }

    // Fold an analysis result into a sample. BPM, key and type that came from the name or from you are not overwritten.
    static void applyAnalysis(Sample& s, const AudioInfo& a) {
        if (!a.ok) return; s.duration = a.duration; s.analysed = true;
        if (a.bpm > 0 && s.bpm == 0) s.bpm = a.bpm;
        if (!a.key.empty() && s.key.empty()) s.key = a.key;
        if (s.typeSrc != "user" && s.typeSrc != "name" && !a.type.empty()) { s.type = a.type; s.typeSrc = "audio"; }
    }
    // Plain wav is analysed here; other formats are decoded by the app (JUCE) and passed to applyAnalysis(s, analyse(mono, sr)).
    bool analyseFile(Sample& s) { Audio a; if (!readWav(s.path, a)) return false; applyAnalysis(s, analyse(a.mono, a.sr)); return true; }

    // Stem files that sit next to a loop. Same folder: "<name>_drums". Or inside a folder called "<name> stems" / "<name>_stems".
    std::vector<Stem> stemsOf(const Sample& s) const {
        std::vector<Stem> r; const std::string base = lower(s.name), pre = s.folder.empty() ? "" : lower(s.folder) + "/";
        for (auto& o : samples) {
            if (o.rel == s.rel) continue; const std::string on = lower(o.name), of = lower(o.folder); std::string kind;
            if (o.folder == s.folder && on.size() > base.size() && on.compare(0, base.size(), base) == 0) { for (auto& w : words(on.substr(base.size()))) { kind = stemKindOf(w); if (!kind.empty()) break; } }
            else if (of == pre + base + " stems" || of == pre + base + "_stems" || of == pre + base + " stem") { for (auto& w : words(on)) { kind = stemKindOf(w); if (!kind.empty()) break; } }
            if (!kind.empty()) r.push_back({ kind, o.rel });
        }
        std::sort(r.begin(), r.end(), [](const Stem& a, const Stem& b) { return a.kind != b.kind ? a.kind < b.kind : a.rel < b.rel; }); return r;
    }
    std::vector<std::pair<std::string, int>> typeCounts() const { return countBy([](const Sample& s) { return s.type.empty() ? std::string("unknown") : s.type; }); }
    std::vector<std::pair<std::string, int>> genreCounts() const { return countBy([](const Sample& s) { return s.genre; }); }
    std::vector<std::pair<std::string, int>> keyCounts() const { return countBy([](const Sample& s) { return s.key; }); }

    // Watch-folder helper: a cheap signature (audio file count and newest write time). The app polls it and calls rescanAll() when it changes.
    static std::string folderSignature(const std::string& dir, const std::atomic<bool>* stop = nullptr) {
        namespace fs = std::filesystem; std::error_code ec; size_t n = 0; long long newest = 0;
        for (fs::recursive_directory_iterator it(pathOf(dir), fs::directory_options::skip_permission_denied, ec), end; it != end && !ec && !stopped(stop); it.increment(ec)) {
            if (!it->is_regular_file(ec) || !isAudioFile(utf8(it->path().extension()))) continue; ++n;
            const long long t = (long long) it->last_write_time(ec).time_since_epoch().count(); if (t > newest) newest = t;
        }
        return std::to_string(n) + ":" + std::to_string(newest);
    }

private:
    template <class F> std::vector<std::pair<std::string, int>> countBy(F f) const {
        std::map<std::string, int> c; for (auto& s : samples) { const std::string k = f(s); if (!k.empty()) ++c[k]; }
        std::vector<std::pair<std::string, int>> v(c.begin(), c.end()); std::stable_sort(v.begin(), v.end(), [](auto& a, auto& b) { return a.second > b.second; }); return v;
    }
    std::vector<std::pair<std::string, std::string>> bankNames;      // canonical folder -> its name in the library
    std::string bankFor(const std::string& dir) {
        for (auto& b : bankNames) if (b.first == dir) return b.second;
        auto taken = [this](const std::string& n) { for (auto& b : bankNames) if (b.second == n) return true; return false; };
        std::string name = utf8(pathOf(dir).filename()); if (name.empty()) name = utf8(pathOf(dir).parent_path().filename()); if (name.empty()) name = "Samples";
        if (taken(name)) { const std::string up = utf8(pathOf(dir).parent_path().filename()); if (!up.empty()) name += " (" + up + ")"; const std::string base = name; for (int i = 2; taken(name); ++i) name = base + " " + std::to_string(i); }
        bankNames.push_back({ dir, name }); return name;
    }
    std::vector<Sample> collect(const std::string& dir, const std::string& bank, bool folderTags, const std::map<std::string, Sample>& old) const {
        namespace fs = std::filesystem; std::vector<Sample> out; const bool withBank = !bank.empty();
        // Folder by folder, so one that cannot be opened (no rights, a bad disk sector, deleted meanwhile) is skipped and the rest is still read.
        // Nobody knows beforehand how much there is, so the bar works like this: every folder gets an equal piece of the folder it is in. It never runs backwards.
        struct Job { fs::path dir; double piece; }; std::vector<Job> todo; todo.push_back({ pathOf(dir), 1.0 }); double done = 0;
        while (!todo.empty() && !stopped(stop)) {
          const Job job = std::move(todo.back()); todo.pop_back(); const fs::path& here = job.dir; const size_t before = todo.size();
          struct Tick { Progress* p; std::vector<Job>& todo; const double piece; const size_t before; double& done;
              ~Tick() { const size_t kids = todo.size() - before; const double each = piece / (double) (kids + 1); for (size_t i = before; i < todo.size(); ++i) todo[i].piece = each; done += each; if (p) { ++p->folders; p->part = p->base + p->share * done; } } } tick { progress, todo, job.piece, before, done };
           std::error_code ec; fs::directory_iterator it(here, ec), end; if (ec) { if (progress) ++progress->unread; continue; }
          for (; it != end && !stopped(stop); it.increment(ec)) {
            if (ec) { if (progress) ++progress->unread; break; }
            std::error_code fe; const std::string leaf = utf8(it->path().filename());
            if (it->is_directory(fe) && !it->is_symlink(fe)) {
                if (leaf == "__MACOSX" || leaf == "Removed by CATalog") continue; const std::string p = utf8(it->path()); bool own = false; for (auto& r : bankNames) own = own || (withBank && r.first == p);      // you added this one by itself: it is read there
                if (!own) todo.push_back({ it->path(), 0.0 }); continue;
            }
            if (!isAudioFile(utf8(it->path().extension())) || leaf.compare(0, 2, "._") == 0 || !it->is_regular_file(fe)) continue;      // "._kick.wav" is Mac clutter, not a sound
            if (progress) ++progress->found;
            Sample s; s.path = utf8(it->path()); const std::string rel = it->path().lexically_relative(pathOf(dir)).generic_u8string(); s.rel = withBank ? bank + "/" + rel : rel; s.bank = bank;
            s.name = utf8(it->path().stem()); const auto par = pathOf(s.rel).parent_path().generic_u8string(); s.folder = par == "." ? "" : par;
            { const auto sz = it->file_size(fe); s.bytes = fe ? 0.0 : (double) sz; if (progress) progress->bytes = progress->bytes.load() + s.bytes; }
            s.bpm = guessBpm(s.name); if (s.bpm == 0) s.bpm = guessBpm(s.folder); s.key = guessKey(s.name);
            s.type = guessType(s.name, s.folder); if (!s.type.empty()) s.typeSrc = "name"; s.genre = guessGenre(s.name, s.folder);
            auto o = old.find(s.rel);
            if (o != old.end()) {
                s.tags = o->second.tags; s.fav = o->second.fav; s.rating = o->second.rating; if (o->second.bpm > 0) s.bpm = o->second.bpm; if (!o->second.key.empty()) s.key = o->second.key;
                s.analysed = o->second.analysed; s.duration = o->second.duration;
                if (o->second.typeSrc == "user" || (o->second.typeSrc == "audio" && s.type.empty())) { s.type = o->second.type; s.typeSrc = o->second.typeSrc; }
            }
            else if (folderTags) { std::stringstream ss(s.folder); std::string p; while (std::getline(ss, p, '/')) { p = lower(p); p.erase(std::remove_if(p.begin(), p.end(), [](unsigned char c) { return !(std::isalnum(c) || c == ' ' || c == '-'); }), p.end()); if (!p.empty() && std::find(s.tags.begin(), s.tags.end(), p) == s.tags.end()) s.tags.push_back(p); } }
            out.push_back(std::move(s));
          }
          if (ec && progress) ++progress->unread;
        }
        std::sort(out.begin(), out.end(), [](const Sample& a, const Sample& b) { return a.rel < b.rel; }); return out;
    }
public:

    std::vector<const Sample*> find(const Query& q) const {
        std::vector<std::string> words; { std::stringstream ss(lower(q.text)); std::string w; while (ss >> w) words.push_back(w); }
        std::vector<const Sample*> r;
        for (const auto& s : samples) {
            if (!q.folder.empty() && !(s.folder == q.folder || s.folder.compare(0, q.folder.size() + 1, q.folder + "/") == 0)) continue;
            if (!q.type.empty() && (q.type == "unknown" ? !s.type.empty() : s.type != q.type)) continue;
            if (!q.genre.empty() && s.genre != q.genre) continue; if (!q.key.empty() && s.key != q.key) continue;
            if (q.favOnly && !s.fav) continue; if (s.rating < q.minRating) continue;
            if (q.bpmMin > 0 && s.bpm < q.bpmMin) continue; if (q.bpmMax > 0 && (s.bpm <= 0 || s.bpm > q.bpmMax)) continue;
            bool ok = true; for (const auto& t : q.tags) if (std::find(s.tags.begin(), s.tags.end(), lower(t)) == s.tags.end()) { ok = false; break; } if (!ok) continue;
            if (!words.empty()) { std::string hay = lower(s.name + " " + s.key + " " + s.folder + " " + (s.bpm > 0 ? std::to_string((int) s.bpm) : "") + " " + s.type + " " + s.genre); for (auto& t : s.tags) hay += " " + t; for (auto& w : words) if (hay.find(w) == std::string::npos) { ok = false; break; } if (!ok) continue; }
            r.push_back(&s);
        }
        auto byName = [](const Sample* a, const Sample* b) { return natural(a->name, b->name); };
        if (q.sort == "bpm") std::stable_sort(r.begin(), r.end(), [&](const Sample* a, const Sample* b) { return a->bpm != b->bpm ? a->bpm > b->bpm : byName(a, b); });
        else if (q.sort == "key") std::stable_sort(r.begin(), r.end(), [&](const Sample* a, const Sample* b) { return a->key != b->key ? a->key < b->key : byName(a, b); });
        else if (q.sort == "rating") std::stable_sort(r.begin(), r.end(), [&](const Sample* a, const Sample* b) { return a->rating != b->rating ? a->rating > b->rating : byName(a, b); });
        else if (q.sort == "size") std::stable_sort(r.begin(), r.end(), [&](const Sample* a, const Sample* b) { return a->bytes > b->bytes; });
        else std::stable_sort(r.begin(), r.end(), byName);
        return r;
    }
    // "kick 2" before "kick 10"; case-insensitive
    static bool natural(const std::string& a, const std::string& b) {
        size_t i = 0, j = 0;
        while (i < a.size() && j < b.size()) {
            if (std::isdigit((unsigned char) a[i]) && std::isdigit((unsigned char) b[j])) {
                size_t i2 = i, j2 = j; while (i2 < a.size() && std::isdigit((unsigned char) a[i2])) ++i2; while (j2 < b.size() && std::isdigit((unsigned char) b[j2])) ++j2;
                const unsigned long long x = std::strtoull(a.substr(i, i2 - i).c_str(), nullptr, 10), y = std::strtoull(b.substr(j, j2 - j).c_str(), nullptr, 10);
                if (x != y) return x < y; i = i2; j = j2;
            } else { const char x = (char) std::tolower((unsigned char) a[i]), y = (char) std::tolower((unsigned char) b[j]); if (x != y) return x < y; ++i; ++j; }
        }
        return a.size() - i < b.size() - j;
    }
    // folder -> number of samples in it and below it
    std::map<std::string, int> folderCounts() const {
        std::map<std::string, int> c; for (auto& s : samples) { std::string acc; std::stringstream ss(s.folder); std::string p; while (std::getline(ss, p, '/')) { acc = acc.empty() ? p : acc + "/" + p; ++c[acc]; } } return c;
    }
    // tag -> count, most used first
    std::vector<std::pair<std::string, int>> tagCounts() const {
        std::map<std::string, int> c; for (auto& s : samples) for (auto& t : s.tags) ++c[t];
        std::vector<std::pair<std::string, int>> v(c.begin(), c.end()); std::stable_sort(v.begin(), v.end(), [](auto& a, auto& b) { return a.second > b.second; }); return v;
    }
    Sample* byRel(const std::string& rel) { for (auto& s : samples) if (s.rel == rel) return &s; return nullptr; }
    static void addTag(Sample& s, std::string t) { t = lower(t); t.erase(std::remove_if(t.begin(), t.end(), [](unsigned char c) { return !(std::isalnum(c) || c == ' ' || c == '-'); }), t.end()); if (!t.empty() && std::find(s.tags.begin(), s.tags.end(), t) == s.tags.end()) s.tags.push_back(t); }
    static void setType(Sample& s, std::string t) { t = lower(t); if (t.empty()) { s.type.clear(); s.typeSrc.clear(); } else { s.type = t; s.typeSrc = "user"; } }
    static void removeTag(Sample& s, const std::string& t) { s.tags.erase(std::remove(s.tags.begin(), s.tags.end(), lower(t)), s.tags.end()); }

    // Your data only (not the audio): one line per sample, tab separated: rel, fav, rating, bpm, key, tags comma separated. Plain text, easy to back up and diff.
    // Lines for samples that are not in the library right now (an unplugged drive) are kept, so nothing you tagged is lost.
    bool saveMeta(const std::string& file) const {
        return writeSafely(file, [this](std::ostream& o) {
            o << "CATalog meta v1\n"; std::set<std::string> have;
            for (auto& s : samples) { have.insert(s.rel); if (s.tags.empty() && !s.fav && s.rating == 0 && s.typeSrc != "user") continue; o << s.rel << '\t' << (s.fav ? 1 : 0) << '\t' << s.rating << '\t' << s.bpm << '\t' << s.key << '\t'; for (size_t i = 0; i < s.tags.size(); ++i) o << (i ? "," : "") << s.tags[i]; o << '\t' << (s.typeSrc == "user" ? s.type : std::string()) << '\n'; }
            for (auto& k : away) if (!have.count(k.first)) o << k.second << '\n';
        });
    }
    // Applies saved data to the samples already scanned. Returns how many samples were touched.
    int loadMeta(const std::string& file) {
        std::ifstream in(pathOf(file)); if (!in) return 0; std::string line; std::getline(in, line); if (line != "CATalog meta v1") return 0; int n = 0; away.clear(); const auto at = index();
        while (std::getline(in, line)) {
            const auto f = fields(line); if (f.size() < 6) continue; const auto it = at.find(f[0]); if (it == at.end()) { away[f[0]] = line; continue; } Sample* s = &samples[it->second];
            s->fav = f[1] == "1"; s->rating = std::max(0, std::min(5, std::atoi(f[2].c_str()))); const double b = std::atof(f[3].c_str()); if (b > 0) s->bpm = b; if (!f[4].empty()) s->key = f[4];
            s->tags.clear(); std::stringstream ts(f[5]); std::string t; while (std::getline(ts, t, ',')) if (!t.empty()) s->tags.push_back(t); if (f.size() >= 7 && !f[6].empty()) { s->type = f[6]; s->typeSrc = "user"; }
            ++n;
        }
        return n;
    }
    // What the analysis heard, so a big library is only listened to once. A file that changed size is analysed again.
    bool saveAnalysis(const std::string& file) const {
        return writeSafely(file, [this](std::ostream& o) {
            o << "CATalog analysis v1\n"; std::set<std::string> have;
            for (auto& s : samples) { have.insert(s.rel); if (s.analysed) o << s.rel << '\t' << (long long) s.bytes << '\t' << s.duration << '\t' << s.bpm << '\t' << s.key << '\t' << (s.typeSrc == "audio" ? s.type : std::string()) << '\n'; }
            for (auto& k : heardAway) if (!have.count(k.first)) o << k.second << '\n';
        });
    }
    int loadAnalysis(const std::string& file) {
        std::ifstream in(pathOf(file)); if (!in) return 0; std::string line; std::getline(in, line); if (line != "CATalog analysis v1") return 0; int n = 0; heardAway.clear(); const auto at = index();
        while (std::getline(in, line)) {
            const auto f = fields(line); if (f.size() < 6) continue; const auto it = at.find(f[0]); if (it == at.end()) { heardAway[f[0]] = line; continue; } Sample& s = samples[it->second];
            if (s.analysed || std::atoll(f[1].c_str()) != (long long) s.bytes) continue; s.analysed = true; s.duration = std::atof(f[2].c_str());
            if (s.bpm == 0) s.bpm = std::atof(f[3].c_str()); if (s.key.empty()) s.key = f[4]; if (s.type.empty() && !f[5].empty()) { s.type = f[5]; s.typeSrc = "audio"; }
            ++n;
        }
        return n;
    }
    // A scan ran in the background on a copy: keep what you changed on screen meanwhile.
    void keepEditsFrom(const Library& live) {
        const auto at = live.index(); for (auto& s : samples) { const auto it = at.find(s.rel); if (it == at.end()) continue; const auto& l = live.samples[it->second]; if (l.path == s.path && l.bytes == s.bytes) s = l; }
        for (auto& k : live.away) away.insert(k); for (auto& k : live.heardAway) heardAway.insert(k);
    }
    std::unordered_map<std::string, size_t> index() const { std::unordered_map<std::string, size_t> m; m.reserve(samples.size() * 2); for (size_t i = 0; i < samples.size(); ++i) m.emplace(samples[i].rel, i); return m; }
private:
    std::map<std::string, std::string> away, heardAway;
    static std::vector<std::string> fields(const std::string& line) { std::vector<std::string> f; std::string cur; for (char c : line) { if (c == '\t') { f.push_back(cur); cur.clear(); } else if (c != '\r') cur += c; } f.push_back(cur); return f; }
    // Written beside the real file first and then moved over it, so a crash or a full disk never leaves half a file.
    template <class F> static bool writeSafely(const std::string& file, F f) {
        namespace fs = std::filesystem; const auto to = pathOf(file), tmp = pathOf(file + "." + std::to_string((unsigned long long) std::hash<const void*>()(&f) % 100000) + ".tmp"); std::error_code ec;
        { std::ofstream o(tmp, std::ios::trunc | std::ios::binary); if (!o) return false; f(o); o.flush(); if (!o) { o.close(); fs::remove(tmp, ec); return false; } }
        fs::rename(tmp, to, ec); if (ec) { fs::remove(tmp, ec); return false; } return true;
    }
};
}
