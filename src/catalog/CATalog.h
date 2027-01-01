// CATalog: the app / plugin. The library model is in src/core, the preview player in Player.h, the window in CATalogEditor.cpp
// (cat-ui window from docs/mockup/catalog.html).
//
// Built twice: "CATalog" is an instrument (own track, keys play the selected sample), "CATalog FX" is an effect (the track or master
// goes through untouched and the preview is added on top). Rules that keep it a good guest in a DAW:
//  - loading the plugin reads one small settings file, never your sample folders. Folders are read when the window opens, in the background;
//  - analysis and folder watching run in the background too, and only while the window is open;
//  - the audio thread never touches the disk.
#pragma once
#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_audio_formats/juce_audio_formats.h>
#include <juce_audio_utils/juce_audio_utils.h>
#include "../core/Library.h"
#include "../core/Doubles.h"
#include <utility>
#include "Player.h"
#include "Eta.h"
#ifndef CATALOG_FX
 #define CATALOG_FX 0
#endif

class CATalogProcessor : public juce::AudioProcessor
{
public:
    static constexpr bool isEffect = CATALOG_FX != 0;
    CATalogProcessor();
    ~CATalogProcessor() override;
    const juce::String getName() const override { return isEffect ? "CATalog FX" : "CATalog"; }
    void prepareToPlay(double sampleRate, int maxBlock) override;
    void releaseResources() override {}
    bool isBusesLayoutSupported(const BusesLayout& l) const override { return l.getMainOutputChannelSet() == juce::AudioChannelSet::stereo() && (! isEffect || l.getMainInputChannelSet() == juce::AudioChannelSet::stereo()); }
    void processBlock(juce::AudioBuffer<float>&, juce::MidiBuffer&) override;
    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return true; }
    bool acceptsMidi() const override { return ! isEffect; }
    bool producesMidi() const override { return false; }
    double getTailLengthSeconds() const override { return 0.0; }
    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram(int) override {}
    const juce::String getProgramName(int) override { return {}; }
    void changeProgramName(int, const juce::String&) override {}
    void getStateInformation(juce::MemoryBlock&) override;
    void setStateInformation(const void*, int) override;

    // ----- library, message thread only -----
    void open();                                           // the window opened: read the folders you added (in the background)
    bool poll();                                           // called by the window's timer: takes over finished background work; true = the library changed
    void importFolder(const juce::File& dir);              // adds a folder and all its subfolders (in the background); note() says what came of it
    struct Note { juce::String text; bool problem = false; };
    const Note& note() const { return lastNote; }          // what happened to the last folder you added, for the screen
    // Something long is going on: reading folders, or listening to the sounds for type, BPM and key.
    struct Busy { bool on = false, reading = false; double part = 0, left = -1; long long done = 0, total = 0; double bytes = 0, totalBytes = 0; int folders = 0; };
    Busy busy();
    bool takeSwapped() { return std::exchange(swapped, false); }   // the library was replaced: every pointer into the old one is gone
    bool scanning() const { return scans.load() > 0; }     // folders are being read
    struct Prefs { int look = 0; /* Purple Soda Pop */ bool bubbles = true, eco = false; } prefs;      // shared by every CATalog; saved with savePrefs()
    void savePrefs() { saveSettings(); settingsStamp = stampOf("settings.txt"); }
    void saveMeta();
    catalog::Library library; juce::File watchFolder;      // set by older versions (the Splice tab): still looked at every 5 seconds while the window is open

    // ----- doubles -----
    struct Gone { juce::String from, to, kept; double bytes = 0; };
    struct Work { bool on = false; juce::String text; double part = 0; };
    void findDoubles();                                     // in the background; what was compared before is remembered
    void stopDoubles() { dblStop = true; }
    Work doublesWork();                                     // what is going on, for the bar
    bool doublesReady() const { return dbl != nullptr; }
    void moveOut(bool folders);                             // the copies marked Remove go to the folder "Removed by CATalog". Nothing is deleted
    void putBack(int which);                                // -1 = all
    void deleteGone();                                      // for good, only what moveOut() put aside
    void addProjectFolder(const juce::File&); void removeProjectFolder(const std::string&); juce::StringArray projectsAway();      // folders on the list that are not there now (a drive that is not plugged in)
    juce::StringArray away; std::vector<std::string> awayFor; double awayAt = 0;
    bool songsOpen = false, songsNew = false;      // the list is being changed; the songs have to be read again
    void markAgain() { if (dbl) dbl->protect(doubles.folders, doubles.sounds); }
    catalog::Doubles::Result doubles; std::vector<Gone> gone; std::vector<std::string> projectDirs; juce::String doublesNote; bool doublesBad = false; int doublesCount = 0;      // the count goes up when the list changed
    struct Wave { std::vector<float> peaks; double seconds = 0; bool ready = false; };
    const Wave& waveOf(const juce::String& path);           // small picture of a file; empty until it is read
    void listen(const juce::String& path, double at);       // plays any file from this second
    void hush() { player.stop(); }

    // ----- preview -----
    void select(const catalog::Sample& s, bool play);      // loads the sample in the background, then plays it if asked
    void replay() { player.replay(); }
    void setAuditionLoop(bool b) { player.loop = b; } bool auditionLoop() const { return player.loop; }
    bool auditionPlaying() const { return player.playing; }
    double auditionSeconds() const { return player.seconds; }
    ClipPtr takeLoaded(juce::String& path);                // the sample that finished loading since the last call (null clip = it cannot be read)
    bool loadFinished() const { return loadedNew.load(); }
    // preview controls (any thread). Pitch and tempo sync work like tape: speed and pitch move together.
    std::atomic<float> pitchSt { 0.f }, volDb { 0.f }, hostBpm { 128.f }, sampleBpm { 0.f }; std::atomic<bool> syncOn { false }, autoPlay { true };
    double hostBpmSeen() const { return seenBpm.load(); }          // tempo reported by the host, 0 if none
    float levelL() const { return peakL.load(); } float levelR() const { return peakR.load(); }
    void copyRecent(float* dst, int n) const;                       // last n preview samples (mono), for the spectrum
    double currentRate() const { return rate.load(); }

