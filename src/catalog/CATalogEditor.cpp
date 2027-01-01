// CATalog window, built from docs/mockup/catalog.html: header, three tabs (Library, Stems, Doubles), folder and tag lists, type chips, search
// and filters, the sample table, and the preview panel (waveform, spectrum, play, loop, auto-play, pitch, volume, tempo sync, level meter,
// type, tags, favourite, rating, drag to the DAW). Fixed aspect ratio, resizable from every corner and edge, wood cheeks.
// Not built yet (see ROADMAP): send to SupurrSaw, saved searches (the preset bar), Add files, the Missing samples tab.
#include "S87Ui.h"
#include "BrandHead.h"
#include "CATalog.h"
#include "Looks.h"
#ifndef JucePlugin_VersionString
 #define JucePlugin_VersionString "test"      // the test program is not a plugin
#endif
#include <catui/CatLookAndFeel.h>
#include <catui/RenderGate.h>
#include <catui/Logo.h>
#include <cmath>
#include <map>
#include <set>
#include <array>
#include <juce_dsp/juce_dsp.h>

namespace {
using juce::Colour; using juce::Graphics; using juce::String;
// the colours of the chosen look, by what they are for
struct Tone { Colour looks::Look::* m; operator Colour() const { return looks::now().*m; } Colour withAlpha(float a) const { return Colour(*this).withAlpha(a); } };
const Tone kBg { &looks::Look::bg }, kPanel { &looks::Look::panel }, kBtn { &looks::Look::btn }, kBtnHi { &looks::Look::btnHi }, kEdge { &looks::Look::edge }, kLine { &looks::Look::line }, kDisp { &looks::Look::disp }, kField { &looks::Look::field }, kGrid { &looks::Look::grid },
           kText { &looks::Look::text }, kDim { &looks::Look::dim }, kGold { &looks::Look::gold }, kAcc { &looks::Look::acc }, kSelBg { &looks::Look::selBg }, kSelEdge { &looks::Look::selEdge }, kSelText { &looks::Look::selText }, kTitle { &looks::Look::title };
constexpr int kCheek = 30, kContentW = 1140, kBaseW = kContentW + 2 * kCheek, kBaseH = 780, kBodyY = 40;
juce::Font mono(float h) { return s87::numbers(h); }
juce::Font sans(float h, bool bold = false) { return s87::words(h, bold); }

void drawBar(Graphics& g, juce::Rectangle<float> r, double part)
{
    g.setColour(kField); g.fillRoundedRectangle(r, r.getHeight() / 2); g.setColour(kLine); g.drawRoundedRectangle(r.reduced(0.5f), r.getHeight() / 2, 1.f);
    auto f = r.reduced(2.f); f = f.withWidth(juce::jmax(f.getHeight(), f.getWidth() * (float) juce::jlimit(0.0, 1.0, part))); g.setColour(kAcc); g.fillRoundedRectangle(f, f.getHeight() / 2);
}

class Pill : public juce::Button
{
public:
    explicit Pill(const String& t) : juce::Button(t) {}
    void paintButton(Graphics& g, bool over, bool down) override
    {
        auto r = getLocalBounds().toFloat().reduced(0.5f); const bool on = getToggleState();
        g.setColour(on ? Colour(kSelBg) : Colour(over ? kBtnHi : kBtn)); g.fillRoundedRectangle(r, 3.f);
        g.setColour(on ? kSelEdge : kLine); g.drawRoundedRectangle(r, 3.f, on ? 1.5f : 1.f);
        g.setColour(on ? kSelText : (down ? kGold : kText)); g.setFont(sans(13.f, true)); g.drawFittedText(getButtonText().toUpperCase(), getLocalBounds(), juce::Justification::centred, 1);
    }
};

// A wrapping row of small rounded chips. Used for the type filter and for the tags on the selected sample.
class ChipBar : public juce::Component
{
public:
    struct Chip { String label, value; bool on = false; };
    std::vector<Chip> chips; std::function<void(const String&)> onClick;
    int heightFor(int w) { return layoutChips(w, false); }
    void paint(Graphics& g) override
    {
        layoutChips(getWidth(), true);
        for (size_t i = 0; i < chips.size(); ++i)
        {
            auto r = rects[i].toFloat(); g.setColour(chips[i].on ? Colour(kSelBg) : Colour(kBtn)); g.fillRoundedRectangle(r, r.getHeight() / 2);
            g.setColour(chips[i].on ? kSelEdge : kLine); g.drawRoundedRectangle(r.reduced(0.5f), r.getHeight() / 2, 1.f);
            g.setColour(chips[i].on ? kSelText : kText); g.setFont(sans(12.f)); g.drawText(chips[i].label, rects[i], juce::Justification::centred);
        }
    }
    void mouseUp(const juce::MouseEvent& e) override { for (size_t i = 0; i < rects.size(); ++i) if (rects[i].contains(e.getPosition()) && onClick) { onClick(chips[i].value); return; } }
private:
    std::vector<juce::Rectangle<int>> rects;
    int layoutChips(int w, bool store)
    {
        int x = 0, y = 0; const int h = 22, gap = 5; if (store) rects.clear(); juce::Font f = sans(12.f);
        for (auto& c : chips) { const int cw = juce::roundToInt(juce::GlyphArrangement::getStringWidth(f, c.label)) + 18; if (x > 0 && x + cw > w) { x = 0; y += h + gap; } if (store) rects.push_back({ x, y, cw, h }); x += cw + gap; }
        return y + h;
    }
};

class WaveView : public juce::Component
{
public:
    std::vector<float> peaks; double seconds = 0, pos = -1; String message { "Select a sample" };
    void paint(Graphics& g) override
    {
        g.fillAll(kDisp); g.setColour(kEdge); g.drawRect(getLocalBounds(), 1);
        if (peaks.empty()) { g.setColour(kDim); g.setFont(sans(13.f)); g.drawText(message, getLocalBounds(), juce::Justification::centred); return; }
        const float mid = getHeight() * 0.5f, amp = getHeight() * 0.5f - 4; const int n = (int) peaks.size(), w = getWidth() - 2;
        g.setColour(kAcc);
        for (int x = 0; x < w; ++x) { const float h = std::max(1.f, std::min(1.f, peaks[(size_t) (x * n / w)]) * amp); g.fillRect((float) x + 1, mid - h, 1.f, 2 * h); }
        if (pos >= 0 && seconds > 0) { g.setColour(kGold); g.fillRect(1.f + (float) juce::jlimit(0.0, 1.0, pos / seconds) * (float) w, 0.f, 1.f, (float) getHeight()); }
    }
};

// Drag this onto the DAW (or a file manager): starts an operating system file drag of the selected sample.
class DragPad : public juce::Component, public juce::SettableTooltipClient
{
public:
    std::function<juce::File()> fileToDrag;
    void paint(Graphics& g) override
    {
        auto r = getLocalBounds().toFloat().reduced(1.f); g.setColour(kAcc.withAlpha(0.07f)); g.fillRoundedRectangle(r, 3.f);
        const float dash[] = { 5.f, 4.f }; juce::Path p; p.addRoundedRectangle(r, 3.f); juce::PathStrokeType(1.f).createDashedStroke(p, p, dash, 2);
        g.setColour(kAcc); g.fillPath(p); g.setFont(sans(14.f, true)); g.drawText("DRAG TO DAW", getLocalBounds(), juce::Justification::centred);
    }
    void mouseDrag(const juce::MouseEvent& e) override
    {
        if (e.getDistanceFromDragStart() < 6 || fileToDrag == nullptr) return; const auto f = fileToDrag();
        if (f.existsAsFile()) juce::DragAndDropContainer::performExternalDragDropOfFiles({ f.getFullPathName() }, false, this);
    }
};

// Spectrum of what is playing: last 2048 output samples, log frequency axis, dB scale.
class SpectrumView : public juce::Component, public juce::SettableTooltipClient
{
public:
    std::function<void(float*, int)> source;
    void tickUpdate()
    {
        if (!source) return; std::array<float, 2048> in {}; source(in.data(), 2048);
        std::array<float, 4096> buf {}; for (int i = 0; i < 2048; ++i) buf[(size_t) i] = in[(size_t) i];
        win.multiplyWithWindowingTable(buf.data(), 2048); fft.performFrequencyOnlyForwardTransform(buf.data());
        const double nyq = fs * 0.5; mags.assign((size_t) std::max(1, getWidth()), -100.f);
        for (int x = 0; x < getWidth(); ++x)
        {
            const double f0 = 30.0 * std::pow(16000.0 / 30.0, (double) x / std::max(1, getWidth())), f1 = 30.0 * std::pow(16000.0 / 30.0, (double) (x + 1) / std::max(1, getWidth()));
            const int b0 = juce::jlimit(1, 1023, (int) (f0 / nyq * 1024.0)), b1 = juce::jlimit(b0, 1023, (int) (f1 / nyq * 1024.0)); float m = 0.f;
            for (int b = b0; b <= b1; ++b) m = std::max(m, buf[(size_t) b]);
            mags[(size_t) x] = juce::Decibels::gainToDecibels(m / 512.f, -100.f);
        }
        repaint();
    }
    void paint(Graphics& g) override
    {
        g.fillAll(kDisp); g.setColour(kEdge); g.drawRect(getLocalBounds(), 1);
        auto db2y = [this](float db) { return (float) getHeight() - 14.f - juce::jlimit(0.f, 1.f, (db + 80.f) / 80.f) * ((float) getHeight() - 18.f); };
        g.setFont(mono(9.f)); for (float db : { -20.f, -40.f, -60.f }) { g.setColour(kGrid); g.drawHorizontalLine((int) db2y(db), 1.f, (float) getWidth()); g.setColour(kDim); g.drawText(String((int) db), 3, (int) db2y(db) - 5, 24, 10, juce::Justification::left); }
        for (double f : { 100.0, 1000.0, 10000.0 }) { const float x = (float) (std::log(f / 30.0) / std::log(16000.0 / 30.0)) * (float) getWidth(); g.setColour(kGrid); g.drawVerticalLine((int) x, 1.f, (float) getHeight() - 14.f); g.setColour(kDim); g.drawText(f >= 1000 ? String((int) (f / 1000)) + "k" : String((int) f), (int) x - 12, getHeight() - 13, 24, 11, juce::Justification::centred); }
        if (mags.empty()) return; juce::Path p; p.startNewSubPath(0.f, db2y(-80.f));
        for (size_t x = 0; x < mags.size(); ++x) p.lineTo((float) x, db2y(mags[x])); p.lineTo((float) mags.size(), db2y(-80.f)); p.closeSubPath();
        g.setColour(kAcc.withAlpha(0.35f)); g.fillPath(p); g.setColour(kAcc); g.strokePath(p, juce::PathStrokeType(1.f));
    }
    double fs = 44100.0;
private:
    juce::dsp::FFT fft { 11 }; juce::dsp::WindowingFunction<float> win { 2048, juce::dsp::WindowingFunction<float>::hann }; std::vector<float> mags;
};

class LevelView : public juce::Component, public juce::SettableTooltipClient
{
public:
    float l = 0.f, r = 0.f;
    void paint(Graphics& g) override
    {
        g.fillAll(kDisp); g.setColour(kEdge); g.drawRect(getLocalBounds(), 1);
        auto bar = [&](int y, float v) { const float db = juce::Decibels::gainToDecibels(v, -60.f);
            g.setColour(kPanel); g.fillRect(4, y, getWidth() - 24, 8); s87::levelBar(g, { 4.f, (float) y, (float) (getWidth() - 24), 8.f }, db, -60.f, 0.f, true); };
        bar(5, l); bar(17, r); g.setColour(kDim); g.setFont(mono(9.f)); g.drawText("L", getWidth() - 14, 3, 10, 10, juce::Justification::right); g.drawText("R", getWidth() - 14, 15, 10, 10, juce::Justification::right);
    }
};

// Stems tab: the stem files found next to the selected loop. A found stem plays when you click its card.
class StemsPane : public juce::Component
{
public:
    struct Found { String kind, file, rel; };
    std::function<void(const String&)> onPlay; String title; std::vector<Found> found;
    void paint(Graphics& g) override
    {
        g.setColour(kPanel); g.fillRoundedRectangle(getLocalBounds().toFloat(), 4.f); g.setColour(kEdge); g.drawRoundedRectangle(getLocalBounds().toFloat().reduced(0.5f), 4.f, 1.f);
        g.setColour(kAcc); g.setFont(sans(16.f, true)); g.drawText("STEMS" + (title.isEmpty() ? String() : "  |  " + title.toUpperCase()), 18, 14, getWidth() - 36, 22, juce::Justification::left, true);
        const String how = "CATalog looks in the same folder for files named like Loop_drums, Loop_bass, Loop_vocals, Loop_other (also \"Loop - drums\" or \"Loop (drums)\"), or in a folder called \"Loop stems\". It does not split audio into stems itself: put the stem files beside the loop, or export them from your stem splitter and import that folder.";
        String head = title.isEmpty() ? "Select a sample in the Library tab." : (found.empty() ? "No stem files found next to this sample." : String((int) found.size()) + " stem file(s) found next to this sample. Click a card to play it.");
        g.setColour(kText); g.setFont(sans(14.f, true)); g.drawFittedText(head, 18, 46, getWidth() - 36, 20, juce::Justification::left, 1);
        g.setFont(sans(13.f)); g.setColour(kDim); g.drawFittedText(how, 18, 72, getWidth() - 36, 62, juce::Justification::topLeft, 4);
        rects.clear(); std::vector<String> kinds { "drums", "bass", "vocals", "other" }; for (auto& f : found) if (std::find(kinds.begin(), kinds.end(), f.kind) == kinds.end()) kinds.push_back(f.kind);
        const int cw = (getWidth() - 36 - 3 * 10) / 4; int i = 0;
        for (auto& k : kinds)
        {
            const Found* hit = nullptr; for (auto& f : found) if (f.kind == k) { hit = &f; break; }
            juce::Rectangle<int> r(18 + (i % 4) * (cw + 10), 150 + (i / 4) * 70, cw, 58); ++i; rects.push_back({ r, hit ? hit->rel : String() });
            g.setColour(hit ? kAcc.withAlpha(0.12f) : kField); g.fillRoundedRectangle(r.toFloat(), 3.f); g.setColour(hit ? kAcc : kEdge); g.drawRoundedRectangle(r.toFloat().reduced(0.5f), 3.f, 1.f);
            g.setColour(hit ? kAcc : kDim); g.setFont(sans(13.f, true)); g.drawText(k.toUpperCase(), r.withHeight(28), juce::Justification::centred);
            g.setColour(hit ? kText : kDim.withAlpha(0.7f)); g.setFont(sans(12.f)); g.drawText(hit ? hit->file : String("missing"), r.withTrimmedTop(26).reduced(6, 0), juce::Justification::centred, true);
        }
    }
    void mouseUp(const juce::MouseEvent& e) override { for (auto& r : rects) if (r.second.isNotEmpty() && r.first.contains(e.getPosition()) && onPlay) { onPlay(r.second); return; } }
private:
    std::vector<std::pair<juce::Rectangle<int>, String>> rects;
};

// Doubles tab: folders and sounds you have more than once, a player on every copy, Keep or Remove, and what was removed. Built from the Doubles page in docs/mockup/catalog.html.
class DoublesPane : public juce::Component, public juce::TooltipClient
{
public:
    explicit DoublesPane(CATalogProcessor& p) : proc(p) { setWantsKeyboardFocus(false); }
    std::function<void()> onAddProjects; std::function<void(const String&)> onHeard; std::function<void(const String& title, const String& text, const String& yes, std::function<void()>)> ask;
    int kind = 0, page = 0;                       // 0 folders, 1 sounds, 2 same name, 3 removed
    void changed() { auto n = pages(); page = juce::jlimit(0, juce::jmax(0, (int) n.size() - 1), page); repaint(); }
    void tick()
    {
        const bool on = proc.auditionPlaying(); const double s = proc.auditionSeconds(); if (key.isNotEmpty() && ! waiting) { if (on && ! held) at[key] = s; else if (! on && wasOn) at[key] = held ? at[key] : 0.0; } if (on) waiting = false; else if (waiting && juce::Time::getMillisecondCounter() - asked > 4000) waiting = false;
        const auto w = proc.doublesWork(); if (on || on != wasOn || w.on || w.on != wasWork || juce::Time::getMillisecondCounter() - lastPaint > 600) repaint(); wasOn = on; wasWork = w.on;
    }
    String getTooltip() override { const auto p = getMouseXYRelative(); for (size_t i = hots.size(); i-- > 0;) if (hots[i].r.contains(p)) return hots[i].tip; return {}; }
    void mouseMove(const juce::MouseEvent& e) override { int o = -1; for (size_t i = 0; i < hots.size(); ++i) if (hots[i].r.contains(e.getPosition())) o = (int) i; setMouseCursor(o >= 0 ? (hots[(size_t) o].drag ? juce::MouseCursor::LeftRightResizeCursor : juce::MouseCursor::PointingHandCursor) : juce::MouseCursor::NormalCursor); if (o != over) { over = o; repaint(); } }
    void mouseExit(const juce::MouseEvent&) override { over = -1; repaint(); }
    void mouseDown(const juce::MouseEvent& e) override { dragging = {}; for (auto& h : hots) if (h.drag && h.r.contains(e.getPosition())) { dragging = h; dragPlayed = playing(h.key); if (dragPlayed) { held = true; proc.hush(); } } mouseDrag(e); }
    void mouseDrag(const juce::MouseEvent& e) override { if (dragging.drag) { at[dragging.key] = juce::jlimit(0.0, 0.999, (e.x - dragging.r.getX()) / (double) dragging.r.getWidth()) * dragging.len; repaint(); } }
    void mouseUp(const juce::MouseEvent& e) override
    {
        if (dragging.drag) { const auto h = dragging; dragging = {}; if (dragPlayed || proc.autoPlay) play(h.key, h.path, at[h.key]); return; }
        for (size_t i = hots.size(); i-- > 0;) if (! hots[i].drag && hots[i].r.contains(e.getPosition())) { auto f = hots[i].fn; if (f) f(); repaint(); return; }
    }
    void mouseDoubleClick(const juce::MouseEvent& e) override { for (auto& h : hots) if (h.twice && h.r.contains(e.getPosition())) { h.twice(); repaint(); return; } }
    void mouseWheelMove(const juce::MouseEvent& e, const juce::MouseWheelDetails& d) override { if (std::fabs(d.deltaY) < 0.01f || e.eventTime.toMilliseconds() - lastWheel < 180) return; lastWheel = e.eventTime.toMilliseconds(); turn(d.deltaY < 0 ? 1 : -1); }
    void paint(Graphics& g) override
    {
        lastPaint = juce::Time::getMillisecondCounter(); hots.clear(); g.fillAll(kBg); const auto work = proc.doublesWork(); const auto& R = proc.doubles; const int W = getWidth(), H = getHeight(); const bool ready = proc.doublesReady();
        // header
        button(g, { 0, 0, 112, 34 }, work.on ? "Stop" : ready ? "Look again" : "Look for doubles", ! work.on, work.on ? "Stop. What was compared is remembered." : "Looks through your library in the background and compares what is in the files, not their names. What was compared is remembered, so the next time is quick.", [this, on = work.on] { if (on) proc.stopDoubles(); else proc.findDoubles(); });
        button(g, { 120, 0, 104, 34 }, "My projects", false, "The folders with your songs, as many as you like: Ableton Live, Bitwig, FL Studio, Studio One, Cubase, Logic or Reaper. CATalog reads which sounds they use, so those copies stay. It never changes a project.", [this] { if (onAddProjects) onAddProjects(); });
        const char* names[] = { "Folders twice", "Sounds twice", "Same name", "Removed" }; const char* tips[] = { "Whole folders you have more than once, also under another name.", "Single sounds you have more than once, outside those folders.", "Files with the same name that sound different. Shown so you can be sure: they are never removed.", "Everything CATalog took out. Put it back with one click." };
        const size_t count[] = { R.folders.size(), R.sounds.size(), R.names.size(), proc.gone.size() }; int x = 232; for (int i = 0; i < 4; ++i) { const String t = String(names[i]).toUpperCase(), n = String(countWords((long long) count[i])) + (i == 2 && R.manyNames ? "+" : ""); const int w = juce::roundToInt(juce::GlyphArrangement::getStringWidth(sans(13.f, true), t) + juce::GlyphArrangement::getStringWidth(mono(12.f), n)) + 26; const juce::Rectangle<int> r(x, 0, w, 34);
            g.setColour(kind == i ? Colour(kSelBg) : Colour(hot(r) ? kBtnHi : kBtn)); g.fillRect(r); g.setColour(kind == i ? kSelEdge : kLine); g.drawRect(r, 1); g.setColour(kind == i ? kSelText : kText); g.setFont(sans(13.f, true)); g.drawText(t, r.reduced(9, 0), juce::Justification::centredLeft); g.setColour(kAcc); g.setFont(mono(12.f)); g.drawText(n, r.reduced(9, 0), juce::Justification::centredRight);
            add(r, tips[i], [this, i] { kind = i; page = 0; }); x += w - 1; }
        const auto P = pages(); page = juce::jlimit(0, juce::jmax(0, (int) P.size() - 1), page);
        if (P.size() > 1) { button(g, { W - 128, 0, 30, 34 }, "<", false, "Previous page. The mouse wheel works too.", [this] { turn(-1); }); button(g, { W - 30, 0, 30, 34 }, ">", false, "Next page. The mouse wheel works too.", [this] { turn(1); }); g.setColour(kText); g.setFont(mono(11.f)); g.drawFittedText(String(page + 1) + " / " + String((int) P.size()), W - 97, 0, 66, 34, juce::Justification::centred, 1, 0.7f); }
        // one line that says what is safe
        const juce::Rectangle<int> safe(0, 42, W, 32); g.setColour(kPanel); g.fillRect(safe); const bool noSongs = R.songs == 0; bool gold = false; const bool warn = kind < 2 && ready && noSongs; g.setColour(warn ? kGold : kAcc); g.fillRect(safe.withWidth(3)); String s;
        if (proc.doublesNote.isNotEmpty() && ! work.on) s = proc.doublesNote; else if (kind == 3) s = "Nothing is deleted yet. These copies wait in the folder \"Removed by CATalog\", on the same drive as your sounds."; else if (kind == 2) s = "These are not doubles: they only share a name. Play them to hear the difference.";
        else if (const auto away = proc.projectsAway(); ! away.isEmpty()) { s = "Not there now: " + juce::File(away[0]).getFileName() + (away.size() > 1 ? " and " + String(away.size() - 1) + " more" : "") + ". CATalog can't see which sounds those songs use. Plug in the drive before you remove anything."; gold = true; }
        else if (! ready) s = "Nothing moves until you say so, and one copy of every sound always stays."; else if (noSongs) s = "No songs were read yet. Click My projects first, so CATalog can keep the sounds your songs use."; else s = "Sounds your songs use are kept. " + String(countWords(R.projects)) + " projects and " + String(countWords(R.racks)) + " racks and kits were read" + (R.unread > 0 ? ", " + String(R.unread) + " could not be read." : ".");
        g.setColour(gold || (proc.doublesBad && proc.doublesNote.isNotEmpty() && ! work.on) ? kGold : kText); g.setFont(sans(14.f)); g.drawFittedText(s, safe.reduced(12, 0), juce::Justification::centredLeft, 1, 0.8f);
        if (work.on) { g.setColour(kText); g.setFont(sans(20.f, true)); g.drawText(work.text, 0, 250, W, 30, juce::Justification::centred); if (work.part >= 0) drawBar(g, { 150.f, 296.f, (float) W - 300.f, 12.f }, work.part); g.setColour(kDim); g.setFont(sans(14.f)); g.drawText("You can go on working in the Library meanwhile.", 0, 320, W, 22, juce::Justification::centred); return; }
        if (kind != 3 && ! ready) { big(g, "Find what you have twice", "CATalog compares the sounds themselves, so other names do not fool it. Then you listen, and choose what stays.", "1. My projects: add the folders with your songs.   2. Look for doubles."); return; }
        if (P.empty()) { big(g, kind == 3 ? "Nothing was removed" : kind == 2 ? "No files that only share a name" : "No doubles left here", "", ""); return; }
        int y = kTop; for (auto& b : P[(size_t) page]) { if (kind == 3) { paintGone(g, b.group, y); y += 54; } else y = paintGroup(g, b, y); }
        // what happens next
        const juce::Rectangle<int> bar(0, H - 46, W, 46); if (kind == 2) return; g.setColour(kPanel); g.fillRoundedRectangle(bar.toFloat(), 4.f); g.setColour(kLine); g.drawRoundedRectangle(bar.toFloat().reduced(0.5f), 4.f, 1.f); g.setFont(sans(15.f));
        if (kind == 3) { double all = 0; for (auto& o : proc.gone) all += o.bytes; g.setColour(kText); g.drawText("Open a few songs first. " + String(sizeWords(all)) + " comes back when you delete them.", bar.reduced(12, 0), juce::Justification::centredLeft);
            button(g, { W - 340, H - 40, 170, 34 }, "Put everything back", false, "Puts everything back where it was.", [this] { proc.putBack(-1); }); button(g, { W - 162, H - 40, 156, 34 }, "Delete for good...", false, "Deletes these copies for good. CATalog asks first.", [this, all] { if (ask) ask("Delete for good?", String(countWords((long long) proc.gone.size())) + " copies, " + String(sizeWords(all)) + ", will be deleted. This cannot be undone. The copy you kept of each one stays.\n\nIf this folder syncs with a cloud, they are deleted there too.", "Delete", [this] { proc.deleteGone(); }); }, true); return; }
        int n = 0; double won = 0; for (auto& q : kind == 0 ? R.folders : R.sounds) for (auto& c : q.copies) if (! c.keep) { ++n; won += q.bytes; }
        g.setColour(n ? kText : kDim); g.drawText(n ? String(countWords(n)) + (kind == 0 ? (n == 1 ? " folder" : " folders") : (n == 1 ? " sound" : " sounds")) + " marked Remove on all pages, " + String(sizeWords(won)) + " to win back" : String("Nothing is marked Remove."), bar.reduced(12, 0), juce::Justification::centredLeft);
        if (n) { button(g, { W - 310, H - 40, 150, 34 }, "Keep everything", false, "Sets all of them to Keep, so you can mark only the ones you want gone.", [this] { for (auto& q : kind == 0 ? proc.doubles.folders : proc.doubles.sounds) for (auto& c : q.copies) c.keep = true; });
            button(g, { W - 152, H - 40, 146, 34 }, "Move them out...", true, "Moves the marked copies to the folder Removed by CATalog. You can put them back.", [this, n, won, noSongs] { if (ask) ask("Move " + String(countWords(n)) + (kind == 0 ? (n == 1 ? " folder?" : " folders?") : (n == 1 ? " sound?" : " sounds?")), String(noSongs ? "CATalog did not read any songs yet, so it cannot know if one of them uses these copies.\n\n" : "") + (proc.projectsAway().isEmpty() ? String() : "A folder with songs is not there now, so CATalog cannot see what those songs use.\n\n") + String(sizeWords(won)) + " moves to the folder \"Removed by CATalog\", on the same drive. Nothing is deleted, and you can put everything back in the Removed tab. The space comes back when you delete them there.", "Move them out", [this] { stop(); proc.moveOut(kind == 0); page = 0; }); }); }
    }
    // for the tests: what a click would do
    bool clickText(const String& t) { createComponentSnapshot(getLocalBounds()); for (auto& h : hots) if (h.name == t && h.fn) { auto f = h.fn; f(); return true; } return false; }
private:
    struct Hot { juce::Rectangle<int> r; String tip, name; std::function<void()> fn, twice; bool drag = false; String key, path; double len = 0; }; struct Block { int group, from, to; };
    static constexpr int kTop = 82, kHead = 30, kRow = 54, kGap = 8;
    CATalogProcessor& proc; std::vector<Hot> hots; int over = -1; std::map<String, double> at; std::map<String, int> nth; String key; bool wasOn = false, wasWork = false, waiting = false, held = false, dragPlayed = false; Hot dragging; juce::uint32 asked = 0, lastPaint = 0; juce::int64 lastWheel = 0;
    std::vector<catalog::Doubles::Group>& list() { return kind == 0 ? proc.doubles.folders : kind == 1 ? proc.doubles.sounds : proc.doubles.names; }
    std::vector<std::vector<Block>> pages()
    {
        std::vector<std::vector<Block>> p; const int room = getHeight() - kTop - (kind == 2 ? 4 : 54); if (room < 120) return p; if (kind == 3) { const int per = room / 54; for (int i = 0; i < (int) proc.gone.size(); ++i) { if (i % per == 0) p.emplace_back(); p.back().push_back({ i, 0, 0 }); } return p; }
        int used = room + 1; const auto& L = list(); for (int i = 0; i < (int) L.size(); ++i) { const int n = (int) L[(size_t) i].copies.size(), most = (room - kHead) / kRow; for (int a = 0; a < n; a += most) { const int b = juce::jmin(n, a + most), h = kHead + (b - a) * kRow + kGap; if (used + h - kGap > room) { p.emplace_back(); used = 0; } p.back().push_back({ i, a, b }); used += h; } } return p;
    }
    void turn(int d) { const int n = (int) pages().size(); page = juce::jlimit(0, juce::jmax(0, n - 1), page + d); repaint(); }
    bool hot(juce::Rectangle<int> r) const { return isMouseOver() && r.contains(getMouseXYRelative()); }
    void add(juce::Rectangle<int> r, const String& tip, std::function<void()> f, const String& name = {}) { Hot h; h.r = r; h.tip = tip; h.fn = std::move(f); h.name = name; hots.push_back(std::move(h)); }
    void button(Graphics& g, juce::Rectangle<int> r, const String& t, bool on, const String& tip, std::function<void()> f, bool danger = false)
    {
        const auto q = r.toFloat().reduced(0.5f); g.setColour(danger ? Colour(0xff2a0d18) : on ? Colour(kSelBg) : Colour(hot(r) ? kBtnHi : kBtn)); g.fillRoundedRectangle(q, 3.f); g.setColour(danger ? Colour(0xffff4f8f) : on ? Colour(kSelEdge) : Colour(kLine)); g.drawRoundedRectangle(q, 3.f, 1.f);
        g.setColour(danger ? Colour(0xffff9dc0) : on ? Colour(kSelText) : Colour(kText)); g.setFont(sans(13.f, true)); g.drawFittedText(t.toUpperCase(), r, juce::Justification::centred, 1); add(r, tip, std::move(f), t);
    }
    void big(Graphics& g, const String& a, const String& b, const String& c) { g.setColour(kText); g.setFont(sans(26.f, true)); g.drawText(a, 0, 230, getWidth(), 36, juce::Justification::centred); g.setColour(kAcc); g.setFont(sans(17.f)); g.drawFittedText(b, 120, 274, getWidth() - 240, 48, juce::Justification::centredTop, 2); g.setColour(kDim); g.setFont(sans(15.f)); g.drawText(c, 0, 332, getWidth(), 24, juce::Justification::centred); }
    bool playing(const String& k) const { return key == k && (proc.auditionPlaying() || waiting); }
    void stop() { held = false; waiting = false; if (key.isNotEmpty()) at[key] = 0; proc.hush(); }
    void play(const String& k, const String& path, double from) { key = k; waiting = true; held = false; asked = juce::Time::getMillisecondCounter(); wasOn = false; at[k] = from; proc.listen(path, from); if (onHeard) onHeard(path); }
    static String clock(double s) { const int m = (int) (s / 60); const double r = s - m * 60; return String(m) + ":" + (r < 10 ? "0" : "") + String(r, 1); }
    void icon(Graphics& g, juce::Rectangle<int> r, int k) { const auto q = r.toFloat().withSizeKeepingCentre(12.f, 12.f); const float x = q.getX(), y = q.getY(); juce::Path p; g.setColour(hot(r) ? kSelText : kText);
        if (k == 0) { p.addRectangle(x, y, 2.5f, 12.f); p.addTriangle(x + 12, y, x + 12, y + 12, x + 3.5f, y + 6); } else if (k == 1) p.addTriangle(x + 1, y, x + 1, y + 12, x + 11.5f, y + 6); else if (k == 2) { p.addRectangle(x + 1, y, 3.6f, 12.f); p.addRectangle(x + 7.4f, y, 3.6f, 12.f); } else if (k == 3) p.addRectangle(x + 1, y + 1, 10.f, 10.f); else { p.addRectangle(x + 9.5f, y, 2.5f, 12.f); p.addTriangle(x, y, x, y + 12, x + 8.5f, y + 6); } g.fillPath(p); }
    void player(Graphics& g, juce::Rectangle<int> r, const String& k, const String& path, int groupIndex, bool folder)
    {
        const auto& w = proc.waveOf(path); const double len = w.seconds, pos = juce::jlimit(0.0, juce::jmax(0.0, len), at[k]); const bool on = playing(k); const int by = r.getCentreY() - 16;
        auto step = [this, groupIndex, folder, k, path, len](int d) { if (! folder) { const double j = juce::jlimit(0.05, 5.0, len * 0.1), to = juce::jlimit(0.0, juce::jmax(0.0, len * 0.999), at[k] + d * j); if (playing(k)) play(k, path, to); else at[k] = to; return; }
            auto& gr = list()[(size_t) groupIndex]; const String id(gr.copies[0].path); int most = 0; for (auto& c : gr.copies) most = juce::jmax(most, (int) c.sounds.size()); if (most == 0) return; nth[id] = (nth[id] + d + most) % most; bool was = false; int which = 0; for (size_t c = 0; c < gr.copies.size(); ++c) { const auto ck = keyOf(gr, (int) c); if (playing(ck)) { was = true; which = (int) c; } at[ck] = 0; if (ck == k && ! was) which = (int) c; } if (was || proc.autoPlay) { const auto& so = gr.copies[(size_t) which].sounds; if (! so.empty()) play(keyOf(gr, which), String(so[(size_t) (nth[id] % (int) so.size())]), 0); } };
        const juce::Rectangle<int> b[4] = { { r.getX(), by, 30, 32 }, { r.getX() + 33, by, 30, 32 }, { r.getX() + 66, by, 30, 32 }, { r.getX() + 99, by, 30, 32 } }; for (int i = 0; i < 4; ++i) { const auto q = b[i].toFloat().reduced(0.5f); g.setColour(hot(b[i]) ? kBtnHi : kBtn); g.fillRoundedRectangle(q, 3.f); g.setColour(i == 1 && on ? kAcc : kLine); g.drawRoundedRectangle(q, 3.f, 1.f); icon(g, b[i], i == 1 ? (on ? 2 : 1) : i == 2 ? 3 : i == 3 ? 4 : 0); }
        add(b[0], folder ? "The sound before this one. Every copy of this folder moves along, so you compare the same sound." : "Jump back a little. Double click: back to the start.", [step] { step(-1); }); if (! folder) hots.back().twice = [this, k, path] { if (playing(k)) play(k, path, 0); else at[k] = 0; };
        add(b[1], "Play this copy from where the line is. Click again to pause.", [this, k, path, len] { if (playing(k)) { if (proc.auditionPlaying()) at[k] = proc.auditionSeconds(); held = true; waiting = false; wasOn = false; proc.hush(); } else play(k, path, at[k] >= len * 0.995 ? 0.0 : at[k]); }, "play:" + path); add(b[2], "Stop and go back to the start.", [this, k] { if (playing(k)) stop(); at[k] = 0; }); add(b[3], folder ? "The next sound in this folder." : "Jump forward a little.", [step] { step(1); });
        const juce::Rectangle<int> v(r.getX() + 136, r.getY() + 5, r.getWidth() - 136 - 96, r.getHeight() - 10); g.setColour(kDisp); g.fillRoundedRectangle(v.toFloat(), 3.f); const auto in = v.reduced(1); const float mid = (float) in.getCentreY(), amp = in.getHeight() * 0.46f; const double part = len > 0 ? pos / len : 0;
        if (! w.peaks.empty()) for (int i = 0; i < in.getWidth(); ++i) { const float h = juce::jmax(0.5f, juce::jmin(1.f, w.peaks[(size_t) (i * (int) w.peaks.size() / in.getWidth())]) * amp); g.setColour((double) i / in.getWidth() < part ? Colour(kAcc) : kAcc.withAlpha(0.42f)); g.fillRect((float) (in.getX() + i), mid - h, 1.f, 2 * h); } else { g.setColour(kDim); g.setFont(sans(12.f)); g.drawText(w.ready ? "this file cannot be played" : "...", in, juce::Justification::centred); }
        if (part > 0) { g.setColour(juce::Colours::white); g.fillRect((float) in.getX() + (float) part * (float) in.getWidth() - 1.f, (float) in.getY(), 2.f, (float) in.getHeight()); } g.setColour(on ? kAcc : kLine); g.drawRoundedRectangle(v.toFloat().reduced(0.5f), 3.f, 1.f);
        if (folder) { const auto n = juce::File(path).getFileName(); const auto f = sans(11.5f); const int nw = juce::jmin(v.getWidth() - 8, juce::roundToInt(juce::GlyphArrangement::getStringWidth(f, n)) + 8); g.setColour(Colour(0xb0000000)); g.fillRect(v.getX() + 3, v.getY() + 2, nw, 15); g.setColour(kText); g.setFont(f); g.drawText(n, v.getX() + 7, v.getY() + 2, nw - 6, 15, juce::Justification::centredLeft, true); }
        Hot h; h.r = v; h.tip = "Click or drag to listen from any spot."; h.drag = true; h.key = k; h.path = path; h.len = len; hots.push_back(h); g.setFont(mono(10.5f)); g.setColour(on ? kGold : kDim); g.drawText(clock(pos) + " / " + clock(len), v.getRight() + 2, r.getY(), 94, r.getHeight(), juce::Justification::centredRight);
    }
    static String keyOf(const catalog::Doubles::Group& g, int c) { return String(g.copies[(size_t) c].path); }
    int paintGroup(Graphics& g, const Block& b, int y)
    {
        auto& q = list()[(size_t) b.group]; const int W = getWidth(), h = kHead + (b.to - b.from) * kRow; const juce::Rectangle<int> r(0, y, W, h); g.setColour(kField); g.fillRoundedRectangle(r.toFloat(), 4.f); g.setColour(kLine); g.drawRoundedRectangle(r.toFloat().reduced(0.5f), 4.f, 1.f); g.drawHorizontalLine(y + kHead - 1, 1.f, (float) W - 1);
        const auto f = sans(15.f, true); const String t(q.title); const int tw = juce::jmin(360, juce::roundToInt(juce::GlyphArrangement::getStringWidth(f, t)) + 4); g.setColour(kText); g.setFont(f); g.drawText(t, 12, y, tw, kHead, juce::Justification::centredLeft, true); g.setColour(kDim); g.setFont(sans(13.f)); g.drawText(String(q.why), 24 + tw, y, W - tw - 130, kHead, juce::Justification::centredLeft, true); if (kind != 2) { g.setColour(kGold); g.setFont(mono(12.f)); g.drawText(String(sizeWords(q.bytes)) + (q.copies.size() > 2 ? " each" : ""), W - 110, y, 98, kHead, juce::Justification::centredRight); }
        y += kHead; const int pw = 452;
        for (int i = b.from; i < b.to; ++i, y += kRow)
        {
            auto& c = q.copies[(size_t) i]; if (i > b.from) { g.setColour(kLine.withAlpha(0.5f)); g.drawHorizontalLine(y, 1.f, (float) W - 1); } const juce::Rectangle<int> kb(12, y + 13, 76, 28);
            if (kind == 2) { g.setColour(kDim); g.setFont(sans(13.f)); g.drawText("different", kb, juce::Justification::centredLeft); }
            else if (c.fixed) { g.setColour(kAcc); g.setFont(sans(13.f, true)); g.drawText("STAYS", kb, juce::Justification::centred); add(kb, "This one has more in it than the other, so it always stays."  , {}); }
            else button(g, kb, c.keep ? "Keep" : "Remove", c.keep, c.keep ? "This copy stays. Click to mark it Remove. One copy always stays." : "This copy moves out when you click Move them out. Click to keep it.", [this, gi = b.group, i] { toggle(gi, i); }, ! c.keep);
            const int tx = 100, w = W - tx - pw - 22; g.setColour(kText); g.setFont(sans(14.f)); g.drawText(String(c.name), tx, y + 4, w, 17, juce::Justification::centredLeft, true); g.setColour(kDim); g.setFont(sans(12.f)); g.drawText("in " + String(c.in), tx, y + 20, w, 15, juce::Justification::centredLeft, true);
            g.setColour(c.used ? kAcc : c.rack ? kGold : kDim); g.drawText(c.used ? "used in " + String(c.used) + (c.used == 1 ? " project or rack" : " projects or racks") : c.rack ? String("belongs to a kit beside it") : String("not used in a project"), tx, y + 34, w, 15, juce::Justification::centredLeft, true); add({ tx, y + 2, w, kRow - 4 }, String(c.path), {});
            String path(c.path); if (kind == 0) { if (c.sounds.empty()) continue; path = String(c.sounds[(size_t) (nth[String(q.copies[0].path)] % (int) c.sounds.size())]); } player(g, { W - pw - 10, y, pw, kRow }, keyOf(q, i), path, b.group, kind == 0);
        }
        return y + kGap;
    }
    void paintGone(Graphics& g, int i, int y)
    {
        const auto& o = proc.gone[(size_t) i]; const int W = getWidth(); const juce::Rectangle<int> r(0, y, W, 46); g.setColour(kField); g.fillRoundedRectangle(r.toFloat(), 4.f); g.setColour(kLine); g.drawRoundedRectangle(r.toFloat().reduced(0.5f), 4.f, 1.f); button(g, { 12, y + 8, 90, 30 }, "Put back", false, "Moves it back to exactly where it was.", [this, i] { proc.putBack(i); });
        g.setColour(kText); g.setFont(sans(14.f)); g.drawText(juce::File(o.from).getFileName() + "   in " + juce::File(o.from).getParentDirectory().getFullPathName(), 116, y + 5, W - 230, 18, juce::Justification::centredLeft, true); g.setColour(kDim); g.setFont(sans(12.f)); g.drawText("The copy you kept: " + o.kept, 116, y + 24, W - 230, 16, juce::Justification::centredLeft, true); g.setColour(kGold); g.setFont(mono(12.f)); g.drawText(String(sizeWords(o.bytes)), W - 110, y, 98, 46, juce::Justification::centredRight);
    }
    void toggle(int gi, int i)
    {
        auto& q = list()[(size_t) gi]; auto& c = q.copies[(size_t) i]; if (! c.keep) { c.keep = true; return; } int kept = 0; for (auto& k : q.copies) kept += k.keep; if (kept < 2) { if (ask) ask("One copy stays", "This is the last copy marked Keep. Mark another one Keep first.", {}, {}); return; }
        auto off = [this, gi, i] { auto& k = list()[(size_t) gi].copies[(size_t) i]; k.keep = false; proc.markAgain(); if (k.keep && ask) ask("This one has to stay", "Some of its sounds are in no other copy that stays, because of something else you marked Remove.", {}, {}); repaint(); };
        if (c.used || c.rack) { if (ask) ask(c.used ? "A project uses this copy" : "A kit belongs to this copy", c.used ? String(c.used) + (c.used == 1 ? " project or rack looks" : " projects or racks look") + " for the sounds in this place. If you move this copy out, it will ask where the samples went." : String("There is a sampler kit beside this folder that CATalog cannot read. It probably plays these sounds from here."), "Remove anyway", off); return; } off();
    }
};

// Guide, Settings and About open inside the window, in the window's own look. Click beside the card or press Escape to close it.
class Card : public juce::Component
{
public:
    struct Row { String title, text; std::vector<std::pair<String, std::function<void()>>> buttons; int on = -1; bool side = false; };      // side: one line of text with its button at the end, for lists
    String title; std::vector<Row> rows; std::function<void()> onClose;
    Card() { setWantsKeyboardFocus(true); addAndMakeVisible(close); close.onClick = [this] { if (onClose) onClose(); }; }
    void build()
    {
        pills.clear(); y0.clear(); int y = 58; const int w = 620;
        for (auto& r : rows)
        {
            if (r.side && ! r.buttons.empty()) { auto p = std::make_unique<Pill>(r.buttons[0].first); const int bw = juce::roundToInt(juce::GlyphArrangement::getStringWidth(sans(13.f, true), r.buttons[0].first.toUpperCase())) + 26; p->setBounds(w - 22 - bw, y, bw, 30); p->onClick = r.buttons[0].second; addAndMakeVisible(*p); pills.push_back(std::move(p)); y0.push_back({ y, w - 54 - bw }); y += 36; continue; }
            int h = 0; if (r.text.isNotEmpty()) { juce::GlyphArrangement ga; ga.addJustifiedText(sans(15.f), r.text, 0, 0, (float) (w - 44), juce::Justification::left); h = juce::roundToInt(ga.getBoundingBox(0, -1, true).getHeight()) + 8; }
            y0.push_back({ y, h }); int by = y + (r.title.isNotEmpty() ? 24 : 0) + h, x = 0;
            for (size_t i = 0; i < r.buttons.size(); ++i) { auto p = std::make_unique<Pill>(r.buttons[i].first); const int bw = juce::roundToInt(juce::GlyphArrangement::getStringWidth(sans(13.f, true), r.buttons[i].first.toUpperCase())) + 26; if (x > 0 && x + bw > w - 44) { x = 0; by += 40; } p->setBounds(22 + x, by, bw, 32); x += bw + 8; p->setToggleState((int) i == r.on, juce::dontSendNotification); p->onClick = r.buttons[i].second; addAndMakeVisible(*p); pills.push_back(std::move(p)); }
            y = by + (r.buttons.empty() ? 6 : 46);
        }
        box = { 0, 0, w, y + 54 }; resized(); repaint();
    }
    void resized() override { const auto old = box.getPosition(); box = box.withCentre(getLocalBounds().getCentre()); const auto d = box.getPosition() - (moved ? old : juce::Point<int>()); moved = true; for (auto& p : pills) p->setTopLeftPosition(p->getPosition() + d); close.setBounds(box.getRight() - 112, box.getBottom() - 48, 90, 32); }
    void rebuilt() { moved = false; }
    void paint(Graphics& g) override
    {
        g.fillAll(Colour(0xa0000000)); g.setColour(kPanel); g.fillRoundedRectangle(box.toFloat(), 6.f); g.setColour(kLine); g.drawRoundedRectangle(box.toFloat().reduced(0.5f), 6.f, 1.f);
        g.setColour(kTitle); g.setFont(sans(23.f, true)); g.drawText(title.toUpperCase(), box.getX() + 22, box.getY() + 14, 500, 30, juce::Justification::left);
        for (size_t i = 0; i < rows.size() && i < y0.size(); ++i) { int y = box.getY() + y0[i].first; if (rows[i].side) { g.setColour(rows[i].on == 0 ? Colour(kGold) : Colour(kText)); g.setFont(sans(15.f)); const String pre = rows[i].on == 0 ? "Not there now: " : ""; String t = pre + rows[i].text; for (int k = 1; k < rows[i].text.length() && juce::GlyphArrangement::getStringWidth(sans(15.f), t) > (float) y0[i].second; ++k) t = pre + "..." + rows[i].text.substring(k); g.drawText(t, box.getX() + 22, y, y0[i].second, 30, juce::Justification::centredLeft); continue; }      // the end of a path says more than its start if (rows[i].title.isNotEmpty()) { g.setColour(kAcc); g.setFont(sans(14.f, true)); g.drawText(rows[i].title.toUpperCase(), box.getX() + 22, y, 560, 20, juce::Justification::left); y += 24; }
            if (rows[i].text.isNotEmpty()) { g.setColour(kText); g.setFont(sans(15.f)); g.drawMultiLineText(rows[i].text, box.getX() + 22, y + 13, box.getWidth() - 44); } }
    }
    void mouseDown(const juce::MouseEvent& e) override { if (! box.contains(e.getPosition()) && onClose) onClose(); }
    bool keyPressed(const juce::KeyPress& k) override { if (k == juce::KeyPress::escapeKey && onClose) { onClose(); return true; } return false; }
private:
    Pill close { "Close" }; std::vector<std::unique_ptr<Pill>> pills; std::vector<std::pair<int, int>> y0; juce::Rectangle<int> box; bool moved = false;
};

class CATalogEditor : public juce::AudioProcessorEditor, private juce::ListBoxModel, private juce::TextEditor::Listener, private juce::Timer
{
public:
    explicit CATalogEditor(CATalogProcessor& p) : AudioProcessorEditor(p), proc(p), gate(*this)
    {
        setLookAndFeel(&laf); addAndMakeVisible(content); content.addAndMakeVisible(body); auto& c = body;
        for (auto* b : { &guide, &settings, &about }) content.addAndMakeVisible(*b);
        const char* tn[] = { "Library", "Stems", "Doubles" };
        for (int i = 0; i < 3; ++i) { tabs[i] = std::make_unique<Pill>(tn[i]); content.addAndMakeVisible(*tabs[i]); tabs[i]->setRadioGroupId(11); tabs[i]->setClickingTogglesState(true); tabs[i]->onClick = [this, i] { setTab(i); }; }
        tabs[0]->setToggleState(true, juce::dontSendNotification); tabs[2]->setTooltip("Finds folders and sounds you have twice, lets you listen, and tidies up. Nothing is deleted: removed copies go to a folder, and you can put them back.");
        c.addChildComponent(doublesPane); doublesPane.onAddProjects = [this] { songsAt = 0; songsCard(); };
        doublesPane.onHeard = [this](const String& path) { const auto p = path.toStdString(); for (auto& s : proc.library.samples) if (s.path == p) { selRel = s.rel; proc.sampleBpm = (float) s.bpm; stemPlaying = false; updateSelection(); body.repaint(864, 0, kContentW - 864, kBaseH); break; } };
        doublesPane.ask = [this](const String& title, const String& text, const String& yes, std::function<void()> f) { juce::Component::SafePointer<CATalogEditor> sp(this); auto shut = [sp] { juce::MessageManager::callAsync([sp] { if (sp != nullptr) sp->card.setVisible(false); }); }; Card::Row row { "", text, {}, -1 }; if (yes.isNotEmpty()) row.buttons.push_back({ yes, [f, shut] { f(); shut(); } }); show(title, { row }); };
        for (auto* b : { &importB, &playB, &loopB, &autoB, &syncB, &favB }) c.addAndMakeVisible(*b);
        for (auto* s : { &pitchS, &volS, &bpmS }) { c.addAndMakeVisible(*s); s->setSliderStyle(juce::Slider::RotaryVerticalDrag); s->setTextBoxStyle(juce::Slider::NoTextBox, false, 0, 0); }
        c.addAndMakeVisible(spectrum); c.addAndMakeVisible(level); c.addAndMakeVisible(stemsPane);
        spectrum.source = [this](float* d, int n) { proc.copyRecent(d, n); }; spectrum.setTooltip("What is playing right now: frequency from 30 Hz to 16 kHz, level in dB.");
        level.setTooltip("Output level, left and right.");
        pitchS.setRange(-12.0, 12.0, 1.0); pitchS.setValue(proc.pitchSt.load()); pitchS.setDoubleClickReturnValue(true, 0.0); pitchS.setTooltip("Pitch in semitones. Like tape: the sample also gets faster or slower.");
        volS.setRange(-24.0, 6.0, 0.1); volS.setValue(proc.volDb.load()); volS.setDoubleClickReturnValue(true, 0.0); volS.setTooltip("Preview volume in dB. Only for listening: it does not change the file you drag out.");
        bpmS.setRange(60.0, 200.0, 0.1); bpmS.setValue(proc.hostBpm.load()); bpmS.setDoubleClickReturnValue(true, 128.0); bpmS.setTooltip("Tempo to sync to. Follows the host tempo (plugin) until you turn this knob; double click to reset.");
        pitchS.onValueChange = [this] { proc.pitchSt = (float) pitchS.getValue(); body.repaint(); };
        volS.onValueChange = [this] { proc.volDb = (float) volS.getValue(); body.repaint(); };
        bpmS.onValueChange = [this] { proc.hostBpm = (float) bpmS.getValue(); if (!settingBpmFromHost) bpmTouched = true; body.repaint(); };
        syncB.setClickingTogglesState(true); autoB.setClickingTogglesState(true); autoB.setToggleState(proc.autoPlay, juce::dontSendNotification); syncB.setToggleState(proc.syncOn, juce::dontSendNotification); loopB.setToggleState(proc.auditionLoop(), juce::dontSendNotification);
        syncB.setTooltip("Play the sample at the tempo on the knob (needs a BPM on the sample). Speed and pitch move together.");
        autoB.setTooltip("Play a sample as soon as you select it.");
        syncB.onClick = [this] { proc.syncOn = syncB.getToggleState(); body.repaint(); }; autoB.onClick = [this] { proc.autoPlay = autoB.getToggleState(); };
        stemsPane.onPlay = [this](const String& rel) { if (auto* s = proc.library.byRel(rel.toStdString())) { proc.sampleBpm = (float) s->bpm; stemPlaying = true; proc.select(*s, true); } };
        for (auto* l : std::initializer_list<juce::ListBox*> { &folderList, &tagList, &table }) c.addAndMakeVisible(*l);
        for (auto* x : { &search }) c.addAndMakeVisible(*x);
        for (auto* cb : { &genreBox, &keyBox, &sortBox, &typeBox }) c.addAndMakeVisible(*cb);
        c.addAndMakeVisible(favOnly); c.addAndMakeVisible(typeChips); c.addAndMakeVisible(wave); c.addAndMakeVisible(dragPad); c.addAndMakeVisible(selTags); c.addAndMakeVisible(addTag);
        favOnly.setClickingTogglesState(true); loopB.setClickingTogglesState(true);
        folderModel.o = this; tagModel.o = this; tagModel.tags = true;
        folderList.setModel(&folderModel); tagList.setModel(&tagModel); table.setModel(this);
        folderList.setRowHeight(22); tagList.setRowHeight(22); table.setRowHeight(26);
        for (auto* l : std::initializer_list<juce::ListBox*> { &folderList, &tagList, &table }) { l->setColour(juce::ListBox::backgroundColourId, kField); l->setColour(juce::ListBox::outlineColourId, kEdge); l->setOutlineThickness(1); }
        search.setTextToShowWhenEmpty("Search names, tags, type...", kDim); search.addListener(this); search.setColour(juce::TextEditor::backgroundColourId, kField);
        addTag.setTextToShowWhenEmpty("+ tag", kDim); addTag.setColour(juce::TextEditor::backgroundColourId, kField);
        addTag.onReturnKey = [this] { if (auto* s = selected()) { catalog::Library::addTag(*s, addTag.getText().toStdString()); proc.saveMeta(); addTag.clear(); refresh(); } };
        sortBox.addItemList({ "Name", "BPM", "Key", "Rating", "Size" }, 1); sortBox.setSelectedId(1, juce::dontSendNotification);
        for (auto* cb : { &genreBox, &keyBox, &sortBox }) cb->onChange = [this] { refresh(); };
        favOnly.onClick = [this] { refresh(); };
        typeBox.setTooltip("Fix the type of the selected sample. Your choice is kept in the library file and wins over the guess.");
        typeBox.onChange = [this] { if (auto* s = selected()) { catalog::Library::setType(*s, typeBox.getSelectedId() > 1 ? typeBox.getText().toStdString() : std::string()); proc.saveMeta(); refreshSoon(); } };
        importB.setTooltip("Adds a folder and everything in its subfolders. You can add as many as you like.");
        playB.setTooltip(CATalogProcessor::isEffect ? "Play the selected sample from the start, on top of the sound of this track." : "Play the selected sample from the start. The keys of your keyboard play it too: C3 (note 60) is the original pitch."); loopB.setTooltip("Repeat the sample while it plays.");
        favB.setTooltip("Mark as favourite (double click a row does the same)."); dragPad.setTooltip("Drag the selected sample onto a track in your DAW.");
        importB.onClick = [this] { pick("Pick a sample folder (subfolders are included)", [this](const juce::File& f) { proc.importFolder(f); refresh(); }); };
        playB.onClick = [this] { if (auto* s = selected()) { proc.sampleBpm = (float) s->bpm; if (stemPlaying) { stemPlaying = false; proc.select(*s, true); } else proc.replay(); } };
        loopB.onClick = [this] { proc.setAuditionLoop(loopB.getToggleState()); };
        favB.onClick = [this] { if (auto* s = selected()) { s->fav = !s->fav; proc.saveMeta(); refresh(); } };
        guide.onClick = [this] { showGuide(); }; settings.onClick = [this] { showSettings(); }; about.onClick = [this] { showAbout(); };
        guide.setTooltip("Quick guide: what each part does."); settings.setTooltip("Colour look, info bubbles and eco mode."); about.setTooltip("About Studio 87, the version, updates and support.");
        typeChips.onClick = [this](const String& v) { typeFilter = v == typeFilter ? String() : v; refresh(); };
        selTags.onClick = [this](const String& v) { if (auto* s = selected()) { catalog::Library::removeTag(*s, v.toStdString()); proc.saveMeta(); refresh(); } };
        dragPad.fileToDrag = [this] { auto* s = selected(); return s ? juce::File(String(s->path)) : juce::File(); };
        constrainer.setFixedAspectRatio((double) kBaseW / kBaseH); constrainer.setSizeLimits(kBaseW / 2, kBaseH / 2, kBaseW * 2, kBaseH * 2);
        setConstrainer(&constrainer); setResizable(true, true); setSize(kBaseW, kBaseH);
        gate.onFrame = [this] { tick(); }; gate.start(20);
        if (const char* f = std::getenv("CAT_TOUR_LOAD"))   // documentation tool for the screenshots, never set for users
            juce::Timer::callAfterDelay(1200, [sp = juce::Component::SafePointer<CATalogEditor>(this), path = String(f)] {
                if (sp == nullptr) return; sp->proc.importFolder(juce::File(path)); juce::Timer::callAfterDelay(4000, [sp] { if (sp != nullptr) { sp->refresh(); sp->table.selectRow(std::min(2, std::max(0, (int) sp->rows.size() - 1))); } }); });
        content.addChildComponent(card); card.onClose = [this] { card.setVisible(false); proc.songsOpen = false; }; proc.open(); applyPrefs(); startTimerHz(15); refresh(); setTab(0);
    }
    ~CATalogEditor() override { proc.songsOpen = false; stopTimer(); setLookAndFeel(nullptr); }
    void paint(Graphics& g) override { g.fillAll(kBg); catui::drawWoodCheeks(g, getLocalBounds(), juce::roundToInt(kCheek * scale())); }
    void resized() override { const float s = scale(); content.setBounds(juce::roundToInt(kCheek * s), 0, kContentW, kBaseH); content.setTransform(juce::AffineTransform::scale(s)); layout(); }
    void mouseDoubleClick(const juce::MouseEvent& e) override { const auto p = e.getEventRelativeTo(this).getPosition(); if (p.x < kCheek * scale() || p.x > getWidth() - kCheek * scale()) setSize(kBaseW, kBaseH); }

