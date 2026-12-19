#pragma once
#include <string>

namespace lv {
constexpr int kPadLT = 0x0400, kPadRT = 0x0800;

// Noms : Xbox / PlayStation.
inline std::string formatPadName(int mask, int lang) {  // lang : 0 anglais, 1 francais, 2 turc (comme Lang)
    if (!mask) return lang == 2 ? "yok" : lang == 1 ? "aucune" : "none";
    static const struct {
        int bit;
        const char *xb, *ps, *psFr = nullptr, *psTr = nullptr;
    } kNames[] = {{0x0100, "LB", "L1"},     {0x0200, "RB", "R1"},     {kPadLT, "LT", "L2"},         {kPadRT, "RT", "R2"},
                  {0x1000, "A", "Cross", "Croix", "\xC3\x87" "arp\xC4\xB1"},   {0x2000, "B", "Circle", "Rond", "Daire"},
                  {0x4000, "X", "Square", "Carr\xC3\xA9", "Kare"},      {0x8000, "Y", "Triangle", nullptr, "\xC3\x9C\xC3\xA7gen"},
                  {0x0001, "\xE2\x86\x91", "\xE2\x86\x91"}, {0x0002, "\xE2\x86\x93", "\xE2\x86\x93"},
                  {0x0004, "\xE2\x86\x90", "\xE2\x86\x90"}, {0x0008, "\xE2\x86\x92", "\xE2\x86\x92"},
                  {0x0040, "L3", "L3"},     {0x0080, "R3", "R3"},     {0x0010, "Menu", "Options"},  {0x0020, "View", "Share"}};
    std::string xb, ps;
    for (const auto& n : kNames)
        if (mask & n.bit) {
            if (!xb.empty()) xb += " + ", ps += " + ";
            xb += n.xb;
            ps += (lang == 1 && n.psFr) ? n.psFr : (lang == 2 && n.psTr) ? n.psTr : n.ps;
        }
    return xb == ps ? xb : xb + " / " + ps;
}
}  // namespace lv