private:
    struct Heard { size_t at; int gen; catalog::AudioInfo info; };
    static juce::File dataFile(const char* name);
    void addRoot(const juce::File&); void readSettings(); void saveSettings() const; void scan(bool lookAgain); void analyseSome();
    std::unique_ptr<juce::AudioFormatReader> reader(const juce::File& f) { return std::unique_ptr<juce::AudioFormatReader>(formats.createReaderFor(f)); }

    juce::AudioFormatManager formats; Player player; juce::AudioBuffer<float> mix;
    catalog::Library::Progress progress; Note lastNote; juce::String adding; bool swapped = false; size_t countBefore = 0;
    std::vector<std::string> wanted;                                // every folder you added, also those on a drive that is not plugged in now
    bool opened = false, heardUnsaved = false; juce::int64 nextWatch = 0, nextShared = 0, nextHeardSave = 0; juce::String metaStamp, settingsStamp;
    std::string watchSig;
    std::atomic<bool> quit { false }, watching { false }; std::atomic<int> scans { 0 }, loadId { 0 }, analysing { 0 }; int generation = 0; size_t nextToHear = 0; long long heardCount = 0; double heardBytes = 0, allBytes = 0; Eta readEta, hearEta; void countHeard();
    std::mutex results; std::unique_ptr<catalog::Library> scanned; std::vector<Heard> heard; std::string newSig; bool sigReady = false; ClipPtr loaded; juce::String loadedPath; std::atomic<bool> loadedNew { false };
    std::unique_ptr<catalog::Doubles> dbl; std::atomic<bool> dblStop { false }, dblOn { false }; std::atomic<int> dblStep { 0 }; std::atomic<double> dblPart { 0 }; std::atomic<catalog::Doubles*> dblNow { nullptr }; Eta dblEta; int dblEtaStep = -1;
    struct DblDone { std::unique_ptr<catalog::Doubles> d; catalog::Doubles::Result r; bool found = false, moved = false, again = false, bad = false; juce::String note; std::vector<Gone> gone; }; std::unique_ptr<DblDone> dblDone; void work(std::function<std::unique_ptr<DblDone>()>); void saveGone(const std::vector<Gone>&) const; void readGone();
    std::map<juce::String, Wave> waves; std::vector<std::pair<juce::String, Wave>> wavesDone; juce::File binFor(const juce::File&) const;
    static juce::String stampOf(const char* name);
    juce::StringArray fromProject; std::atomic<bool> projectFolder { false };
    std::atomic<float> peakL { 0.f }, peakR { 0.f }; std::atomic<double> seenBpm { 0.0 }, rate { 1.0 };
    float lastGain = -1.f;   // audio thread only: gain at the end of the previous block (negative = not set yet)
    static constexpr int ringSize = 4096; std::array<std::atomic<float>, ringSize> ring {}; std::atomic<int> ringPos { 0 };
    std::unique_ptr<juce::ThreadPool> worker, loader, listeners, doubler, painter;               // made when the window opens; last members, so they end first
    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(CATalogProcessor)
};