    // table model
    int getNumRows() override { return (int) rows.size(); }
    void paintListBoxItem(int row, Graphics& g, int w, int h, bool sel) override
    {
        if (row < 0 || row >= (int) rows.size()) return; const auto& s = *rows[(size_t) row];
        if (sel) g.fillAll(kAcc.withAlpha(0.14f)); else if (row % 2) g.fillAll(Colour(0x10ffffff));
        { juce::Path st; st.addStar({ 15.f, (float) h * 0.5f }, 5, 3.6f, 8.f); if (s.fav) { g.setColour(kGold); g.fillPath(st); } else { g.setColour(kDim.withAlpha(0.6f)); g.strokePath(st, juce::PathStrokeType(1.f)); } }
        g.setColour(kText); g.setFont(sans(14.f)); g.drawText(String(s.name), colName, 0, colType - colName - 6, h, juce::Justification::centredLeft, true);
        g.setColour(kDim); g.setFont(sans(13.f)); g.drawText(s.type.empty() ? "?" : String(s.type), colType, 0, colGenre - colType, h, juce::Justification::centredLeft, true);
        g.drawText(String(s.genre), colGenre, 0, colBpm - colGenre, h, juce::Justification::centredLeft, true);
        g.setColour(kGold); g.setFont(mono(13.f)); g.drawText(s.bpm > 0 ? String(juce::roundToInt(s.bpm)) : String(), colBpm, 0, colKey - colBpm, h, juce::Justification::centredLeft);
        g.drawText(String(s.key), colKey, 0, colLen - colKey, h, juce::Justification::centredLeft);
        g.setColour(kDim); if (s.duration > 0) g.drawText(String(s.duration, 1) + " s", colLen, 0, colTags - colLen, h, juce::Justification::centredLeft);
        String t; for (auto& x : s.tags) t << (t.isEmpty() ? "" : ", ") << x; g.setFont(sans(12.f)); g.drawText(t, colTags, 0, w - colTags - 6, h, juce::Justification::centredLeft, true);
    }
    void listBoxItemClicked(int row, const juce::MouseEvent& e) override
    {
        if (row < 0 || row >= (int) rows.size() || e.x >= 30) return; auto* s = proc.library.byRel(rows[(size_t) row]->rel); if (s) { s->fav = !s->fav; proc.saveMeta(); refresh(); }
    }
    void listBoxItemDoubleClicked(int row, const juce::MouseEvent&) override { if (row >= 0 && row < (int) rows.size()) { auto* s = proc.library.byRel(rows[(size_t) row]->rel); if (s) { s->fav = !s->fav; proc.saveMeta(); refresh(); } } }
    void selectedRowsChanged(int row) override
    {
        if (row < 0 || row >= (int) rows.size()) return; selRel = rows[(size_t) row]->rel; proc.sampleBpm = (float) rows[(size_t) row]->bpm; stemPlaying = false; wave.peaks.clear(); wave.message = "Loading..."; wave.repaint(); proc.select(*rows[(size_t) row], autoB.getToggleState()); updateSelection(); updatePanes(); content.repaint();
    }
    void textEditorTextChanged(juce::TextEditor&) override { refresh(); }

private:
    struct ListModel : juce::ListBoxModel
    {
        CATalogEditor* o = nullptr; bool tags = false;
        int getNumRows() override { return tags ? (int) o->tagItems.size() : (int) o->folderItems.size(); }
        void paintListBoxItem(int row, Graphics& g, int w, int h, bool sel) override
        {
            const auto& it = tags ? o->tagItems : o->folderItems; if (row < 0 || row >= (int) it.size()) return;
            const bool on = tags ? o->tagSel.count(it[(size_t) row].value.toStdString()) > 0 : sel;
            if (on) g.fillAll(kSelBg); g.setColour(on ? kSelText : kText); g.setFont(sans(13.f));
            g.drawText(it[(size_t) row].label, 8 + it[(size_t) row].indent * 12, 0, w - 50, h, juce::Justification::centredLeft, true);
            g.setColour(kDim); g.drawText(String(it[(size_t) row].count), w - 44, 0, 38, h, juce::Justification::centredRight);
        }
        void listBoxItemClicked(int row, const juce::MouseEvent&) override
        {
            if (tags) { if (row < 0 || row >= (int) o->tagItems.size()) return; const auto v = o->tagItems[(size_t) row].value.toStdString(); if (!o->tagSel.erase(v)) o->tagSel.insert(v); o->refresh(); }
            else { if (row < 0 || row >= (int) o->folderItems.size()) return; o->folderSel = o->folderItems[(size_t) row].value; o->refresh(); }
        }
    };
    struct Item { String label, value; int count = 0, indent = 0; };

