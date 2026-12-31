// Splice, the way its terms allow it: their site is never wrapped inside our window. It opens in a window of its own (your browser without
// tabs and address bar, signed in as you already are), and the sounds you download there are brought into the folder you chose.
#pragma once
#include <juce_core/juce_core.h>
#include <map>

namespace splice
{
using juce::File; using juce::String;
inline const char* site() { return "https://splice.com/sounds"; }

// The browser you use, if it can open a page as its own window. Returns program + arguments, empty if not.
inline juce::StringArray appWindow(const String& desktopId, const String& path, const String& url)
{
    const String id = desktopId.trim().upToLastOccurrenceOf(".desktop", false, false);
    static const juce::StringArray flat { "com.brave.Browser", "com.google.Chrome", "org.chromium.Chromium", "com.microsoft.Edge", "com.vivaldi.Vivaldi", "io.github.ungoogled_software.ungoogled_chromium" };
    static const juce::StringArray native { "brave-browser", "google-chrome", "google-chrome-stable", "chromium", "chromium-browser", "microsoft-edge", "microsoft-edge-stable", "vivaldi", "vivaldi-stable", "brave" };
    auto find = [&path](const String& name) { for (auto& d : juce::StringArray::fromTokens(path, ":", "")) if (File::isAbsolutePath(d)) if (const auto f = File(d).getChildFile(name); f.existsAsFile()) return f.getFullPathName(); return String(); };
    if (flat.contains(id)) { if (const auto f = find("flatpak"); f.isNotEmpty()) return { f, "run", id, "--app=" + url }; }
    else if (native.contains(id)) if (const auto f = find(id); f.isNotEmpty()) return { f, "--app=" + url };
    return {};
}
inline bool openSite()
{
   #if JUCE_LINUX
    if (! File("/.flatpak-info").exists())      // inside a Flatpak DAW other programs cannot be started: the desktop opens the page there
    {
        juce::ChildProcess q; String id; if (q.start(juce::StringArray { "xdg-settings", "get", "default-web-browser" })) { q.waitForProcessToFinish(1500); id = q.readAllProcessOutput(); }
        const auto cmd = appWindow(id, juce::SystemStats::getEnvironmentVariable("PATH", "/usr/local/bin:/usr/bin:/bin"), site());
        if (! cmd.isEmpty()) { auto rest = cmd; rest.remove(0); for (auto& a : rest) a = a.quoted(); if (File(cmd[0]).startAsProcess(rest.joinIntoString(" "))) return true; }
    }
   #endif
    return juce::URL(site()).launchInDefaultBrowser();
}
// Your downloads folder, also when it has another name in your language.
inline File downloads()
{
    const auto home = File::getSpecialLocation(File::userHomeDirectory);
   #if JUCE_LINUX
    juce::StringArray l; l.addLines(home.getChildFile(".config/user-dirs.dirs").loadFileAsString());
    for (auto& x : l) if (x.trim().startsWith("XDG_DOWNLOAD_DIR=")) { const auto v = x.fromFirstOccurrenceOf("=", false, false).trim().unquoted().replace("$HOME", home.getFullPathName()); if (File::isAbsolutePath(v) && File(v) != home && File(v).isDirectory()) return File(v); }
   #endif
    return home.getChildFile("Downloads");
}
// Moves sounds that arrived in the downloads folder since `since` into `to`. A file is taken on the second look at the same size, so never half a download.
// Only sound files directly in the folder; nothing is ever overwritten. Returns the names moved.
struct Collector
{
    std::map<String, juce::int64> seen;
    juce::StringArray look(const File& from, const File& to, juce::Time since)
    {
        juce::StringArray done; if (! from.isDirectory() || ! to.isDirectory() || from == to) return done; std::map<String, juce::int64> next;
        for (const auto& e : juce::RangedDirectoryIterator(from, false, "*.wav;*.aif;*.aiff;*.mp3;*.flac;*.mid", File::findFiles | File::ignoreHiddenFiles))
        {
            const auto f = e.getFile(); const auto size = f.getSize(); if (size <= 0 || f.getLastModificationTime() < since - juce::RelativeTime::seconds(1.5)) continue;      // file times can be whole seconds
            const auto name = f.getFileName(); bool busy = false; for (auto* x : { ".part", ".crdownload" }) busy = busy || File(f.getFullPathName() + x).exists(); const auto it = seen.find(name);
            if (busy || it == seen.end() || it->second != size) { next[name] = size; continue; }
            if (f.moveFileTo(to.getNonexistentChildFile(f.getFileNameWithoutExtension(), f.getFileExtension(), true))) done.add(name); else next[name] = size;
        }
        seen = std::move(next); return done;
    }
};
}
