// How long something still takes: from the speed of the last minute, so a slow start or a pause does not spoil it. Plain C++, tested without JUCE.
#pragma once
#include <deque>
#include <utility>
#include <string>
#include <cstdio>
#include <algorithm>

struct Eta
{
    std::deque<std::pair<double, double>> seen; double part = 0;      // (seconds, part done 0..1)
    void reset() { seen.clear(); part = 0; }
    void update(double now, double p)
    {
        if (! seen.empty() && (p < part - 1e-9 || now - seen.back().first > 10.0)) seen.clear();      // started again, or the window was closed meanwhile
        part = p; if (seen.empty() || now - seen.back().first >= 0.5) seen.push_back({ now, p }); while (seen.size() > 2 && now - seen.front().first > 60.0) seen.pop_front();
    }
    double left() const      // seconds, -1 = cannot say yet
    {
        if (seen.size() < 2) return -1; const double dt = seen.back().first - seen.front().first, dp = seen.back().second - seen.front().second; if (dt < 4.0 || dp <= 0) return -1; return (1.0 - part) * dt / dp;
    }
    static std::string words(double s)
    {
        if (s < 0) return "working out the time left"; char b[64];
        if (s < 10) return "a few seconds left"; if (s < 55) { std::snprintf(b, sizeof b, "about %d seconds left", (int) (s / 5 + 0.5) * 5); return b; }
        const int m = std::max(1, (int) (s / 60 + 0.5)); if (m < 60) { std::snprintf(b, sizeof b, m == 1 ? "about 1 minute left" : "about %d minutes left", m); return b; }
        const int q = (m + 2) / 5 * 5; if (q % 60 == 0) std::snprintf(b, sizeof b, "about %d h left", q / 60); else std::snprintf(b, sizeof b, "about %d h %02d min left", q / 60, q % 60); return b;
    }
};
inline std::string countWords(long long n) { std::string s = std::to_string(n); for (int i = (int) s.size() - 3; i > 0; i -= 3) s.insert((size_t) i, ","); return s; }
inline std::string sizeWords(double b) { char t[32]; if (b >= 1e12) std::snprintf(t, sizeof t, "%.2f TB", b / 1e12); else if (b >= 1e10) std::snprintf(t, sizeof t, "%.0f GB", b / 1e9); else if (b >= 1e9) std::snprintf(t, sizeof t, "%.1f GB", b / 1e9); else std::snprintf(t, sizeof t, "%.0f MB", b / 1e6); return t; }