    CATalogProcessor& proc; s87::SodaLook laf; juce::ComponentBoundsConstrainer constrainer; catui::RenderGate gate;
    struct Content : juce::Component { CATalogEditor& o; explicit Content(CATalogEditor& e) : o(e) {} void paint(Graphics& g) override { o.paintContent(g); } } content { *this };
    Pill guide { "Guide" }, settings { "Settings" }, about { "About & Support" }, importB { "Import folder" }, playB { "Play" }, loopB { "Loop" }, autoB { "Auto-play" }, syncB { "Sync" }, favB { "Favourite" }, favOnly { "Favourites" };
    std::unique_ptr<Pill> tabs[3]; DoublesPane doublesPane { proc }; int shownDoubles = 0; int tab = 0; juce::Slider pitchS, volS, bpmS; bool bpmTouched = false, settingBpmFromHost = false; SpectrumView spectrum; LevelView level; StemsPane stemsPane;
    struct Body : juce::Component { CATalogEditor& o; explicit Body(CATalogEditor& e) : o(e) {} void paint(Graphics& g) override { o.paintBody(g); } } body { *this };
    struct Table : juce::ListBox      // an empty table says what is going on, in big letters
    {
        String big, big2; double bar = -1.0;
        void paintOverChildren(Graphics& g) override
        {
            juce::ListBox::paintOverChildren(g); if (big.isEmpty()) return; auto r = getLocalBounds().reduced(50, 0); const auto lines = juce::StringArray::fromLines(big);
            g.setColour(kText); g.setFont(sans(24.f, true)); g.drawFittedText(lines[0], r.removeFromTop(230).removeFromBottom(90), juce::Justification::centredBottom, 3);
            g.setColour(kAcc); g.setFont(sans(18.f)); g.drawFittedText(lines[1], r.removeFromTop(52).withTrimmedTop(6), juce::Justification::centredTop, 2);
            g.setColour(kDim); g.setFont(sans(14.f)); g.drawFittedText(big2, r.removeFromTop(bar >= 0 ? 64 : 44).withTrimmedTop(bar >= 0 ? 34 : 0), juce::Justification::centredTop, 2);
            if (bar >= 0) drawBar(g, { 70.f, 292.f, (float) getWidth() - 140.f, 12.f }, bar);
        }
    };
    juce::ListBox folderList, tagList; Table table; ListModel folderModel, tagModel; juce::TextEditor search, addTag; juce::ComboBox genreBox, keyBox, sortBox, typeBox;
    ChipBar typeChips, selTags; WaveView wave; DragPad dragPad;
    Card card; std::unique_ptr<juce::TooltipWindow> tips; int shownLook = 0; bool shownEco = false, shownTips = true;
    String noteLine, lastNoteText, barText; bool noteBad = false; juce::uint32 noteSince = 0; double bar = -1.0;
    std::vector<const catalog::Sample*> rows; std::vector<Item> folderItems, tagItems; std::set<std::string> tagSel; String folderSel, typeFilter, selRel, statusLine;
    std::unique_ptr<juce::FileChooser> chooser; size_t lastCount = (size_t) -1; juce::uint32 lastRefresh = 0, refreshCost = 0, lastCountShown = 0; bool dirty = false, wasScanning = false, stemPlaying = false; std::vector<catalog::Library::Stem> stems;
    static constexpr int colName = 32, colType = 236, colGenre = 296, colBpm = 358, colKey = 400, colLen = 440, colTags = 496, cx0 = 258;

