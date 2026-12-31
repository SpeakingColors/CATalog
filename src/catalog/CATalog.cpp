#include "CATalog.h"

namespace { juce::String stamp(const juce::File& f) { return juce::String(f.getLastModificationTime().toMilliseconds()) + "/" + juce::String(f.getSize()); }
double nowMs() { return juce::Time::getMillisecondCounterHiRes(); } constexpr double kLongest = 300.0; /* seconds of a file kept for the preview */ }

juce::String CATalogProcessor::stampOf(const char* name) { return stamp(dataFile(name)); }

CATalogProcessor::CATalogProcessor()
    : AudioProcessor(isEffect ? BusesProperties().withInput("Input", juce::AudioChannelSet::stereo(), true).withOutput("Output", juce::AudioChannelSet::stereo(), true)
                              : BusesProperties().withOutput("Output", juce::AudioChannelSet::stereo(), true))
{
    formats.registerBasicFormats();      // wav, aiff, flac, ogg, mp3 (JUCE_USE_MP3AUDIOFORMAT), plus m4a / aac / wma where the OS decoder exists
}
CATalogProcessor::~CATalogProcessor() { quit = true; ++loadId; loader.reset(); worker.reset(); if (heardUnsaved) library.saveAnalysis(dataFile("analysis.txt").getFullPathName().toStdString()); }

// ----- sound -----
void CATalogProcessor::prepareToPlay(double sr, int maxBlock) { player.prepare(sr); mix.setSize(2, std::max(64, maxBlock)); lastGain = -1.f; }

void CATalogProcessor::copyRecent(float* dst, int n) const
{
    n = std::min(n, ringSize); const int end = ringPos.load(); for (int i = 0; i < n; ++i) dst[i] = ring[(size_t) ((end - n + i + ringSize * 2) % ringSize)].load(std::memory_order_relaxed);
}

void CATalogProcessor::processBlock(juce::AudioBuffer<float>& buf, juce::MidiBuffer& midi)
{
    juce::ScopedNoDenormals nd; const int total = buf.getNumSamples(); if (! isEffect) buf.clear();
    if (auto* ph = getPlayHead()) if (auto pos = ph->getPosition()) if (auto b = pos->getBpm()) seenBpm.store(*b);
    double speed = std::pow(2.0, (double) pitchSt.load() / 12.0);
    if (syncOn.load() && sampleBpm.load() > 1.f && hostBpm.load() > 1.f) speed *= (double) hostBpm.load() / (double) sampleBpm.load();
    speed = juce::jlimit(0.25, 4.0, speed); rate.store(speed); if (total == 0 || mix.getNumSamples() == 0 || buf.getNumChannels() == 0) return;
    player.begin(); const float gain = juce::Decibels::decibelsToGain(volDb.load(), -60.f); if (lastGain < 0.f) lastGain = gain; const float step = (gain - lastGain) / (float) total;
    float l = 0.f, r = 0.f; int ringAt = ringPos.load(); auto ev = midi.cbegin(); auto* a = mix.getWritePointer(0); auto* b = mix.getWritePointer(1);
    for (int at = 0; at < total;)
    {
        int n = std::min(total - at, mix.getNumSamples());
        if (! isEffect) for (; ev != midi.cend(); ++ev)
        {
            const auto m = *ev; if (m.samplePosition > at) { n = std::min(n, m.samplePosition - at); break; }
            const auto msg = m.getMessage(); if (msg.isNoteOn()) player.noteOn(msg.getNoteNumber(), msg.getFloatVelocity()); else if (msg.isNoteOff()) player.noteOff(msg.getNoteNumber()); else if (msg.isAllNotesOff() || msg.isAllSoundOff()) player.allOff();
        }
        juce::FloatVectorOperations::clear(a, n); juce::FloatVectorOperations::clear(b, n); player.add(a, b, n, speed);
        for (int i = 0; i < n; ++i)
        {
            const float g = lastGain + step * (float) (at + i); a[i] *= g; b[i] *= g; l = std::max(l, std::fabs(a[i])); r = std::max(r, std::fabs(b[i]));      // a volume move glides, no clicks
            ring[(size_t) ringAt].store(0.5f * (a[i] + b[i]), std::memory_order_relaxed); if (++ringAt == ringSize) ringAt = 0;
        }
        buf.addFrom(0, at, a, n); if (buf.getNumChannels() > 1) buf.addFrom(1, at, b, n);      // the effect: your track, plus the preview while it plays
        at += n;
    }
    lastGain = gain; ringPos.store(ringAt); midi.clear();
    peakL.store(std::max(l, peakL.load() * 0.9f)); peakR.store(std::max(r, peakR.load() * 0.9f));
}

