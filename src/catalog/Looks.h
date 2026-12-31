// The colour looks of the suite (one table, no colours anywhere else). Purple Soda Pop is the default; CATalog Green is this plugin's own first look, the others are
// the same in every Studio 87 plugin. The walnut wood, the logo and the level meter colours never change with the look.
#pragma once
#include <juce_gui_basics/juce_gui_basics.h>
#include <array>

namespace looks
{
using juce::Colour;
struct Look { const char* name; Colour bg, panel, btn, btnHi, edge, line, disp, field, grid, text, dim, gold, acc, selBg, selEdge, selText, title; };
inline const std::array<Look, 4>& all()
{
    auto c = [](juce::uint32 v) { return Colour(0xff000000u | v); };
    static const std::array<Look, 4> l { {
        { "Purple Soda Pop", c(0x0b0b0d), c(0x16171b), c(0x202127), c(0x2c2d36), c(0x2f3038), c(0x44434f), c(0x06080a), c(0x0c0c10), c(0x1b2523), c(0xecebf5), c(0xa9adb8), c(0xFFD100), c(0x02EBBA), c(0xA43DFF).withAlpha(0.22f), c(0xCD92FE), c(0xE1CBF4), c(0xE1CBF4) },
        { "CATalog Green", c(0x101114), c(0x15161a), c(0x1b1c21), c(0x25272e), c(0x2c2e35), c(0x3a3d46), c(0x060608), c(0x0c0d10), c(0x1c1d22), c(0xe8e6e1), c(0x8c909a), c(0xffd100), c(0x5fe08c), c(0x5fe08c).withAlpha(0.16f), c(0x5fe08c), c(0x5fe08c), c(0xe8e6e1) },
        { "Neon Navy", c(0x141433), c(0x1c1c4a), c(0x26265c), c(0x33337a), c(0x35356e), c(0x50509a), c(0x05060d), c(0x0e0e28), c(0x1d1d45), c(0xecebf5), c(0xa9a7cf), c(0x6CC9F5), c(0xFFA600), c(0xFFA600).withAlpha(0.16f), c(0xFFA600), c(0xFFC04D), c(0xE1CBF4) },
        { "PurrOne Charcoal", c(0x101010), c(0x1b1b1b), c(0x262626), c(0x333333), c(0x303030), c(0x4a4a4a), c(0x070707), c(0x0d0d0d), c(0x1e1e1e), c(0xf2f2f2), c(0xa6a6a6), c(0xFFD100), c(0xf2f2f2), Colour(0x1fffffff), c(0xffffff), c(0xffffff), c(0xffffff) } } };
    return l;
}
inline int& index() { static int i = 0; return i; }                 // one look for every CATalog window; message thread only
inline const Look& now() { return all()[(size_t) juce::jlimit(0, (int) all().size() - 1, index())]; }
}