    void refreshSoon() { juce::Component::SafePointer<CATalogEditor> sp(this); juce::MessageManager::callAsync([sp] { if (sp != nullptr) sp->refresh(); }); }      // not from inside the menu's own callback
    float scale() const { return (float) getWidth() / (float) kBaseW; }
    catalog::Sample* selected() { return selRel.isEmpty() ? nullptr : proc.library.byRel(selRel.toStdString()); }
    void pick(const String& title, std::function<void(const juce::File&)> done)
    {
        const auto home = juce::File::getSpecialLocation(juce::File::userHomeDirectory); juce::File from = home; if (! proc.library.roots.empty()) if (const auto r = juce::File(String(proc.library.roots.back())).getParentDirectory(); r.isDirectory()) from = r;      // start next to the last folder you added
        chooser = std::make_unique<juce::FileChooser>(title, from);
        chooser->launchAsync(juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectDirectories, [done](const juce::FileChooser& c) { if (c.getResult() != juce::File()) done(c.getResult()); });      // nothing picked = cancelled; a folder that cannot be opened gets a message
    }
    void layout()
    {
        guide.setBounds(794, 20, 90, 34); settings.setBounds(892, 20, 100, 34); about.setBounds(1000, 20, 130, 34);
        for (int i = 0; i < 3; ++i) tabs[i]->setBounds(14 + i * 372, 90, 368, 32);
        body.setBounds(0, kBodyY, kContentW, kBaseH - kBodyY);
        const int lx = 14, lw = 230, cx = cx0, cw = 600, rx = 874, rw = 252;
        importB.setBounds(lx, 106, lw, 34);
        folderList.setBounds(lx, 170, lw, 344); tagList.setBounds(lx, 546, lw, 160);
        typeChips.setBounds(cx, 106, cw, 50); search.setBounds(cx, 160, 200, 28); genreBox.setBounds(cx + 208, 160, 110, 28); keyBox.setBounds(cx + 324, 160, 80, 28); sortBox.setBounds(cx + 410, 160, 90, 28); favOnly.setBounds(cx + 506, 160, 94, 28);
        table.setBounds(cx, 226, cw, 480);
        stemsPane.setBounds(cx, 92, cw, 614); doublesPane.setBounds(lx, 92, 844, 642);
        wave.setBounds(rx, 128, rw, 90); playB.setBounds(rx, 226, 72, 30); loopB.setBounds(rx + 78, 226, 64, 30); autoB.setBounds(rx + 148, 226, 104, 30);
        spectrum.setBounds(rx, 262, rw, 62);
        pitchS.setBounds(rx, 332, 44, 44); volS.setBounds(rx + 126, 332, 44, 44); bpmS.setBounds(rx, 384, 44, 44); syncB.setBounds(rx + 126, 392, 80, 30);
        typeBox.setBounds(rx, 436, 160, 28); selTags.setBounds(rx, 506, rw, 52); addTag.setBounds(rx, 562, 100, 24);
        favB.setBounds(rx, 594, 120, 30); dragPad.setBounds(rx, 632, rw, 40); level.setBounds(rx, 708, rw, 28);
    }
    void setTab(int t)
    {
        tab = t; const bool lib = t == 0;
        for (auto* x : std::initializer_list<juce::Component*> { &typeChips, &search, &genreBox, &keyBox, &sortBox, &favOnly, &table }) x->setVisible(lib);
        for (auto* x : std::initializer_list<juce::Component*> { &importB, &folderList, &tagList }) x->setVisible(t != 2); doublesPane.setVisible(t == 2); stemsPane.setVisible(t == 1); updatePanes(); body.repaint();
    }
    // ----- cards and preferences -----
    // The list of folders with songs: one for each DAW, or as many as you have.
    void songsCard()
    {
        juce::Component::SafePointer<CATalogEditor> sp(this); const auto later = [sp](std::function<void(CATalogEditor&)> f) { return [sp, f] { juce::MessageManager::callAsync([sp, f] { if (sp != nullptr) f(*sp); }); }; };      // a button never deletes itself while it is being clicked
        const auto home = juce::File::getSpecialLocation(juce::File::userHomeDirectory).getFullPathName(); const auto& L = proc.projectDirs; const int per = 8, n = (int) L.size(); songsAt = juce::jlimit(0, juce::jmax(0, (n - 1) / per), songsAt); std::vector<Card::Row> r;
        r.push_back({ "", "Add every folder with songs: one for Ableton Live, one for FL Studio, and so on. Subfolders are included. CATalog only reads them, to keep the sounds they use.", {}, -1 });
        for (int i = songsAt * per; i < juce::jmin(n, (songsAt + 1) * per); ++i) { const String p(L[(size_t) i]); const bool away = ! juce::File(p).isDirectory(); Card::Row q { "", p.startsWith(home) ? "~" + p.substring(home.length()) : p, { { "Take off", later([s = L[(size_t) i]](CATalogEditor& e) { e.proc.removeProjectFolder(s); e.songsCard(); }) } }, away ? 0 : -1 }; q.side = true; r.push_back(std::move(q)); }
        Card::Row end { "", "", { { "Add a folder", later([](CATalogEditor& e) { e.pick("Pick a folder with songs (subfolders are included)", [p = juce::Component::SafePointer<CATalogEditor>(&e)](const juce::File& f) { if (p == nullptr) return; p->proc.addProjectFolder(f); p->songsAt = 9999; if (p->card.isVisible()) p->songsCard(); }); }) } }, -1 }; if (n > per) end.buttons.push_back({ "Next page (" + String(songsAt + 1) + " of " + String((n - 1) / per + 1) + ")", later([all = (n - 1) / per + 1](CATalogEditor& e) { e.songsAt = (e.songsAt + 1) % all; e.songsCard(); }) }); r.push_back(std::move(end));
        show("My projects", std::move(r)); proc.songsOpen = true;
    }
    int songsAt = 0;
    void show(const String& title, std::vector<Card::Row> rows) { proc.songsOpen = false; card.title = title; card.rows = std::move(rows); card.rebuilt(); card.setBounds(content.getLocalBounds()); card.build(); card.setVisible(true); card.toFront(true); }
    static void web(const char* url) { juce::URL(url).launchInDefaultBrowser(); }
    void showSettings()
    {
        auto later = [this](std::function<void()> f) { return [this, f] { juce::Component::SafePointer<CATalogEditor> sp(this); juce::MessageManager::callAsync([sp, f] { if (sp == nullptr) return; f(); sp->proc.savePrefs(); sp->applyPrefs(); sp->showSettings(); }); }; };      // the button that was clicked is rebuilt
        Card::Row look { "Look", "The wood, the cat and the level meter colours stay the same in every look.", {}, proc.prefs.look }; for (int i = 0; i < (int) looks::all().size(); ++i) look.buttons.push_back({ looks::all()[(size_t) i].name, later([this, i] { proc.prefs.look = i; }) });
        show("Settings", { look, { "Info bubbles", "A short explanation when you rest the mouse on a control for a second.", { { "On", later([this] { proc.prefs.bubbles = true; }) }, { "Off", later([this] { proc.prefs.bubbles = false; }) } }, proc.prefs.bubbles ? 0 : 1 },
                           { "Eco mode", "Fewer screen updates, less work for your computer. The sound is not affected.", { { "Off", later([this] { proc.prefs.eco = false; }) }, { "On", later([this] { proc.prefs.eco = true; }) } }, proc.prefs.eco ? 1 : 0 } });
    }
    void showGuide()
    {
        show("Quick guide", { { "Your sounds", "Import folder adds a folder with everything in it. Click a sound to hear it, double click to mark it as a favourite, drag it to your DAW with Drag to DAW.", {}, -1 },
                              { "Find them", "Pick a folder, tags or a type, or type words in the search box: name, tag, key or BPM. Type, BPM and key are guesses; you can correct the type.", {}, -1 },
                              { "Tidy up", "Doubles finds folders and sounds you have twice. First click My projects and pick your songs, so the sounds they use are kept. Listen, choose Keep or Remove, then move them out. Nothing is deleted until you say so in Removed.", {}, -1 },
                              { "Listen", CATalogProcessor::isEffect ? "The preview is added on top of the track. Pitch and Sync change speed and pitch together, like tape." : "Play, or use your keyboard: C3 is the original pitch. Pitch and Sync change speed and pitch together, like tape.", {}, -1 },
                              { "Window", "Drag any edge or corner to resize it. Double click the wood for the normal size.", {}, -1 } });
    }
    void showAbout()
    {
        show("About & Support", { { String(CATalogProcessor::isEffect ? "CATalog FX " : "CATalog ") + JucePlugin_VersionString, "A sample manager by Studio 87. Free and open source (AGPL-3.0-or-later). It collects nothing and never goes online by itself: only the buttons that open a page use your browser.", {}, -1 },
                                  { "Updates", "", { { "Open Gear Updater", [] { web("studio87://open"); } }, { "Open on GitHub", [] { web("https://github.com/SpeakingColors/CATalog"); } } }, -1 },
                                  { "Support", "If it helps your music, a coffee keeps new plugins coming.", { { "Ko-fi", [] { web("https://ko-fi.com/studio87"); } } }, -1 } });
    }
    void applyPrefs()
    {
        looks::index() = shownLook = proc.prefs.look; laf.refresh(); sendLookAndFeelChange();
        if (proc.prefs.bubbles) { if (tips == nullptr) tips = std::make_unique<juce::TooltipWindow>(this, 1000); } else tips = nullptr;
        gate.start(proc.prefs.eco ? 8 : 20); shownEco = proc.prefs.eco; shownTips = proc.prefs.bubbles;
        for (auto* l : std::initializer_list<juce::ListBox*> { &folderList, &tagList, &table }) { l->setColour(juce::ListBox::backgroundColourId, kField); l->setColour(juce::ListBox::outlineColourId, kEdge); }
        for (auto* t : { &search, &addTag }) { t->setColour(juce::TextEditor::backgroundColourId, kField); t->applyFontToAllText(sans(15.f)); t->applyColourToAllText(kText); t->setTextToShowWhenEmpty(t == &search ? "Search names, tags, type..." : "+ tag", kDim); }
        repaint(); content.repaint();
    }
    void updatePanes()
    {
        auto* s = selected(); stems.clear(); if (s) stems = proc.library.stemsOf(*s); stemsPane.title = s ? String(s->name) : String(); stemsPane.found.clear();
        if (s) for (auto& st : stems) { auto* o = proc.library.byRel(st.rel); stemsPane.found.push_back({ String(st.kind), o ? juce::File(String(o->path)).getFileName() : String(st.rel), String(st.rel) }); }
        stemsPane.repaint();
    }
    void timerCallback() override      // library and waveform: also while another window is in front
    {
        // Results of the background work come in here. While a big library is being analysed the list is redrawn about once a second, not at every file.
        // A replaced library is shown at once: the rows on screen point into the old one. In a very big library one redraw takes a moment, so it waits longer between two.
        if (proc.poll()) dirty = true; const auto t = juce::Time::getMillisecondCounter(); const bool fresh = proc.takeSwapped();
        if (fresh || (dirty && t - lastRefresh > juce::jmax((juce::uint32) 900, refreshCost * 15))) { dirty = false; refresh(); lastRefresh = juce::Time::getMillisecondCounter(); refreshCost = lastRefresh - t; }
        if ((proc.scanning() || bar >= 0) && t - lastCountShown > 250) { lastCountShown = t; makeStatus(); } if (proc.scanning() != wasScanning) { wasScanning = proc.scanning(); refresh(); }
        if (proc.prefs.look != looks::index() || proc.prefs.look != shownLook || proc.prefs.eco != shownEco || proc.prefs.bubbles != shownTips) applyPrefs();      // changed in another CATalog window
        if (proc.doublesCount != shownDoubles) { shownDoubles = proc.doublesCount; doublesPane.changed(); }
        if (proc.loadFinished()) { String path; const auto c = proc.takeLoaded(path); if (auto* sel = selected()) if (path == String(sel->path)) showWave(c.get()); }
    }
    void tick()                        // meters and lights: only while you can see them
    {
        const double pos = proc.auditionPlaying() ? proc.auditionSeconds() : -1.0; if (pos != wave.pos) { wave.pos = pos; wave.repaint(); } if (tab == 2) doublesPane.tick();
        if (!bpmTouched && proc.hostBpmSeen() >= 40.0 && std::fabs(bpmS.getValue() - proc.hostBpmSeen()) > 0.05) { settingBpmFromHost = true; bpmS.setValue(proc.hostBpmSeen(), juce::sendNotificationSync); settingBpmFromHost = false; }
        level.l = proc.levelL(); level.r = proc.levelR(); level.repaint(); const double fsr = proc.getSampleRate(); spectrum.fs = fsr > 0 ? fsr : 44100.0; spectrum.tickUpdate();
    }
    void showWave(const Clip* c)
    {
        wave.peaks.clear(); if (c == nullptr) { wave.message = "This file cannot be played"; wave.repaint(); return; }
        const int n = c->audio.getNumSamples(), bins = 512; wave.seconds = n / c->rate; wave.peaks.assign((size_t) bins, 0.f);
        for (int i = 0; i < bins; ++i) { const int a = std::min(n - 1, (int) ((juce::int64) n * i / bins)), e = std::max(a + 1, (int) ((juce::int64) n * (i + 1) / bins)); for (int ch = 0; ch < 2; ++ch) wave.peaks[(size_t) i] = std::max(wave.peaks[(size_t) i], c->audio.getMagnitude(ch, a, std::min(e, n) - a)); }
        wave.repaint();
    }
    void updateSelection()
    {
        auto* s = selected(); favB.setToggleState(s && s->fav, juce::dontSendNotification);
        selTags.chips.clear(); if (s) for (auto& t : s->tags) selTags.chips.push_back({ String(t) + " x", String(t), true }); selTags.repaint();
        typeBox.clear(juce::dontSendNotification); typeBox.addItem("Type: unknown", 1); int pickId = 1, id = 2;
        for (auto* t : { "kick", "snare", "clap", "hat", "perc", "bass", "synth", "stab", "pad", "lead", "vocal", "fx", "loop", "drum loop" }) { typeBox.addItem(t, id); if (s && s->type == t) pickId = id; ++id; }
        typeBox.setSelectedId(pickId, juce::dontSendNotification); typeBox.setEnabled(s != nullptr);
    }
    void refresh()
    {
        auto& L = proc.library;
        if (L.samples.size() != lastCount)
        {   // rebuild facets when the library changed
            lastCount = L.samples.size();
            auto fill = [](juce::ComboBox& cb, const std::vector<std::pair<std::string, int>>& v, const String& all) { const auto cur = cb.getText(); cb.clear(juce::dontSendNotification); cb.addItem(all, 1); int id = 2, pick = 1; for (auto& p : v) { if (p.first.empty()) continue; cb.addItem(String(p.first), id); if (String(p.first) == cur) pick = id; ++id; } cb.setSelectedId(pick, juce::dontSendNotification); };
            fill(genreBox, L.genreCounts(), "Genre: all"); fill(keyBox, L.keyCounts(), "Key: all");
            std::map<std::string, int> fc; for (auto& s : L.samples) { std::string p; std::stringstream ss(s.folder); std::string part; while (std::getline(ss, part, '/')) { p += (p.empty() ? "" : "/") + part; ++fc[p]; } }
            folderItems.clear(); folderItems.push_back({ "All samples", "", (int) L.samples.size(), 0 });
            for (auto& kv : fc) { const auto slash = kv.first.find_last_of('/'); const int depth = (int) std::count(kv.first.begin(), kv.first.end(), '/'); folderItems.push_back({ String(slash == std::string::npos ? kv.first : kv.first.substr(slash + 1)), String(kv.first), kv.second, depth }); }
            tagItems.clear(); auto tc = L.tagCounts(); std::stable_sort(tc.begin(), tc.end(), [](auto& a, auto& b) { return a.second > b.second; }); for (auto& t : tc) { tagItems.push_back({ String(t.first), String(t.first), t.second, 0 }); if (tagItems.size() >= 60) break; }
            folderList.updateContent(); tagList.updateContent();
        }
        typeChips.chips.clear(); typeChips.chips.push_back({ "all " + String((int) L.samples.size()), "", typeFilter.isEmpty() }); for (auto& t : L.typeCounts()) typeChips.chips.push_back({ String(t.first) + " " + String(t.second), String(t.first), typeFilter == String(t.first) }); typeChips.repaint();
        catalog::Query q; q.text = search.getText().toStdString(); q.folder = folderSel.toStdString(); q.type = typeFilter.toStdString(); q.favOnly = favOnly.getToggleState();
        for (auto& t : tagSel) q.tags.push_back(t);
        if (genreBox.getSelectedId() > 1) q.genre = genreBox.getText().toStdString(); if (keyBox.getSelectedId() > 1) q.key = keyBox.getText().toStdString();
        const char* sorts[] = { "name", "bpm", "key", "rating", "size" }; q.sort = sorts[juce::jlimit(0, 4, sortBox.getSelectedId() - 1)];
        rows = L.find(q); table.updateContent(); table.repaint(); updateSelection();
        updatePanes(); makeStatus(); content.repaint();
    }
    // One line above the table, and big in the empty table, so you always see that something is going on.
    void makeStatus()
    {
        const auto& L = proc.library; const auto b = proc.busy(); const auto& n = proc.note(); if (n.text != lastNoteText) { lastNoteText = n.text; noteSince = juce::Time::getMillisecondCounter(); }
        const String pct = (b.part < 0.1 ? String(b.part * 100.0, 1) : String(juce::jmin(99, (int) (b.part * 100.0)))) + " %", left = Eta::words(b.left);
        statusLine = String(countWords((long long) rows.size())) + " of " + String(countWords((long long) L.samples.size())) + " samples in " + String((int) L.roots.size()) + " folder(s).";
        bar = b.on ? b.part : -1.0;
        if (b.on) barText = b.reading ? "Reading your folders: about " + pct + "   |   " + String(countWords(b.done)) + " sounds, " + String(sizeWords(b.bytes)) + "   |   " + left
                                      : "Listening for type, BPM and key: " + pct + "   |   " + String(countWords(b.done)) + " of " + String(countWords(b.total)) + " sounds   |   " + String(sizeWords(b.bytes)) + " of " + String(sizeWords(b.totalBytes)) + "   |   " + left;
        const bool fresh = juce::Time::getMillisecondCounter() - noteSince < 12000; noteLine = (b.on && ! fresh) || b.reading ? String() : n.text; noteBad = n.problem;      // the result stays a moment, then the bar has the line
        table.bar = L.samples.empty() && b.reading ? b.part : -1.0;
        table.big = L.samples.empty() ? (b.reading ? "Reading your folders\nabout " + pct + ", " + left : (n.text.isNotEmpty() ? n.text : String("Nothing here yet\nClick Import folder and pick a folder with sounds. Subfolders are included."))) : String();
        table.big2 = b.reading ? String(countWords(b.done)) + " sounds, " + String(sizeWords(b.bytes)) + ", in " + String(countWords(b.folders)) + " folders so far" : String();
        table.repaint(); body.repaint(0, 188, 864, 24); body.repaint(0, 706, 864, 34);
    }
    void paintContent(Graphics& g)
    {
        g.fillAll(kBg);
        drawBrandHead(g, { 22, 12, 62, 62 });
        g.setColour(kText); g.setFont(sans(34.f, true)); g.drawText(CATalogProcessor::isEffect ? "CATALOG FX" : "CATALOG", 96, 8, 400, 46, juce::Justification::left);
        g.setColour(kGold); g.setFont(sans(14.f, true)); g.drawText("STUDIO 87", 98, 52, 200, 20, juce::Justification::left);
        g.setColour(kEdge); g.drawHorizontalLine(84, 14.f, 1126.f);
    }
    void paintBody(Graphics& g)
    {
        auto lab = [&](const String& t, int x, int y) { g.setColour(kDim); g.setFont(sans(12.f, true)); g.drawText(t, x, y, 260, 16, juce::Justification::left); };
        if (tab != 2) { lab("IMPORT", 14, 88); lab("FOLDERS", 14, 150); lab("TAGS", 14, 526); }
        if (tab == 0)
        {
            lab("TYPE", cx0, 88);
            g.setColour(kDim); g.setFont(mono(12.f)); g.drawText(statusLine, cx0, 192, 600, 18, juce::Justification::left);
            g.setFont(mono(11.f)); const int ty = 208; g.drawText("NAME", cx0 + colName, ty, 200, 16, juce::Justification::left); g.drawText("TYPE", cx0 + colType, ty, 80, 16, juce::Justification::left); g.drawText("GENRE", cx0 + colGenre, ty, 80, 16, juce::Justification::left);
            g.drawText("BPM", cx0 + colBpm, ty, 50, 16, juce::Justification::left); g.drawText("KEY", cx0 + colKey, ty, 50, 16, juce::Justification::left); g.drawText("LENGTH", cx0 + colLen, ty, 70, 16, juce::Justification::left); g.drawText("TAGS", cx0 + colTags, ty, 80, 16, juce::Justification::left);
        }
        lab("PREVIEW", 874, 88);
        auto cap = [&](int x, int y, const String& name, const String& val) { g.setColour(kDim); g.setFont(sans(11.f, true)); g.drawText(name, x, y + 4, 80, 14, juce::Justification::left); g.setColour(kAcc); g.setFont(mono(13.f)); g.drawText(val, x, y + 20, 80, 16, juce::Justification::left); };
        cap(874 + 50, 332, "PITCH", String(juce::roundToInt(pitchS.getValue())) + " st"); cap(874 + 126 + 50, 332, "VOLUME", String(volS.getValue(), 1) + " dB"); cap(874 + 50, 384, "TEMPO", String(bpmS.getValue(), 1));
        { auto* sm = selected(); const String note = !syncB.getToggleState() ? String() : (sm && sm->bpm > 0 ? "speed x" + String(proc.currentRate(), 2) : String("no BPM on this sample")); g.setColour(kDim); g.setFont(sans(11.f)); g.drawText(note, 874 + 126, 424, 126, 12, juce::Justification::left); }
        if (auto* s = selected())
        {
            g.setColour(kAcc); g.setFont(mono(15.f)); g.drawText(String(s->name), 874, 104, 252, 20, juce::Justification::left, true);
            const auto& st = stems; g.setColour(kDim); g.setFont(sans(12.f)); juce::String t;
            if (st.empty()) t = "Stems: none found next to this file."; else { t = "Stems found: "; for (auto& x : st) t << x.kind << " "; t << "(Stems tab)"; }
            g.drawFittedText(t, 874, 676, 252, 28, juce::Justification::topLeft, 2);
            g.drawText("TYPE: " + (s->type.empty() ? String("unknown") : String(s->type)) + (s->typeSrc.empty() ? String() : " (from " + String(s->typeSrc) + ")"), 874, 466, 252, 18, juce::Justification::left);
            lab("TAGS ON THIS SAMPLE", 874, 488);
            for (int i = 0; i < 5; ++i) { juce::Path sp; sp.addStar({ (float) (874 + 138 + i * 22 + 10), 609.f }, 5, 4.f, 9.f); if (i < s->rating) { g.setColour(kGold); g.fillPath(sp); } else { g.setColour(kEdge); g.strokePath(sp, juce::PathStrokeType(1.f)); } }
        }
        if (bar >= 0) drawBar(g, { 14.f, 729.f, 844.f, 8.f }, bar);
        if (noteLine.isNotEmpty()) { g.setColour(noteBad ? kGold : kAcc); g.setFont(sans(14.f, true)); g.drawFittedText(noteLine, 14, bar >= 0 ? 707 : 710, 844, bar >= 0 ? 20 : 30, juce::Justification::centredLeft, bar >= 0 ? 1 : 2); }
        else if (bar >= 0) { g.setColour(kText); g.setFont(sans(14.f)); g.drawText(barText, 14, 707, 844, 20, juce::Justification::centredLeft, true); }
        else { g.setColour(kDim); g.setFont(mono(11.f)); g.drawText("Hover a control for help", 14, 722, 700, 16, juce::Justification::left); }
    }
    void mouseUp(const juce::MouseEvent& e) override
    {
        const auto p = e.getEventRelativeTo(&body).getPosition(); auto* s = selected();
        if (s && p.y > 594 && p.y < 624 && p.x >= 874 + 138 && p.x < 874 + 138 + 110) { const int r = (p.x - (874 + 138)) / 22 + 1; s->rating = (s->rating == r) ? 0 : r; proc.saveMeta(); refresh(); }
    }
};
}
juce::AudioProcessorEditor* CATalogProcessor::createEditor() { return new CATalogEditor(*this); }