// ----- preview -----
void CATalogProcessor::select(const catalog::Sample& s, bool play)
{
    if (! loader) return; const int id = ++loadId; const juce::String path(s.path);
    loader->addJob([this, id, path, play]
    {
        if (id != loadId.load()) return;                              // you already clicked another one
        std::shared_ptr<Clip> c;
        if (auto r = reader(juce::File(path))) if (r->lengthInSamples > 0 && r->sampleRate > 0)
        {
            const int n = (int) std::min<juce::int64>(r->lengthInSamples, (juce::int64) (r->sampleRate * kLongest));
            c = std::make_shared<Clip>(); c->rate = r->sampleRate; c->audio.setSize(2, n); if (! r->read(&c->audio, 0, n, 0, true, true)) c.reset();
        }
        if (id != loadId.load()) return; player.setClip(c, play);
        const std::lock_guard<std::mutex> k(results); loaded = c; loadedPath = path; loadedNew = true;
    });
}
ClipPtr CATalogProcessor::takeLoaded(juce::String& path) { const std::lock_guard<std::mutex> k(results); loadedNew = false; path = loadedPath; return std::move(loaded); }

// ----- files: folders, tags, analysis -----
juce::File CATalogProcessor::dataFile(const char* name)
{
    return juce::File::getSpecialLocation(juce::File::userApplicationDataDirectory).getChildFile("Studio87").getChildFile("CATalog").getChildFile(name);
}
void CATalogProcessor::saveMeta() { const auto f = dataFile("meta.txt"); f.getParentDirectory().createDirectory(); library.saveMeta(f.getFullPathName().toStdString()); metaStamp = stamp(f); }
void CATalogProcessor::addRoot(const juce::File& f) { const auto p = f.getFullPathName().toStdString(); if (! p.empty() && std::find(wanted.begin(), wanted.end(), p) == wanted.end()) wanted.push_back(p); }
void CATalogProcessor::saveSettings() const
{
    juce::String t; for (auto& r : wanted) t << "root\t" << juce::String(r) << "\n"; if (watchFolder != juce::File()) t << "watch\t" << watchFolder.getFullPathName() << "\n";
    t << "look\t" << prefs.look << "\nbubbles\t" << (prefs.bubbles ? 1 : 0) << "\neco\t" << (prefs.eco ? 1 : 0) << "\ncollect\t" << (collect ? 1 : 0) << "\n";
    const auto f = dataFile("settings.txt"); f.getParentDirectory().createDirectory(); f.replaceWithText(t);
}
void CATalogProcessor::readSettings()
{
    const auto file = dataFile("settings.txt"); settingsStamp = stamp(file); juce::StringArray lines; lines.addLines(file.loadFileAsString());
    for (auto& l : lines) { const auto tab = l.indexOfChar('\t'); if (tab < 0) continue; const auto k = l.substring(0, tab), v = l.substring(tab + 1);
        if (k == "look") prefs.look = juce::jlimit(0, 3, v.getIntValue()); else if (k == "bubbles") prefs.bubbles = v.getIntValue() != 0; else if (k == "eco") prefs.eco = v.getIntValue() != 0;
        else if (k == "collect") { const bool on = v.getIntValue() != 0; if (on && ! collect) collectSince = juce::Time::getCurrentTime(); collect = on; }
        if (! juce::File::isAbsolutePath(v)) continue; if (k == "root") addRoot(juce::File(v)); else if (k == "watch") watchFolder = juce::File(v); }
}
void CATalogProcessor::open()
{
    if (opened) return; opened = true; library.stop = &quit; library.progress = &progress;
    const auto quiet = juce::ThreadPoolOptions().withThreadName("CATalog").withNumberOfThreads(1);
    worker = std::make_unique<juce::ThreadPool>(quiet.withDesiredThreadPriority(juce::Thread::Priority::low)); loader = std::make_unique<juce::ThreadPool>(quiet);
    readSettings(); poll(); if (! wanted.empty()) scan(false);
}
// Every way this can end says so on screen: silence looks like a broken button.
void CATalogProcessor::importFolder(const juce::File& dir)
{
    using L = catalog::Library; open(); readSettings();
    if (! dir.isDirectory()) { lastNote = { "CATalog cannot open this folder: " + dir.getFullPathName() + ". Is the drive connected? Inside a DAW from the app store, the DAW itself may not be allowed to see that drive.", true }; return; }
    if (! juce::DirectoryIterator(dir, false, "*", juce::File::findFilesAndDirectories).next()) { lastNote = { "\"" + dir.getFileName() + "\" is empty, or CATalog is not allowed to look inside it.", true }; return; }
    const auto path = L::canonical(dir.getFullPathName().toStdString());
    for (auto& r : wanted) if (const auto root = L::canonical(r); L::isInside(path, root) && juce::File(juce::String(r)).isDirectory())
    { lastNote = { path == root ? "\"" + dir.getFileName() + "\" is already in your library. Looking again for new sounds." : "\"" + dir.getFileName() + "\" is already in your library, inside \"" + juce::File(juce::String(r)).getFileName() + "\". Looking again for new sounds.", false }; scan(true); return; }
    addRoot(dir); saveSettings(); settingsStamp = stamp(dataFile("settings.txt")); lastNote = {}; adding = dir.getFileName(); countBefore = library.samples.size(); scan(false);
}
void CATalogProcessor::setWatchFolder(const juce::File& dir)
{
    using L = catalog::Library; open(); readSettings(); if (! dir.isDirectory()) { lastNote = { "CATalog cannot open this folder: " + dir.getFullPathName(), true }; return; }
    watchFolder = dir; watchSig.clear(); bool known = false; const auto path = L::canonical(dir.getFullPathName().toStdString()); for (auto& r : wanted) known = known || L::isInside(path, L::canonical(r));
    if (! known) addRoot(dir);      // inside a folder you already have: just watch it
    saveSettings(); settingsStamp = stamp(dataFile("settings.txt")); scan(false); nextWatch = 0;
}

