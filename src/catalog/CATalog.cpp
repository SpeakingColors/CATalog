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
CATalogProcessor::~CATalogProcessor() { quit = dblStop = true; ++loadId; loader.reset(); listeners.reset(); painter.reset(); doubler.reset(); worker.reset(); if (heardUnsaved) library.saveAnalysis(dataFile("analysis.txt").getFullPathName().toStdString()); }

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
    for (auto& r : projectDirs) t << "projects\t" << juce::String(r) << "\n";
    t << "look\t" << prefs.look << "\nbubbles\t" << (prefs.bubbles ? 1 : 0) << "\neco\t" << (prefs.eco ? 1 : 0) << "\n";
    const auto f = dataFile("settings.txt"); f.getParentDirectory().createDirectory(); f.replaceWithText(t);
}
void CATalogProcessor::readSettings()
{
    const auto file = dataFile("settings.txt"); settingsStamp = stamp(file); juce::StringArray lines; lines.addLines(file.loadFileAsString());
    for (auto& l : lines) { const auto tab = l.indexOfChar('\t'); if (tab < 0) continue; const auto k = l.substring(0, tab), v = l.substring(tab + 1);
        if (k == "look") prefs.look = juce::jlimit(0, 3, v.getIntValue()); else if (k == "bubbles") prefs.bubbles = v.getIntValue() != 0; else if (k == "eco") prefs.eco = v.getIntValue() != 0;
        if (! juce::File::isAbsolutePath(v)) continue; if (k == "root") addRoot(juce::File(v)); else if (k == "projects") { const auto q = v.toStdString(); if (std::find(projectDirs.begin(), projectDirs.end(), q) == projectDirs.end()) projectDirs.push_back(q); } else if (k == "watch") watchFolder = juce::File(v); }
}
void CATalogProcessor::open()
{
    if (opened) return; opened = true; library.stop = &quit; library.progress = &progress;
    const auto quiet = juce::ThreadPoolOptions().withThreadName("CATalog").withNumberOfThreads(1);
    worker = std::make_unique<juce::ThreadPool>(quiet.withDesiredThreadPriority(juce::Thread::Priority::low)); loader = std::make_unique<juce::ThreadPool>(quiet);
    listeners = std::make_unique<juce::ThreadPool>(quiet.withNumberOfThreads(juce::jlimit(1, 3, juce::SystemStats::getNumCpus() / 3)).withDesiredThreadPriority(juce::Thread::Priority::low));
    doubler = std::make_unique<juce::ThreadPool>(quiet.withDesiredThreadPriority(juce::Thread::Priority::low)); painter = std::make_unique<juce::ThreadPool>(quiet.withDesiredThreadPriority(juce::Thread::Priority::low)); readGone();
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
// Reads the folders on a copy of the library, off the screen's thread. poll() swaps it in when it is ready.
void CATalogProcessor::scan(bool lookAgain)
{
    if (scans.load() == 0) { progress.reset(); readEta.reset(); } ++scans; auto copy = std::make_shared<catalog::Library>(library); auto roots = wanted; const auto meta = dataFile("meta.txt").getFullPathName().toStdString(), ears = dataFile("analysis.txt").getFullPathName().toStdString();
    worker->addJob([this, copy, roots, lookAgain, meta, ears]
    {
        auto& lib = *copy;
        try { lib.announce(roots); std::vector<std::string> fresh; for (auto& r : roots) if (std::find(lib.roots.begin(), lib.roots.end(), catalog::Library::canonical(r)) == lib.roots.end() && juce::File(juce::String(r)).isDirectory()) fresh.push_back(r);
            const double pieces = (double) juce::jmax((size_t) 1, fresh.size() + (lookAgain ? lib.roots.size() : 0)); progress.share = 1.0 / pieces; if (lookAgain) lib.rescanAll(); int nth = lookAgain ? (int) lib.roots.size() : 0;
            for (auto& r : fresh) if (! quit.load()) { progress.base = nth++ / pieces; if (std::find(lib.roots.begin(), lib.roots.end(), catalog::Library::canonical(r)) == lib.roots.end()) lib.importFolder(r); } if (! quit.load()) { lib.loadMeta(meta); lib.loadAnalysis(ears); } } catch (...) {}      // a folder that disappears half way: keep what was read
        if (! quit.load()) { const std::lock_guard<std::mutex> k(results); scanned = std::make_unique<catalog::Library>(std::move(lib)); } --scans;
    });
}
void CATalogProcessor::countHeard()      // a new library: start the counting again
{
    ++generation; nextToHear = 0; heardCount = 0; heardBytes = allBytes = 0; hearEta.reset(); for (auto& s : library.samples) { allBytes += s.bytes; if (s.analysed) { ++heardCount; heardBytes += s.bytes; } }
}
CATalogProcessor::Busy CATalogProcessor::busy()
{
    Busy b; const double now = nowMs() * 0.001;
    if (scanning()) { b.on = b.reading = true; b.done = progress.found; b.bytes = progress.bytes; b.folders = progress.folders; b.part = juce::jlimit(0.0, 1.0, progress.part.load()); readEta.update(now, b.part); b.left = readEta.left(); return b; }
    b.total = (long long) library.samples.size(); b.done = heardCount; b.bytes = heardBytes; b.totalBytes = allBytes; if (b.total == 0 || b.done >= b.total) return b;
    b.on = true; b.part = (double) b.done / (double) b.total; hearEta.update(now, b.part); b.left = hearEta.left(); return b;
}
// Listens to the next sounds in the background, on a few quiet threads.
void CATalogProcessor::analyseSome()
{
    auto& all = library.samples; const int gen = generation;
    for (int job = 0; job < listeners->getNumThreads(); ++job)
    {
        std::vector<std::pair<size_t, std::string>> todo; for (; nextToHear < all.size() && todo.size() < 24; ++nextToHear) if (! all[nextToHear].analysed) todo.push_back({ nextToHear, all[nextToHear].path }); if (todo.empty()) return;
        ++analysing;
        listeners->addJob([this, todo, gen]
        {
            for (auto& t : todo)
            {
                if (quit.load()) break; Heard h { t.first, gen, {} };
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
            --analysing;
        });
    }
}
bool CATalogProcessor::poll()
{
    if (! opened) return false; bool changed = false; const auto t = (juce::int64) nowMs(); player.tidy();
    if (projectFolder.exchange(false)) { juce::StringArray f; { const std::lock_guard<std::mutex> k(results); f.swapWith(fromProject); } const auto before = wanted.size(); for (auto& p : f) addRoot(juce::File(p)); if (wanted.size() != before) scan(false); }
    std::unique_ptr<DblDone> dd; { const std::lock_guard<std::mutex> k(results); dd = std::move(dblDone); for (auto& w : wavesDone) waves[w.first] = std::move(w.second); wavesDone.clear(); }
    if (dd) { dblOn = false; doublesNote = dd->note; doublesBad = dd->bad; if (dd->found) { dbl = std::move(dd->d); doubles = std::move(dd->r); } if (dd->moved) { gone = dd->gone; scan(true); } ++doublesCount; if (dd->again && dbl) findDoubles(); }
    if (songsNew && ! songsOpen && dbl && ! dblOn.load()) findDoubles();      // folders with songs were added or taken off
    std::unique_ptr<catalog::Library> lib; std::vector<Heard> ears; std::string sig; bool gotSig = false;
    { const std::lock_guard<std::mutex> k(results); lib = std::move(scanned); ears.swap(heard); if (sigReady) { sig = newSig; gotSig = true; sigReady = false; } }
    if (lib)
    {
        lib->keepEditsFrom(library); library = std::move(*lib); changed = swapped = true; countHeard();
        if (adding.isNotEmpty() && ! scanning())
        {
            const auto now = library.samples.size(); const int added = now > countBefore ? (int) (now - countBefore) : 0, un = progress.unread.load();
            lastNote = added > 0 ? Note { "Added " + juce::String(countWords(added)) + " sounds from \"" + adding + "\"." + (un > 0 ? " " + juce::String(un) + (un == 1 ? " folder" : " folders") + " could not be read and were skipped." : juce::String()), un > 0 }
                                 : Note { "No sounds found in \"" + adding + "\". CATalog reads wav, aiff, flac, mp3, ogg, m4a and more, but not inside zip or rar files.", true };
            adding.clear();
        }
    }
    for (auto& h : ears) if (h.gen == generation && h.at < library.samples.size()) { auto* s = &library.samples[h.at]; if (! s->analysed) { ++heardCount; heardBytes += s->bytes; } if (h.info.ok) catalog::Library::applyAnalysis(*s, h.info); s->analysed = true; if (s->duration <= 0) s->duration = h.info.duration; changed = heardUnsaved = true; }      // unreadable files count as done, so they are not tried again and again
    if (heardUnsaved && ((ears.empty() && analysing.load() == 0) || t > nextHeardSave)) { nextHeardSave = t + 30000; heardUnsaved = false; dataFile("x").getParentDirectory().createDirectory(); library.saveAnalysis(dataFile("analysis.txt").getFullPathName().toStdString()); }
    if (gotSig) { if (! watchSig.empty() && sig != watchSig) scan(true); watchSig = sig; }
    if (! scanning() && analysing.load() == 0) analyseSome();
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
// ----- doubles -----
void CATalogProcessor::work(std::function<std::unique_ptr<DblDone>()> f)
{
    if (! doubler || dblOn.exchange(true)) return; dblStop = false; doublesNote.clear(); dblEta.reset(); dblEtaStep = -1;
    doubler->addJob([this, f] { std::unique_ptr<DblDone> d; try { d = f(); } catch (...) {} if (! d) { d = std::make_unique<DblDone>(); d->bad = true; d->note = "Something went wrong. Nothing was changed by this step."; } dblNow = nullptr; const std::lock_guard<std::mutex> k(results); dblDone = std::move(d); });
}
CATalogProcessor::Work CATalogProcessor::doublesWork()
{
    Work w; w.on = dblOn.load(); if (! w.on) return w; const int step = dblStep.load(); w.part = dblPart.load(); if (step != dblEtaStep) { dblEta.reset(); dblEtaStep = step; }
    const std::lock_guard<std::mutex> k(results); auto* d = dblNow.load(); const auto n = d ? juce::String(countWords(d->progress.done.load())) : juce::String(); if (d && step == 1) w.part = d->progress.part.load(); dblEta.update(nowMs() * 0.001, w.part);
    const auto pct = juce::String(juce::jlimit(0, 99, (int) (w.part * 100))) + " %", left = juce::String(Eta::words(dblEta.left()));
    w.text = step == 0 ? "Looking at your files: " + n : step == 1 ? "Comparing what is in them: " + pct + "   |   " + juce::String(sizeWords(d ? d->progress.bytes.load() : 0.0)) + "   |   " + left : step == 2 ? "Reading your projects: " + pct + "   |   " + left : step == 3 ? "Making the list" : "Moving"; if (step != 1 && step != 2) w.part = -1; return w;
}
// The text inside a project file. Ableton packs it with gzip, Studio One and DAWproject with zip, the others are plain or binary.
static void namesFrom(const juce::File& f, std::set<std::string>& out)
{
    juce::FileInputStream in(f); if (! in.openedOk()) throw std::runtime_error("closed"); char m[2] = {}; in.read(m, 2); in.setPosition(0); static constexpr juce::int64 most = 600ll << 20;
    auto take = [&out](juce::InputStream& s, bool wide) { juce::MemoryBlock b; s.readIntoMemoryBlock(b, (juce::pointer_sized_int) most); if (b.isEmpty()) throw std::runtime_error("empty"); catalog::soundNamesIn(std::string((const char*) b.getData(), b.getSize()), out, wide); };
    if (m[0] == '\x1f' && m[1] == '\x8b') { juce::GZIPDecompressorInputStream z(&in, false, juce::GZIPDecompressorInputStream::gzipFormat); take(z, false); }
    else if (m[0] == 'P' && m[1] == 'K') { juce::ZipFile z(f); for (int i = 0; i < z.getNumEntries(); ++i) { auto* e = z.getEntry(i); if (e->uncompressedSize <= 0 || e->uncompressedSize > (300 << 20) || catalog::isAudioFile(juce::File::createFileWithoutCheckingPath("/" + e->filename).getFileExtension().toStdString())) continue; if (std::unique_ptr<juce::InputStream> s { z.createStreamForEntry(i) }) take(*s, false); } }
    else take(in, true);
}
void CATalogProcessor::findDoubles()
{
    if (dblOn.load()) return; songsNew = false;
    std::vector<std::string> roots; for (auto& r : wanted) if (juce::File(juce::String(r)).isDirectory()) roots.push_back(r); if (roots.empty()) { doublesNote = "Import a folder with sounds first (Library tab)."; doublesBad = true; ++doublesCount; return; }
    auto dirs = projectDirs; const auto cache = dataFile("compared.txt");
    work([this, roots, dirs, cache]
    {
        auto out = std::make_unique<DblDone>(); auto d = std::make_unique<catalog::Doubles>(); d->stop = &dblStop; dblStep = 0; { const std::lock_guard<std::mutex> k(results); dblNow = d.get(); }
        struct Clear { CATalogProcessor& p; ~Clear() { const std::lock_guard<std::mutex> k(p.results); p.dblNow = nullptr; } } clear { *this };      // the screen never looks at an object that is gone
        std::map<std::string, std::string> known; { std::ifstream in(catalog::pathOf(cache.getFullPathName().toStdString())); for (std::string l; std::getline(in, l);) { const auto t = l.rfind('\t'); if (t != std::string::npos) known[l.substr(0, t)] = l.substr(t + 1); } }
        d->walk(roots); dblStep = 1; d->compare(known, juce::jlimit(1, 4, juce::SystemStats::getNumCpus() / 3));
        { cache.getParentDirectory().createDirectory(); juce::TemporaryFile t(cache); { std::ofstream o(catalog::pathOf(t.getFile().getFullPathName().toStdString()), std::ios::binary); for (auto& k : known) if (k.first.find('\n') == std::string::npos) o << k.first << '\t' << k.second << '\n'; } t.overwriteTargetFileWithTemporary(); }
        std::vector<std::pair<std::string, bool>> todo; std::set<std::string> seen; for (auto& f : d->files) if (catalog::Doubles::isProject(f.path) && seen.insert(f.path).second) todo.push_back({ f.path, true });
        for (auto& p : dirs) for (auto& f : catalog::Doubles::projectsIn(p, &dblStop)) if (seen.insert(f).second) todo.push_back({ f, false });
        dblStep = 2; dblPart = 0; size_t n = 0; for (auto& p : todo) { if (dblStop.load()) break; std::set<std::string> names; try { namesFrom(juce::File(juce::String(p.first)), names); } catch (...) { ++d->unread; } d->use(p.first, p.second, names); dblPart = (double) ++n / (double) todo.size(); }
        if (! dblStop.load()) { dblStep = 3; out->r = d->groups(); } if (dblStop.load()) { out->note = "Stopped. What was compared is remembered, so the next time is quicker."; return out; }
        out->d = std::move(d); out->found = true; return out;
    });
}
// The songs are read again when the list is closed, or when the reading that is going on is done: several folders in a row are read once, and none is forgotten.
void CATalogProcessor::addProjectFolder(const juce::File& f) { const auto p = f.getFullPathName().toStdString(); if (! f.isDirectory() || std::find(projectDirs.begin(), projectDirs.end(), p) != projectDirs.end()) return; projectDirs.push_back(p); songsNew = true; savePrefs(); ++doublesCount; }
void CATalogProcessor::removeProjectFolder(const std::string& p) { const auto i = std::find(projectDirs.begin(), projectDirs.end(), p); if (i == projectDirs.end()) return; projectDirs.erase(i); songsNew = true; savePrefs(); ++doublesCount; }
juce::StringArray CATalogProcessor::projectsAway() { const auto t = nowMs(); if (awayFor != projectDirs || t - awayAt > 3000.0) { away.clear(); for (auto& p : projectDirs) if (! juce::File(juce::String(p)).isDirectory()) away.add(juce::String(p)); awayFor = projectDirs; awayAt = t; } return away; }
// "Removed by CATalog" sits next to your sample folder, or inside it when nothing can be made there (the top of a drive). Always the same drive, so a move takes no time and no space.
juce::File CATalogProcessor::binFor(const juce::File& f) const
{
    for (auto& r : wanted) { const juce::File root { juce::String(catalog::Library::canonical(r)) }; if (! f.isAChildOf(root)) continue; for (auto& at : { root.getParentDirectory(), root }) { const auto b = at.getChildFile(catalog::Doubles::kBin); if ((b.isDirectory() || b.createDirectory().wasOk()) && b.hasWriteAccess() && b.getVolumeSerialNumber() == root.getVolumeSerialNumber()) return b.getChildFile(root.getFileName()).getChildFile(f.getRelativePathFrom(root)); } } return {};
}
static bool moveThing(const juce::File& a, const juce::File& b) { if (b.exists() || ! b.getParentDirectory().createDirectory().wasOk()) return false; std::error_code ec; std::filesystem::rename(catalog::pathOf(a.getFullPathName().toStdString()), catalog::pathOf(b.getFullPathName().toStdString()), ec); return ! ec; }      // a rename only: never a copy that could stop half way
void CATalogProcessor::moveOut(bool folders)
{
    if (! dbl || dblOn.load()) return; markAgain(); std::vector<Gone> go; auto& list = folders ? doubles.folders : doubles.sounds;
    for (auto& g : list) { juce::String kept; for (auto& c : g.copies) if (c.keep && kept.isEmpty()) kept = juce::String(c.path); for (auto& c : g.copies) if (! c.keep) { const juce::File f { juce::String(c.path) }; go.push_back({ f.getFullPathName(), binFor(f).getFullPathName(), kept, g.bytes }); } } if (go.empty()) return;
    auto before = gone; dblStep = 4; auto* d = dbl.get();
    work([this, go, before, d]      // d stays alive: dbl is only replaced by poll(), after this work is done
    {
        auto out = std::make_unique<DblDone>(); out->moved = out->again = true; out->gone = before; std::vector<std::string> all; for (auto& g : go) all.push_back(g.from.toStdString()); double won = 0; int done = 0;
        if (! d->stillSafe(all)) { out->bad = true; out->moved = false; out->note = "Your folders changed since CATalog compared them, so nothing was moved. Looking again now."; return out; }
        for (auto& g : go) { if (quit.load()) break; if (g.to.isEmpty()) continue; juce::File to(g.to); for (int n = 2; to.exists(); ++n) to = juce::File(g.to + " (" + juce::String(n) + ")"); auto x = g; x.to = to.getFullPathName(); out->gone.push_back(x); saveGone(out->gone); if (moveThing(juce::File(g.from), to)) { ++done; won += g.bytes; } else out->gone.pop_back(); }
        saveGone(out->gone); out->bad = done < (int) go.size(); out->note = "Moved " + juce::String(done) + (done == 1 ? " copy, " : " copies, ") + juce::String(sizeWords(won)) + ". Nothing is deleted: see Removed." + (out->bad ? " " + juce::String((int) go.size() - done) + " could not be moved and stayed where they were." : juce::String()); return out;
    });
}
void CATalogProcessor::putBack(int which)
{
    auto list = gone; dblStep = 4; work([this, list, which]
    {
        auto out = std::make_unique<DblDone>(); out->moved = out->again = true; int done = 0, bad = 0;
        for (int i = 0; i < (int) list.size(); ++i) { const auto& g = list[(size_t) i]; if (which >= 0 && i != which) { out->gone.push_back(g); continue; } if (moveThing(juce::File(g.to), juce::File(g.from))) { ++done; auto up = juce::File(g.to).getParentDirectory(); while (up.getFullPathName().contains(catalog::Doubles::kBin) && up.getNumberOfChildFiles(juce::File::findFilesAndDirectories) == 0) { std::error_code ec; std::filesystem::remove(catalog::pathOf(up.getFullPathName().toStdString()), ec); if (ec) break; up = up.getParentDirectory(); } } else { ++bad; if (juce::File(g.to).exists()) out->gone.push_back(g); } }
        saveGone(out->gone); out->bad = bad > 0; out->note = bad > 0 ? juce::String(bad) + " could not go back: there is something in that place again, or the drive is not connected." : done == 1 ? "It is back where it was." : "Everything is back where it was."; return out;
    });
}
void CATalogProcessor::deleteGone()
{
    auto list = gone; dblStep = 4; work([this, list]
    {
        auto out = std::make_unique<DblDone>(); out->moved = true; double won = 0;
        for (auto& g : list) { const juce::File f(g.to), kept(g.kept); bool inBin = false; for (auto up = f.getParentDirectory(); up != up.getParentDirectory(); up = up.getParentDirectory()) inBin = inBin || up.getFileName() == catalog::Doubles::kBin; if (! inBin || ! kept.exists() || (f.exists() && ! f.deleteRecursively())) out->gone.push_back(g); else won += g.bytes; }      // only from that folder, and only while the copy you kept is there
        saveGone(out->gone); out->bad = ! out->gone.empty(); out->note = "Deleted, " + juce::String(sizeWords(won)) + " of space is back." + (out->bad ? " " + juce::String((int) out->gone.size()) + " stayed: the copy you kept is not there, or the file is in use." : juce::String()); return out;
    });
}
void CATalogProcessor::saveGone(const std::vector<Gone>& v) const { juce::String t; for (auto& g : v) t << g.from << "\t" << g.to << "\t" << g.kept << "\t" << juce::String(g.bytes, 0) << "\n"; const auto f = dataFile("removed.txt"); f.getParentDirectory().createDirectory(); f.replaceWithText(t); }
void CATalogProcessor::readGone() { gone.clear(); juce::StringArray l; l.addLines(dataFile("removed.txt").loadFileAsString()); for (auto& x : l) { juce::StringArray f; f.addTokens(x, "\t", ""); if (f.size() >= 4 && juce::File::isAbsolutePath(f[0]) && juce::File::isAbsolutePath(f[1])) gone.push_back({ f[0], f[1], f[2], f[3].getDoubleValue() }); } }
void CATalogProcessor::listen(const juce::String& path, double at)
{
    if (! loader) return; const int id = ++loadId;
    loader->addJob([this, id, path, at] { if (id != loadId.load()) return; std::shared_ptr<Clip> c; if (auto r = reader(juce::File(path))) if (r->lengthInSamples > 0 && r->sampleRate > 0) { const int n = (int) std::min<juce::int64>(r->lengthInSamples, (juce::int64) (r->sampleRate * kLongest)); c = std::make_shared<Clip>(); c->rate = r->sampleRate; c->audio.setSize(2, n); if (! r->read(&c->audio, 0, n, 0, true, true)) c.reset(); }
        if (id != loadId.load()) return; player.setClip(c, true, at); const std::lock_guard<std::mutex> k(results); loaded = c; loadedPath = path; loadedNew = true; });
}
const CATalogProcessor::Wave& CATalogProcessor::waveOf(const juce::String& path)
{
    if (auto it = waves.find(path); it != waves.end()) return it->second; if (waves.size() > 600) waves.clear(); auto& w = waves[path]; if (! painter) return w;
    painter->addJob([this, path] { Wave v; v.ready = true; if (! quit.load()) if (auto r = reader(juce::File(path))) if (r->lengthInSamples > 0 && r->sampleRate > 0) { const auto n = std::min<juce::int64>(r->lengthInSamples, (juce::int64) (r->sampleRate * kLongest)); v.seconds = (double) n / r->sampleRate; const int bins = 300; v.peaks.assign((size_t) bins, 0.f); juce::AudioBuffer<float> b(2, 2048);
            for (int i = 0; i < bins && ! quit.load(); ++i) { const auto a = n * i / bins; const int len = (int) juce::jlimit<juce::int64>(1, 2048, n * (i + 1) / bins - a); b.clear(); r->read(&b, 0, len, a, true, true); v.peaks[(size_t) i] = b.getMagnitude(0, len); } }
        const std::lock_guard<std::mutex> k(results); wavesDone.push_back({ path, std::move(v) }); });
    return w;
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
