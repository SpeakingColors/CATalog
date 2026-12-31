// The plugin without a DAW. Built twice, for CATalog and CATalog FX: cmake --build build --target CATalog_test CATalogFX_test
// Uses its own settings folder (set HOME and XDG_CONFIG_HOME to an empty folder), never yours.
#include "catalog/CATalog.h"
#include <iostream>
#if JUCE_LINUX
 #include <X11/Xlib.h>
#endif
static int fails = 0;
static void check(bool ok, const juce::String& what) { std::cout << (ok ? "ok    " : "FAIL  ") << what << std::endl; if (! ok) ++fails; }
static void wait(int ms) { juce::MessageManager::getInstance()->runDispatchLoopUntil(ms); }
static void tone(const juce::File& f, double hz, double sr, double sec, int ch)
{
    f.getParentDirectory().createDirectory(); f.deleteFile(); juce::AudioBuffer<float> b(ch, (int) (sr * sec)); for (int c = 0; c < ch; ++c) for (int i = 0; i < b.getNumSamples(); ++i) b.setSample(c, i, 0.5f * (float) std::sin(2 * juce::MathConstants<double>::pi * hz * i / sr));
    juce::WavAudioFormat w; std::unique_ptr<juce::AudioFormatWriter> o(w.createWriterFor(new juce::FileOutputStream(f), sr, (unsigned) ch, 24, {}, 0)); o->writeFromAudioSampleBuffer(b, 0, b.getNumSamples());
}
static float loud(CATalogProcessor& p, int blocks, float in, juce::MidiBuffer m = {}, float* worstThrough = nullptr)
{
    juce::AudioBuffer<float> b(2, 512); float pk = 0; for (int k = 0; k < blocks; ++k) { for (int c = 0; c < 2; ++c) for (int i = 0; i < 512; ++i) b.setSample(c, i, in); p.processBlock(b, m); m.clear(); for (int c = 0; c < 2; ++c) for (int i = 0; i < 512; ++i) { const float d = std::fabs(b.getSample(c, i) - (CATalogProcessor::isEffect ? in : 0.f)); pk = std::max(pk, d); if (worstThrough) *worstThrough = std::max(*worstThrough, d); } } return pk;
}
// energy that is not the tone itself, in dB below it
static double dirt(const std::vector<float>& x, double hz, double sr)
{
    double s = 0, c = 0, e = 0; const int n = (int) x.size(); std::vector<double> w((size_t) n); double sw = 0; for (int i = 0; i < n; ++i) { w[(size_t) i] = 0.5 - 0.5 * std::cos(2 * juce::MathConstants<double>::pi * i / n); sw += w[(size_t) i]; }
    for (int i = 0; i < n; ++i) { const double a = 2 * juce::MathConstants<double>::pi * hz * i / sr; s += w[(size_t) i] * x[(size_t) i] * std::sin(a); c += w[(size_t) i] * x[(size_t) i] * std::cos(a); } s *= 2 / sw; c *= 2 / sw;
    double t = 0; for (int i = 0; i < n; ++i) { const double a = 2 * juce::MathConstants<double>::pi * hz * i / sr, d = x[(size_t) i] - s * std::sin(a) - c * std::cos(a); e += w[(size_t) i] * d * d; t += w[(size_t) i] * x[(size_t) i] * x[(size_t) i]; } return 10 * std::log10(e / t + 1e-20);
}
int main()
{
    juce::ScopedJuceInitialiser_GUI g;
#if JUCE_LINUX
    XSetErrorHandler([](Display*, XErrorEvent*) { return 0; });      // a bare test screen has no window manager
#endif
    const auto data = juce::File::getSpecialLocation(juce::File::userApplicationDataDirectory).getChildFile("Studio87/CATalog"); if (data.exists()) { std::cout << "Use an empty HOME" << std::endl; return 2; }
    const auto dir = juce::File::getSpecialLocation(juce::File::tempDirectory).getChildFile("catalog_plugin_test"); dir.deleteRecursively();
    tone(dir.getChildFile("Pack/Kicks/Kick 1.wav"), 100, 44100, 1.0, 1); tone(dir.getChildFile("Pack/Loops/Loop_128bpm_Am.wav"), 1000, 48000, 2.0, 2); for (int i = 0; i < 40; ++i) tone(dir.getChildFile("Pack/Many/hit " + juce::String(i) + ".wav"), 200 + i, 44100, 0.1, 1);
    dir.getChildFile("Pack/bad.wav").replaceWithText("not a wav");
    data.createDirectory(); data.getChildFile("settings.txt").replaceWithText("root\t" + dir.getChildFile("Pack").getFullPathName() + "\nroot\t/not/plugged/in\n");
    {
        const auto t0 = juce::Time::getMillisecondCounterHiRes(); CATalogProcessor p; juce::MemoryBlock mb; { juce::MemoryOutputStream m(mb, false); m.writeString(dir.getFullPathName()); } p.setStateInformation(mb.getData(), (int) mb.getSize());
        check(p.library.samples.empty() && juce::Time::getMillisecondCounterHiRes() - t0 < 50, "loading the plugin does not read the sample folders, and a project from 0.1 opens");
        check(p.acceptsMidi() != CATalogProcessor::isEffect && p.getTotalNumInputChannels() == (CATalogProcessor::isEffect ? 2 : 0) && p.getTotalNumOutputChannels() == 2, "inputs and outputs of the right kind of plugin");
    }
    CATalogProcessor p; p.prepareToPlay(48000, 512); float worst = 0; loud(p, 20, 0.3f, {}, &worst); check(worst == 0.f, CATalogProcessor::isEffect ? "the track goes through bit for bit" : "silent when nothing plays");
    std::unique_ptr<juce::AudioProcessorEditor> ed(p.createEditor()); ed->addToDesktop(0); ed->setVisible(true); for (int i = 0; i < 60 && (p.library.samples.empty() || ! p.library.samples.back().analysed || p.scanning()); ++i) { wait(100); p.poll(); }
    check(p.library.samples.size() == 43, "folders are read when the window opens: " + juce::String((int) p.library.samples.size())); int heard = 0; for (auto& s : p.library.samples) heard += s.analysed; check(heard == 43, "all analysed in the background: " + juce::String(heard));
    auto* kick = p.library.byRel("Pack/Kicks/Kick 1.wav"); auto* loop = p.library.byRel("Pack/Loops/Loop_128bpm_Am.wav"); auto* bad = p.library.byRel("Pack/bad.wav"); if (! kick || ! loop || ! bad) { check(false, "samples found"); return 1; }
    p.select(*kick, false); wait(200); check(loud(p, 4, 0.f) == 0.f, "selecting without auto-play stays silent"); p.replay(); check(std::fabs(loud(p, 20, 0.2f) - 0.5f) < 0.02f, "play, on top of the track, both sides of a mono file");
    loud(p, 100, 0.f); check(! p.auditionPlaying(), "it ends by itself"); juce::MidiBuffer on; on.addEvent(juce::MidiMessage::noteOn(1, 72, 1.f), 100); const float byKey = loud(p, 10, 0.f, on); check(CATalogProcessor::isEffect ? byKey == 0.f : byKey > 0.4f, CATalogProcessor::isEffect ? "the effect ignores notes" : "keys play the sample"); loud(p, 200, 0.f);
    auto record = [&](float semis, double hz) { p.setAuditionLoop(true); p.pitchSt = semis; p.replay(); loud(p, 6, 0.f); std::vector<float> x; juce::AudioBuffer<float> b(2, 512); juce::MidiBuffer m; for (int k = 0; k < 64; ++k) { b.clear(); p.processBlock(b, m); x.insert(x.end(), b.getReadPointer(0), b.getReadPointer(0) + 512); } p.setAuditionLoop(false); return dirt(x, hz, 48000); };
    p.select(*loop, true); wait(200); const double same = record(0, 1000), up = record(7, 1000 * std::pow(2.0, 7 / 12.0)), down = record(-5, 1000 * std::pow(2.0, -5 / 12.0)); check(same < -120 && up < -90 && down < -90, "clean at any pitch: " + juce::String(same, 0) + ", " + juce::String(up, 0) + ", " + juce::String(down, 0) + " dB"); p.pitchSt = 0;
    {   // clicks: stop and restart in the middle, step at most what a 1 kHz tone at this level can do plus the 5 ms fade
        loud(p, 400, 0.f); p.replay(); std::vector<float> x; juce::AudioBuffer<float> b(2, 480); juce::MidiBuffer m; for (int k = 0; k < 40; ++k) { if (k == 20) p.select(*kick, false); if (k == 21) wait(150); b.clear(); p.processBlock(b, m); x.insert(x.end(), b.getReadPointer(0), b.getReadPointer(0) + 480); } float step = 0; for (size_t i = 1; i < x.size(); ++i) step = std::max(step, std::fabs(x[i] - x[i - 1])); check(step < 0.075f, "no click when you pick another sample while one plays: " + juce::String(step, 3));
    }
    p.select(*bad, true); wait(200); check(loud(p, 5, 0.f) == 0.f, "a broken file stays silent and does not crash");
    p.pitchSt = -3.f; p.volDb = -6.f; p.setAuditionLoop(true); juce::MemoryBlock st; p.getStateInformation(st); CATalogProcessor q; q.setStateInformation(st.getData(), (int) st.getSize()); check(q.pitchSt == -3.f && q.volDb == -6.f && q.auditionLoop(), "the preview knobs are saved with the project"); q.setStateInformation("x", 1);
    q.open(); for (int i = 0; i < 40 && q.library.samples.size() < 43; ++i) { wait(100); q.poll(); } check(q.library.samples.size() == 43 && q.library.samples[5].analysed, "a second CATalog opens with the analysis already done"); q.poll(); wait(1200); p.library.byRel("Pack/Kicks/Kick 1.wav")->fav = true; p.saveMeta(); bool got = false; for (int i = 0; i < 30 && ! got; ++i) { wait(100); q.poll(); got = q.library.byRel("Pack/Kicks/Kick 1.wav")->fav; } check(got, "a favourite set in one shows up in the other");
    check(data.getChildFile("settings.txt").loadFileAsString().contains("/not/plugged/in"), "a folder on an unplugged drive is remembered");
    p.importFolder(dir.getChildFile("Pack/Loops")); check(data.getChildFile("settings.txt").loadFileAsString().contains("/not/plugged/in"), "also after adding another one"); 
    ed.reset(); { CATalogProcessor w; w.prepareToPlay(48000, 512); std::unique_ptr<juce::AudioProcessorEditor> e(w.createEditor()); e->addToDesktop(0); e->setVisible(true); wait(2500); check(w.library.samples.size() == 43, "the window fills itself, and a folder inside one you already have is not counted twice"); juce::ListBox* table = nullptr; std::function<void(juce::Component&)> find = [&](juce::Component& c) { for (auto* k : c.getChildren()) { if (auto* l = dynamic_cast<juce::ListBox*>(k)) if (table == nullptr || l->getWidth() > table->getWidth()) table = l; find(*k); } }; find(*e); if (table) table->selectRow(1); wait(300); check(loud(w, 4, 0.f) > 0.3f, "clicking a row plays it"); wait(300); const auto shot = juce::SystemStats::getEnvironmentVariable("SHOT", {}); if (shot.isNotEmpty()) { juce::File f(shot); f.deleteFile(); juce::FileOutputStream o(f); juce::PNGImageFormat().writeImageToStream(e->createComponentSnapshot(e->getLocalBounds()), o); } }
    {   // Splice: opens in the browser's own window, downloads are brought in
        const auto bin = dir.getChildFile("bin"); bin.createDirectory(); bin.getChildFile("flatpak").replaceWithText("x"); bin.getChildFile("google-chrome").replaceWithText("x"); const auto path = bin.getFullPathName();
        check(splice::appWindow("com.brave.Browser.desktop\n", path, "https://a.b/c").joinIntoString("|") == path + "/flatpak|run|com.brave.Browser|--app=https://a.b/c", "Splice in its own window: browser from the store");
        check(splice::appWindow("google-chrome.desktop", path, "u").joinIntoString("|") == path + "/google-chrome|--app=u" && splice::appWindow("org.mozilla.firefox.desktop", path, "u").isEmpty() && splice::appWindow("", path, "u").isEmpty() && splice::appWindow("brave-browser.desktop", path, "u").isEmpty(), "own browser, or the normal way when it cannot");
        const auto from = dir.getChildFile("Downloads"), to = dir.getChildFile("Splice"); from.createDirectory(); to.createDirectory(); auto put = [](const juce::File& f, const char* t) { f.replaceWithText(t); };
        put(from.getChildFile("old.wav"), "old"); from.getChildFile("old.wav").setLastModificationTime(juce::Time::getCurrentTime() - juce::RelativeTime::days(1)); wait(50); const auto since = juce::Time::getCurrentTime() - juce::RelativeTime::milliseconds(20);
        put(from.getChildFile("tax.pdf"), "x"); put(from.getChildFile("new.wav"), "abc"); put(from.getChildFile("half.wav"), "ab"); put(from.getChildFile("half.wav.crdownload"), "x"); put(from.getChildFile("same.wav"), "2"); put(to.getChildFile("same.wav"), "1"); splice::Collector c;
        check(c.look(from, to, since).isEmpty(), "a download is left alone at first sight"); put(from.getChildFile("grow.wav"), "a"); c.look(from, to, since); put(from.getChildFile("grow.wav"), "abcd"); const auto third = c.look(from, to, since);
        check(to.getChildFile("new.wav").loadFileAsString() == "abc" && ! from.getChildFile("new.wav").exists() && third.isEmpty() && from.getChildFile("grow.wav").exists(), "a finished one comes in, a growing one waits");
        check(from.getChildFile("half.wav").exists() && from.getChildFile("tax.pdf").exists() && to.getChildFile("same.wav").loadFileAsString() == "1" && to.getNumberOfChildFiles(juce::File::findFiles) == 3, "half downloads and other files stay, nothing is overwritten");
        check(from.getChildFile("old.wav").exists(), "files from before stay");
        CATalogProcessor a, b; a.open(); a.prefs.look = 2; a.prefs.bubbles = false; a.prefs.eco = true; a.savePrefs(); b.open(); check(b.prefs.look == 2 && ! b.prefs.bubbles && b.prefs.eco && data.getChildFile("settings.txt").loadFileAsString().contains("/not/plugged/in"), "look and settings are remembered, folders too");
        std::unique_ptr<juce::AudioProcessorEditor> e(b.createEditor()); e->addToDesktop(0); e->setVisible(true); for (int k = 0; k < 4; ++k) { b.prefs.look = k; wait(150); e->createComponentSnapshot(e->getLocalBounds()); } check(true, "every look draws");
    }
    dir.deleteRecursively(); std::cout << (fails ? juce::String(fails) + " FAILED" : juce::String("all passed")) << std::endl; return fails ? 1 : 0;
}
