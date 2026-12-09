// Prints the Oracle's raw measurements for a set of simulated basses (for tuning the thresholds).
#include "bass_sim.h"
#ifndef PROBE_NO_ORACLE
#include "../Source/Oracle.h"
#endif
#include <cstdio>
#include <string>

int main (int argc, char** argv)
{
    const float sr = 48000;
    struct Case { const char* name; sim::Bass v; };
    std::vector<Case> cases;
    auto add = [&] (const char* n, auto f) { sim::Bass v; f (v); cases.push_back ({ n, v }); };
    add ("clean", [] (auto&) {});
    add ("pick", [] (auto& v) { v.pick = true; });
    add ("sub", [] (auto& v) { v.subDb = 10; });
    add ("rumble", [] (auto& v) { v.rumble = 0.3f; });
    add ("mud", [] (auto& v) { v.mudDb = 9; });
    add ("fuzz", [] (auto& v) { v.fuzz = 8; });
    add ("fuzz+", [] (auto& v) { v.fuzz = 25; });
    add ("fuzz pick", [] (auto& v) { v.fuzz = 12; v.pick = true; });
    add ("drive", [] (auto& v) { v.fuzz = 3; });
    add ("uneven", [] (auto& v) { v.unevenDb = 7; });
    add ("boom", [] (auto& v) { v.boomDb = 12; });
    add ("squeak", [] (auto& v) { v.squeakDb = -18; });
    add ("squeak-", [] (auto& v) { v.squeakDb = -30; });
    add ("stereo", [] (auto& v) { v.stereoWide = true; });
    add ("flip", [] (auto& v) { v.stereoFlip = true; });
    add ("blend", [] (auto& v) { v.blendMs = 0.7f; });
    add ("blend2", [] (auto& v) { v.blendMs = 1.6f; });
    add ("blendflip", [] (auto& v) { v.blendFlip = true; });
    add ("quiet", [] (auto& v) { v.outDb = -40; });
    add ("clipping", [] (auto& v) { v.clip = true; });
    for (auto& c : cases)
    {
        if (argc > 1 && std::string (argv[1]) != c.name) continue;
        std::vector<float> R;
        auto L = sim::render (c.v, sr, 14.0f, &R);
        leviathan::Engine e; e.prepare (sr, 512);
        leviathan::Params p; e.setParams (p);
        double grSum[5] {}; int cnt = 0;
        for (size_t i = 0; i + 512 <= L.size(); i += 512)
        {
            float* ch[2] = { L.data() + i, R.data() + i };
            e.process (ch, 2, 512);
            grSum[0] += e.grNoise.load(); grSum[1] += e.grSquash.load(); grSum[2] += e.grRes.load(); grSum[3] += e.grLevel.load(); grSum[4] += e.grKick.load(); ++cnt;
        }
        auto& o = e.oracle;
        std::printf ("%-10s act %4.1fs lvl %6.1f crest %4.1f plat %.3f clips %d lowSide %6.1f corr %5.2f notes %d spread %4.1f punch %4.1f squeaks %d comb %4.1f/%d res %.2f boom %4.1f@%.0f\n   bands:",
                     c.name, o.activeSeconds.load(), o.levelDb.load(), o.crestDb.load(), o.plateau.load(), o.clips.load(), o.lowSideDb.load(), o.lowCorr.load(),
                     o.notes.load(), o.noteSpread.load(), o.punchDb.load(), o.squeaks.load(), o.combDepth.load(), o.combDips.load(), o.resonance.load(), o.boomDb.load(), o.boomHz.load());
        const float ref = o.bandDb[2].load();
        for (int b = 0; b < leviathan::OracleFeatures::kBands; ++b) std::printf (" %s:%+5.1f", leviathan::bandName (b), o.bandDb[(size_t) b].load() - ref);
        std::printf ("\n   avg GR noise %.1f squash %.1f res %.1f level %.1f kick %.1f\n", grSum[0] / cnt, grSum[1] / cnt, grSum[2] / cnt, grSum[3] / cnt, grSum[4] / cnt);
#ifndef PROBE_NO_ORACLE
        auto r = leviathan::readOracle (o);
        std::printf ("   low %.1f sub %.1f mud %.1f sat %.1f |", r.low, r.sub, r.mud, r.sat);
        for (auto& ck : r.checks) std::printf (" %s:%c", ck.name, "?o!X"[(int) ck.lamp]);
        std::printf ("\n");
#endif
    }
}