// Reads the folders on a copy of the library, off the screen's thread. poll() swaps it in when it is ready.
void CATalogProcessor::scan(bool lookAgain)
{
    if (scans.load() == 0) { progress.found = 0; progress.unread = 0; } ++scans; auto copy = std::make_shared<catalog::Library>(library); auto roots = wanted; const auto meta = dataFile("meta.txt").getFullPathName().toStdString(), ears = dataFile("analysis.txt").getFullPathName().toStdString();
    worker->addJob([this, copy, roots, lookAgain, meta, ears]
    {
        auto& lib = *copy;
        try { lib.announce(roots); if (lookAgain) lib.rescanAll(); for (auto& r : roots) if (! quit.load()) { if (std::find(lib.roots.begin(), lib.roots.end(), catalog::Library::canonical(r)) == lib.roots.end()) lib.importFolder(r); } if (! quit.load()) { lib.loadMeta(meta); lib.loadAnalysis(ears); } } catch (...) {}      // a folder that disappears half way: keep what was read
        if (! quit.load()) { const std::lock_guard<std::mutex> k(results); scanned = std::make_unique<catalog::Library>(std::move(lib)); } --scans;
    });
}
void CATalogProcessor::analyseSome()
{
    std::vector<std::pair<std::string, std::string>> todo; for (auto& s : library.samples) if (! s.analysed) { todo.push_back({ s.rel, s.path }); if (todo.size() >= 16) break; } if (todo.empty()) return;
    analysing = true;
    worker->addJob([this, todo]
    {
        for (auto& t : todo)
        {
            if (quit.load()) break; Heard h { t.first, {} };
            try
            {
                if (auto r = reader(juce::File(juce::String(t.second)))) if (r->lengthInSamples > 0 && r->sampleRate > 0)
                {
                    const int n = (int) std::min<juce::int64>(r->lengthInSamples, (juce::int64) (r->sampleRate * 40.0));         // the first 40 seconds are enough
                    juce::AudioBuffer<float> buf((int) r->numChannels, n); r->read(buf.getArrayOfWritePointers(), buf.getNumChannels(), 0, n);
                    std::vector<float> mono((size_t) n, 0.f); for (int c = 0; c < buf.getNumChannels(); ++c) { const float* p = buf.getReadPointer(c); for (int i = 0; i < n; ++i) mono[(size_t) i] += p[i] / (float) buf.getNumChannels(); }
                    h.info = catalog::analyse(mono, r->sampleRate); h.info.duration = (double) r->lengthInSamples / r->sampleRate;
                }
            }
            catch (...) {}
            const std::lock_guard<std::mutex> k(results); heard.push_back(std::move(h));
        }
        analysing = false;
    });
}
bool CATalogProcessor::poll()
{
    if (! opened) return false; bool changed = false; const auto t = (juce::int64) nowMs(); player.tidy();
    if (projectFolder.exchange(false)) { juce::StringArray f; { const std::lock_guard<std::mutex> k(results); f.swapWith(fromProject); } const auto before = wanted.size(); for (auto& p : f) addRoot(juce::File(p)); if (wanted.size() != before) scan(false); }
    std::unique_ptr<catalog::Library> lib; std::vector<Heard> ears; std::string sig; bool gotSig = false;
    { const std::lock_guard<std::mutex> k(results); lib = std::move(scanned); ears.swap(heard); if (sigReady) { sig = newSig; gotSig = true; sigReady = false; } }
    if (lib)
    {
        lib->keepEditsFrom(library); library = std::move(*lib); changed = swapped = true;
        if (adding.isNotEmpty() && ! scanning())
        {
            const auto now = library.samples.size(); const int added = now > countBefore ? (int) (now - countBefore) : 0, un = progress.unread.load();
            lastNote = added > 0 ? Note { "Added " + juce::String(added) + " sounds from \"" + adding + "\"." + (un > 0 ? " " + juce::String(un) + (un == 1 ? " folder" : " folders") + " could not be read and were skipped." : juce::String()), un > 0 }
                                 : Note { "No sounds found in \"" + adding + "\". CATalog reads wav, aiff, flac, mp3, ogg, m4a and more, but not inside zip or rar files.", true };
            adding.clear();
        }
    }
    for (auto& h : ears) if (auto* s = library.byRel(h.rel)) { if (h.info.ok) catalog::Library::applyAnalysis(*s, h.info); s->analysed = true; if (s->duration <= 0) s->duration = h.info.duration; changed = heardUnsaved = true; }      // unreadable files count as done, so they are not tried again and again
    if (heardUnsaved && ((ears.empty() && ! analysing.load()) || t > nextHeardSave)) { nextHeardSave = t + 30000; heardUnsaved = false; dataFile("x").getParentDirectory().createDirectory(); library.saveAnalysis(dataFile("analysis.txt").getFullPathName().toStdString()); }
    if (gotSig) { if (! watchSig.empty() && sig != watchSig) scan(true); watchSig = sig; }
    if (! scanning() && ! analysing.load()) analyseSome();
    if (collect && t > nextCollect)      // a rename on the same drive is instant; on another drive the file is copied first
    {
        nextCollect = t + 2000; if (const auto got = collector.look(splice::downloads(), watchFolder, collectSince); ! got.isEmpty()) { collectedCount += got.size(); lastNote = { got.size() == 1 ? "From Splice: \"" + got[0] + "\" is in your library." : "From Splice: " + juce::String(got.size()) + " new sounds are in your library.", false }; scan(true); changed = true; }
    }
    if (t > nextWatch && ! watching.load() && watchFolder != juce::File())
    {
        nextWatch = t + 5000; watching = true; const auto dir = watchFolder.getFullPathName().toStdString();
        worker->addJob([this, dir] { std::string s; try { s = catalog::Library::folderSignature(dir, &quit); } catch (...) {} { const std::lock_guard<std::mutex> k(results); newSig = s; sigReady = ! s.empty(); } watching = false; });
    }
    if (t > nextShared)      // a second CATalog (say one on a track and one on the master) changed a tag or added a folder
    {
        nextShared = t + 1000; const auto m = dataFile("meta.txt"); const auto mt = stamp(m); if (mt != metaStamp && ! scanning()) { if (metaStamp.isNotEmpty()) { library.loadMeta(m.getFullPathName().toStdString()); changed = true; } metaStamp = mt; }
        if (stamp(dataFile("settings.txt")) != settingsStamp) { const auto before = wanted.size(); readSettings(); if (wanted.size() != before) scan(false); }
    }
    return changed;
}
void CATalogProcessor::setCollect(bool on)
{
    open(); readSettings(); collect = on && watchFolder.isDirectory(); collectSince = juce::Time::getCurrentTime(); collector.seen.clear(); collectedCount = 0; saveSettings(); settingsStamp = stampOf("settings.txt");
    if (on && ! collect) lastNote = { "Choose the Splice save folder first: that is where your downloads go.", true };
}
bool CATalogProcessor::openSplice() const
{
   #if JUCE_WINDOWS
    for (auto base : { juce::File::getSpecialLocation(juce::File::userApplicationDataDirectory).getParentDirectory().getChildFile("Local/Programs/Splice/Splice.exe"), juce::File("C:/Program Files/Splice/Splice.exe") }) if (base.existsAsFile()) return base.startAsProcess();
   #elif JUCE_MAC
    if (juce::File("/Applications/Splice.app").exists()) return juce::File("/Applications/Splice.app").startAsProcess();
   #endif
    return splice::openSite();          // not installed: the site in a window of its own; you sign in there yourself
}

