// Plays the previewed sample. The whole sample sits in memory, so the audio thread never touches the disk, never locks and never frees memory.
// Pitch and tempo sync work like tape. A windowed sinc reader keeps the sound clean at any speed; at normal speed the samples are passed on untouched.
#pragma once
#include <juce_audio_basics/juce_audio_basics.h>
#include <array>
#include <atomic>
#include <cmath>
#include <memory>
#include <mutex>
#include <vector>

struct Clip { juce::AudioBuffer<float> audio; double rate = 44100.0; };      // always two channels
using ClipPtr = std::shared_ptr<const Clip>;

class Player
{
public:
    Player()
    {
        for (int i = 0; i <= kCross * kRes; ++i)
        {
            const double x = (double) i / kRes, w = bessel(kBeta * std::sqrt(std::max(0.0, 1.0 - (x / kCross) * (x / kCross)))) / bessel(kBeta), pi = juce::MathConstants<double>::pi;
            table[(size_t) i] = (float) (i == 0 ? 1.0 : std::sin(pi * x) / (pi * x) * w);
        }
        table[(size_t) (kCross * kRes + 1)] = 0.f;
    }
    // --- message or loader thread
    void setClip(ClipPtr c, bool play, double at = 0.0)      // at: seconds into the sound
    {
        const std::lock_guard<std::mutex> k(keepLock); if (c) keep.push_back(c);
        { const juce::SpinLock::ScopedLockType l(handover); next = std::move(c); nextPlays = play; nextAt = at; hasNext = true; }
    }
    void tidy() { const std::lock_guard<std::mutex> k(keepLock); keep.erase(std::remove_if(keep.begin(), keep.end(), [](auto& c) { return c.use_count() == 1; }), keep.end()); }
    void replay(double at = 0.0) { wantAt = at; wantPlay = true; }
    void stop() { wantStop = true; }
    std::atomic<bool> loop { false }; std::atomic<bool> playing { false }; std::atomic<double> seconds { 0.0 };

    // --- audio thread
    void prepare(double sr) { fs = sr > 0 ? sr : 44100.0; }
    void begin()     // once per block
    {
        const juce::SpinLock::ScopedTryLockType l(handover);
        if (l.isLocked() && hasNext) { fadeOut(); clip.swap(next); next.reset(); hasNext = false; if (nextPlays) start(0.0, 1.f, nextAt); }      // never the last owner: `keep` still holds the clip
        if (wantStop.exchange(false)) fadeOut();
        if (wantPlay.exchange(false)) start(0.0, 1.f, wantAt.load());
    }
    void noteOn(int note, float velocity) { start(note - 60.0, 0.2f + 0.8f * velocity); heldNote = note; }
    void noteOff(int note) { if (note == heldNote) { heldNote = -1; if (loop.load()) fadeOut(); } }       // a one shot rings out, a loop stops with the key
    void allOff() { heldNote = -1; fadeOut(); }
    void add(float* l, float* r, int n, double speed)
    {
        for (auto* v : { &now, &old }) if (v->clip != nullptr)
        {
            const auto& c = *v->clip; const int len = c.audio.getNumSamples(); const float* a = c.audio.getReadPointer(0); const float* b = c.audio.getReadPointer(1);
            const double step = juce::jlimit(1.0 / 16.0, 16.0, speed * std::pow(2.0, v->semis / 12.0) * c.rate / fs); const bool round = loop.load();
            for (int i = 0; i < n; ++i)
            {
                if (v->pos >= len) { if (! round) { v->clip.reset(); break; } v->pos = std::fmod(v->pos, (double) len); }
                float x, y; read(a, b, len, v->pos, step, round, x, y); l[i] += x * v->gain * v->env; r[i] += y * v->gain * v->env; v->pos += step;
                if (v->rise > 0.f && (v->env += v->rise) >= 1.f) { v->env = 1.f; v->rise = 0.f; }
                if (v->fall > 0.f && (v->env -= v->fall) <= 0.f) { v->clip.reset(); break; }
            }
        }
        playing = now.clip != nullptr; seconds = now.clip ? now.pos / now.clip->rate : 0.0;
    }
private:
    struct Voice { ClipPtr clip; double pos = 0, semis = 0; float gain = 1, env = 1, fall = 0, rise = 0; };
    static constexpr int kCross = 16, kRes = 256; static constexpr double kBeta = 9.0;
    std::array<float, (size_t) (kCross * kRes + 2)> table {};
    Voice now, old; ClipPtr clip, next; bool hasNext = false, nextPlays = false; juce::SpinLock handover; std::mutex keepLock; std::vector<ClipPtr> keep;
    std::atomic<bool> wantPlay { false }, wantStop { false }; std::atomic<double> wantAt { 0.0 }; double nextAt = 0.0; double fs = 44100.0; int heldNote = -1;

    static double bessel(double x) { double s = 1, t = 1; for (int k = 1; k < 40; ++k) { t *= (x / (2 * k)) * (x / (2 * k)); s += t; } return s; }
    void fadeOut() { if (now.clip) { old = now; old.rise = 0.f; old.fall = old.fall > 0 ? old.fall : (float) (1.0 / (0.005 * fs)); } now = {}; }      // 5 ms: no click
    void start(double semis, float gain, double at = 0.0) { fadeOut(); heldNote = -1; if (clip && clip->audio.getNumSamples() > 0) { now.clip = clip; now.semis = semis; now.gain = gain; if (at > 0.0) { now.pos = std::min(at * clip->rate, clip->audio.getNumSamples() - 1.0); now.pos = std::floor(now.pos); now.env = 0.f; now.rise = (float) (1.0 / (0.005 * fs)); } }      // from the middle: a 5 ms fade in, no click
        }
    void read(const float* a, const float* b, int len, double pos, double step, bool round, float& x, float& y) const
    {
        const int i0 = (int) pos; if (step == 1.0 && pos == (double) i0) { x = a[i0]; y = b[i0]; return; }
        const double cut = step > 1.0 ? 1.0 / step : 1.0, half = kCross / cut; const int from = (int) std::ceil(pos - half), to = (int) std::floor(pos + half); double sx = 0, sy = 0;
        for (int k = from; k <= to; ++k)
        {
            int j = k; if (j < 0 || j >= len) { if (! round) continue; j %= len; if (j < 0) j += len; }
            const double t = std::fabs(k - pos) * cut * kRes; const int q = std::min((int) t, kCross * kRes); const float f = (float) (t - q), h = table[(size_t) q] + (table[(size_t) q + 1] - table[(size_t) q]) * f; sx += a[j] * h; sy += b[j] * h;
        }
        x = (float) (sx * cut); y = (float) (sy * cut);
    }
};