// ----- what the DAW saves with your project -----
void CATalogProcessor::getStateInformation(juce::MemoryBlock& dest)
{
    juce::MemoryOutputStream m(dest, false); juce::String dir; if (! wanted.empty()) dir = juce::String(wanted.back()); else { const std::lock_guard<std::mutex> k(results); dir = fromProject[0]; } m.writeString(dir);
    m.writeInt(2); m.writeFloat(pitchSt); m.writeFloat(volDb); m.writeFloat(hostBpm); m.writeBool(syncOn); m.writeBool(player.loop); m.writeBool(autoPlay);
}
void CATalogProcessor::setStateInformation(const void* d, int n)
{
    if (d == nullptr || n <= 0) return; juce::MemoryInputStream m(d, (size_t) n, false); const auto dir = m.readString();
    if (juce::File::isAbsolutePath(dir)) { const std::lock_guard<std::mutex> k(results); fromProject.addIfNotAlreadyThere(dir); projectFolder = true; }      // read when the window opens, never here
    if (m.getNumBytesRemaining() < 19 || m.readInt() != 2) return;
    auto num = [&m](float lo, float hi, float d0) { const float v = m.readFloat(); return std::isfinite(v) ? juce::jlimit(lo, hi, v) : d0; };
    pitchSt = num(-12.f, 12.f, 0.f); volDb = num(-24.f, 6.f, 0.f); hostBpm = num(60.f, 200.f, 128.f); syncOn = m.readBool(); player.loop = m.readBool(); autoPlay = m.readBool();
}
