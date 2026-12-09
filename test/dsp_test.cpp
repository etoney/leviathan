// Offline checks (no JUCE): the chain is transparent with every stage off, safe and level-sane with them on, each
// stage does its job on a simulated bass (and leaves a clean one alone), KICK SPACE ducks with the sidechain, DELTA
// plays what is removed, and the Oracle flags each simulated problem.
#include "bass_sim.h"
#include "../Source/Oracle.h"
#include <cstdio>
#include <string>

static int failures = 0;
static void check (bool ok, const std::string& what) { std::printf ("[%s] %s\n", ok ? "PASS" : "FAIL", what.c_str()); if (! ok) ++failures; }

static double rms (const std::vector<float>& v, size_t from = 0)
{
    double s = 0; for (size_t i = from; i < v.size(); ++i) s += (double) v[i] * v[i];
    return std::sqrt (s / (double) std::max<size_t> (1, v.size() - from));
}

static void runEngine (leviathan::Engine& e, std::vector<float>& L, std::vector<float>& R, int block = 512, int numCh = 2, const std::vector<float>* sc = nullptr)
{
    for (size_t i = 0; i < L.size(); i += (size_t) block)
    {
        const int n = (int) std::min<size_t> ((size_t) block, L.size() - i);
        float* ch[2] = { L.data() + i, R.data() + i };
        if (sc != nullptr) { const float* s[2] = { sc->data() + i, sc->data() + i }; e.process (ch, numCh, n, s, 2); }
        else e.process (ch, numCh, n);
    }
}

static leviathan::Biquad bp (float sr, float f, double q) { leviathan::Biquad b; b.bandpass (sr, f, q); return b; }
static double bandEnergy (const std::vector<float>& x, float sr, float f, size_t from, double q = 4.0, size_t to = 0)
{
    auto b = bp (sr, f, q);
    double s = 0; for (size_t i = 0; i < x.size() && (to == 0 || i < to); ++i) { const float y = b.process (x[i]); if (i >= from) s += (double) y * y; }
    return s;
}
static std::vector<float> filt (const std::vector<float>& x, std::initializer_list<leviathan::Biquad> fs)
{
    std::vector<leviathan::Biquad> f (fs);
    std::vector<float> y (x.size());
    for (size_t i = 0; i < x.size(); ++i) { float v = x[i]; for (auto& b : f) v = b.process (v); y[i] = v; }
    return y;
}
static leviathan::Biquad lp (float sr, float f) { leviathan::Biquad b; b.lowpass (sr, f, 0.7071); return b; }
static leviathan::Biquad hp (float sr, float f) { leviathan::Biquad b; b.highpass (sr, f, 0.7071); return b; }
static double energy (const std::vector<float>& x, size_t from, size_t to = 0)
{
    double s = 0; for (size_t i = from; i < x.size() && (to == 0 || i < to); ++i) s += (double) x[i] * x[i];
    return s;
}
static double dbRatio (double a, double b) { return 10 * std::log10 ((a + 1e-30) / (b + 1e-30)); }

// only the named stages on (every other stage off), default settings otherwise
static leviathan::Params only (std::initializer_list<const char*> on)
{
    leviathan::Params p; p.subOn = p.noiseOn = p.splitOn = p.resOn = p.levelOn = p.sculptOn = p.kickOn = p.polishOn = false;
    for (auto* s : on)
    {
        const std::string n (s);
        if (n == "sub") p.subOn = true;
        if (n == "noise") p.noiseOn = true;
        if (n == "split") p.splitOn = true;
        if (n == "res") p.resOn = true;
        if (n == "level") p.levelOn = true;
        if (n == "sculpt") p.sculptOn = true;
        if (n == "kick") p.kickOn = true;
        if (n == "polish") p.polishOn = true;
    }
    return p;
}

// runs the engine and undoes the latency, so the result lines up with the input. R is returned in *rightOut.
static std::vector<float> process (const sim::Bass& v, const leviathan::Params& p, float sr, float seconds, std::vector<float>* dryOut = nullptr,
                                   const std::vector<float>* sc = nullptr, std::vector<float>* rightOut = nullptr)
{
    std::vector<float> R; auto L = sim::render (v, sr, seconds, &R);
    if (dryOut) *dryOut = L;
    leviathan::Engine e; e.prepare (sr, 512); e.setParams (p);
    runEngine (e, L, R, 512, 2, sc);
    const int lat = e.latency();
    std::vector<float> out (L.size(), 0.0f), outR (L.size(), 0.0f);
    for (size_t i = 0; i + (size_t) lat < L.size(); ++i) { out[i] = L[i + (size_t) lat]; outR[i] = R[i + (size_t) lat]; }
    if (rightOut) *rightOut = outR;
    return out;
}

int main()
{
    for (float sr : { 44100.0f, 48000.0f, 96000.0f })
    {
        sim::Bass v; std::vector<float> R;
        auto L = sim::render (v, sr, 6.0f, &R);
        const auto inL = L;
        // 1) every stage off: a pure delay of exactly latency() samples
        {
            leviathan::Engine e; e.prepare (sr, 512); e.setParams (only ({}));
            auto l = L, r = R; runEngine (e, l, r, 333);
            const int lat = e.latency();
            double err = 0, sig = 0;
            for (size_t i = (size_t) sr; i < l.size(); ++i) { const double d = l[i] - inL[i - (size_t) lat]; err += d * d; sig += (double) inL[i - (size_t) lat] * inL[i - (size_t) lat]; }
            const double nullDb = 10 * std::log10 (err / sig + 1e-30);
            check (nullDb < -60, "sr " + std::to_string ((int) sr) + ": all stages off nulls against the input delayed by " + std::to_string (lat) + " samples (" + std::to_string ((int) nullDb) + " dB)");
        }
        // 2) defaults (and heavy settings): finite, level within a few dB
        for (bool heavy : { false, true })
        {
            leviathan::Engine e; e.prepare (sr, 512);
            leviathan::Params p;
            if (heavy) { p.grit = 0.8f; p.squash = 0.8f; p.monoLows = true; p.squeeze = 0.8f; p.harmonics = 0.8f; p.heat = 0.6f; p.boom = 0.9f; p.depth = 0.9f; }
            e.setParams (p);
            auto l = L, r = R;
            const auto k = sim::kick (sr, 6.0f);
            runEngine (e, l, r, 512, 2, &k);
            bool finite = true; for (auto x : l) finite = finite && std::isfinite (x);
            const double dB = 20 * std::log10 (rms (l, (size_t) sr) / rms (inL, (size_t) sr));
            const std::string tag = "sr " + std::to_string ((int) sr) + (heavy ? " heavy settings" : " defaults") + ": ";
            check (finite, tag + "finite audio");
            check (std::abs (dB) < (heavy ? 4.5 : 3.0), tag + "keeps the level (" + std::to_string (dB) + " dB)");
        }
    }

    const float sr = 48000;
    const size_t from = (size_t) (2 * sr);
    // 3) SUB CUT clears rumble under the lowest note and keeps the low E
    {
        sim::Bass rum; rum.rumble = 0.3f;
        auto pOn = only ({ "sub" });
        const auto off = process (rum, only ({}), sr, 8), on = process (rum, pOn, sr, 8);
        const double rumCut = dbRatio (energy (filt (on, { lp (sr, 18), lp (sr, 18) }), from), energy (filt (off, { lp (sr, 18), lp (sr, 18) }), from));
        const double eCut = dbRatio (bandEnergy (on, sr, 41.2f, from, 6), bandEnergy (off, sr, 41.2f, from, 6));
        std::printf ("   sub cut: rumble under 18 Hz %.1f dB, low E (41 Hz) %.1f dB\n", rumCut, eCut);
        check (rumCut < -15.0, "SUB CUT clears the rumble");
        check (eCut > -3.5, "SUB CUT keeps the low E");
    }
    // 4) NOISE dips the string squeaks, and leaves the attack of the notes alone
    {
        sim::Bass sq; sq.squeakDb = -18;
        auto pOn = only ({ "noise" }); pOn.noise = 0.6f;
        const auto off = process (sq, only ({}), sr, 10), on = process (sq, pOn, sr, 10);
        auto top = [&] (const std::vector<float>& x) { return energy (filt (x, { hp (sr, 3000), hp (sr, 3000) }), from); };
        const double sqCut = dbRatio (top (on), top (off));
        sim::Bass pick; pick.pick = true;
        const auto pOff = process (pick, only ({}), sr, 10), pOnX = process (pick, pOn, sr, 10);
        const double pickCut = dbRatio (top (pOnX), top (pOff));
        std::printf ("   noise: top end %.1f dB with squeaks, %.1f dB on clean picking\n", sqCut, pickCut);
        check (sqCut < -3.0, "NOISE dips the squeaks");
        check (pickCut > -1.0, "NOISE leaves the pick attack alone");
    }
    // 5) SPLIT: GRIT distorts the top and leaves the lows clean; MONO LOWS folds stereo lows to mono
    {
        sim::Bass v;
        auto pg = only ({ "split" }); pg.squash = 0; pg.grit = 0.7f;
        auto pc = only ({ "split" }); pc.squash = 0; pc.grit = 0;
        const auto clean = process (v, pc, sr, 8), gritty = process (v, pg, sr, 8);
        auto low = [&] (const std::vector<float>& x) { return energy (filt (x, { lp (sr, 70), lp (sr, 70) }), from); };
        auto upper = [&] (const std::vector<float>& x) { return energy (filt (x, { hp (sr, 1500), hp (sr, 1500) }), from); };
        const double lowChange = dbRatio (low (gritty), low (clean)), topChange = dbRatio (upper (gritty), upper (clean));
        std::printf ("   grit: under 70 Hz %.1f dB, over 1.5 kHz %+.1f dB\n", lowChange, topChange);
        check (std::abs (lowChange) < 1.0, "GRIT leaves the lows clean");
        check (topChange > 3.0, "GRIT adds grit up top");
        sim::Bass st; st.stereoFlip = true;
        auto pm = only ({ "split" }); pm.monoLows = true; pm.squash = 0;
        std::vector<float> rOff, rOn;
        const auto lOff = process (st, pc, sr, 8, nullptr, nullptr, &rOff), lOn = process (st, pm, sr, 8, nullptr, nullptr, &rOn);
        auto sideLow = [&] (const std::vector<float>& l, const std::vector<float>& r)
        {
            std::vector<float> s (l.size()); for (size_t i = 0; i < l.size(); ++i) s[i] = 0.5f * (l[i] - r[i]);
            return energy (filt (s, { lp (sr, 80), lp (sr, 80) }), from);
        };
        const double sideCut = dbRatio (sideLow (lOn, rOn), sideLow (lOff, rOff));
        std::printf ("   mono lows: side under 80 Hz %.1f dB\n", sideCut);
        check (sideCut < -15.0, "MONO LOWS folds the lows to mono");
    }
    // 6) RESONANCE: BOOM pulls back the notes that boom on a cab mode, and barely touches a clean bass
    {
        auto pOn = only ({ "res" }); pOn.boom = 0.7f; pOn.depth = 0;
        auto cut = [&] (sim::Bass b, float hz)
        {
            const auto off = process (b, only ({}), sr, 10), on = process (b, pOn, sr, 10);
            return dbRatio (bandEnergy (on, sr, hz, from, 5), bandEnergy (off, sr, hz, from, 5));
        };
        sim::Bass boom; boom.boomDb = 12;
        const double b = cut (boom, 98), c = cut (sim::Bass(), 98), n = cut (boom, 55);
        std::printf ("   boom: 98 Hz %.1f dB on a boomy bass (55 Hz %.1f dB), %.1f dB on a clean one\n", b, n, c);
        check (b < -3.0 && b < n - 2.0, "BOOM pulls back the boomy notes");
        check (c > -1.5, "BOOM leaves a clean bass mostly alone");
    }
    // 7) LEVELER evens out the notes
    {
        sim::Bass un; un.unevenDb = 7;
        auto pOn = only ({ "level" }); pOn.squeeze = 0.7f; pOn.punch = 0.2f;
        const auto off = process (un, only ({}), sr, 12), on = process (un, pOn, sr, 12);
        auto spread = [&] (const std::vector<float>& x)
        {
            const size_t e8 = (size_t) (sim::eighthSec() * sr);
            std::vector<double> lv;
            for (size_t s = from; s + e8 < x.size(); s += e8) { const double q = energy (x, s + e8 / 8, s + e8 / 2); if (q > 1e-9) lv.push_back (10 * std::log10 (q)); }
            double m = 0; for (auto q : lv) m += q; m /= (double) lv.size();
            double var = 0; for (auto q : lv) var += (q - m) * (q - m);
            return std::sqrt (var / (double) lv.size());
        };
        const double before = spread (off), after = spread (on);
        std::printf ("   leveler: note-to-note spread %.1f dB before, %.1f dB after\n", before, after);
        check (after < before - 1.0, "LEVELER evens out the notes");
    }
    // 8) KICK SPACE ducks the lows when the kick hits, and does nothing without a kick
    {
        sim::Bass v;
        auto pOn = only ({ "kick" }); pOn.duck = 0.8f;
        const auto k = sim::kick (sr, 10.0f);
        const auto noKick = process (v, pOn, sr, 10), withKick = process (v, pOn, sr, 10, nullptr, &k);
        const size_t every = (size_t) (4.0f * sim::eighthSec() * sr), hitLen = (size_t) (0.06f * sr);
        auto lowsAt = [&] (const std::vector<float>& x, bool onHits)
        {
            const auto l = filt (x, { lp (sr, 120), lp (sr, 120) });
            double s = 0;
            for (size_t st = every * 4; st + every < l.size(); st += every)
                s += onHits ? energy (l, st, st + hitLen) : energy (l, st + every / 2, st + every / 2 + hitLen);
            return s;
        };
        const double duckHit = dbRatio (lowsAt (withKick, true), lowsAt (noKick, true));
        const double duckGap = dbRatio (lowsAt (withKick, false), lowsAt (noKick, false));
        std::printf ("   kick space: lows %.1f dB on the kick hits, %.1f dB between them\n", duckHit, duckGap);
        check (duckHit < -4.0, "KICK SPACE ducks the lows on the kick");
        check (duckGap > -1.5, "KICK SPACE lets go between kicks");
        leviathan::Engine e; e.prepare (sr, 512); e.setParams (pOn);
        std::vector<float> R; auto L = sim::render (v, sr, 2.0f, &R);
        runEngine (e, L, R, 512, 2, &k);
        check (e.kickHeard.load(), "the plate knows a kick is coming in");
    }
    // 9) HARMONICS: the low notes get upper harmonics, so small speakers show them
    {
        sim::Bass v;
        auto p0 = only ({ "polish" }); p0.heat = 0; p0.harmonics = 0;
        auto p1 = p0; p1.harmonics = 0.8f;
        const auto a = process (v, p0, sr, 8), b = process (v, p1, sr, 8);
        auto mids = [&] (const std::vector<float>& x) { return energy (filt (x, { hp (sr, 200), hp (sr, 200), lp (sr, 900) }), from); };
        const double add = dbRatio (mids (b), mids (a));
        std::printf ("   harmonics: 200-900 Hz %+.1f dB\n", add);
        check (add > 2.0, "HARMONICS adds upper harmonics");
    }
    // 10) DELTA is quieter than the full signal (not silent)
    {
        sim::Bass v; v.squeakDb = -18; v.boomDb = 10;
        leviathan::Params pd; pd.delta = true; pd.boom = 0.6f;
        std::vector<float> dry;
        const auto d = process (v, pd, sr, 8, &dry);
        const double rel = 20 * std::log10 (rms (d, from) / rms (dry, from));
        std::printf ("   delta level %.1f dB\n", rel);
        check (rel < -6.0 && rel > -60.0, "HEAR REMOVED plays only what is removed (quieter, not silent)");
    }
    // 11) mono buses work
    {
        sim::Bass v; std::vector<float> R;
        auto L = sim::render (v, sr, 3.0f, &R);
        leviathan::Engine e; e.prepare (sr, 256); e.setParams ({});
        auto l = L; runEngine (e, l, l, 256, 1);
        bool finite = true; for (auto x : l) finite = finite && std::isfinite (x);
        check (finite && rms (l) > 1e-4, "mono in / mono out");
    }

    // 12) the Oracle on simulated basses
    struct Case { const char* name; sim::Bass v; std::vector<const char*> warn; std::vector<const char*> calm; };
    std::vector<Case> cases;
    auto add = [&] (const char* n, auto f, std::vector<const char*> w, std::vector<const char*> calm) { sim::Bass v; f (v); cases.push_back ({ n, v, w, calm }); };
    const std::vector<const char*> all { "LEVEL", "SUB", "MUD", "FLAB", "EVEN", "STRINGS", "MONO", "PHASE" };
    add ("a clean finger bass", [] (auto&) {}, {}, all);
    add ("a clean pick bass", [] (auto& v) { v.pick = true; }, {}, all);
    add ("a little drive", [] (auto& v) { v.fuzz = 2; }, {}, all);
    add ("sub-sonic rumble", [] (auto& v) { v.rumble = 0.3f; }, { "SUB" }, { "MUD", "FLAB", "STRINGS", "MONO", "PHASE" });
    add ("a muddy tone", [] (auto& v) { v.mudDb = 9; }, { "MUD" }, { "SUB", "FLAB", "STRINGS", "MONO", "PHASE" });
    add ("fuzz on the whole bass", [] (auto& v) { v.fuzz = 25; }, { "FLAB" }, { "SUB", "MUD", "STRINGS", "MONO", "PHASE" });
    add ("uneven notes", [] (auto& v) { v.unevenDb = 7; }, { "EVEN" }, { "SUB", "MUD", "FLAB", "STRINGS", "MONO", "PHASE" });
    add ("a booming cab mode", [] (auto& v) { v.boomDb = 14; }, { "EVEN" }, { "SUB", "MUD", "FLAB", "STRINGS", "MONO", "PHASE" });
    add ("string squeaks", [] (auto& v) { v.squeakDb = -18; }, { "STRINGS" }, { "SUB", "MUD", "FLAB", "EVEN", "MONO", "PHASE" });
    add ("lows out of phase L/R", [] (auto& v) { v.stereoFlip = true; }, { "MONO" }, { "FLAB", "EVEN", "STRINGS", "PHASE" });
    add ("a DI + amp blend out of time", [] (auto& v) { v.blendMs = 0.7f; }, { "PHASE" }, { "SUB", "FLAB", "STRINGS", "MONO" });
    add ("a DI + amp blend out of polarity", [] (auto& v) { v.blendFlip = true; }, { "PHASE" }, { "STRINGS", "MONO" });
    add ("recorded too quietly", [] (auto& v) { v.outDb = -40; }, { "LEVEL" }, { "SUB", "MUD", "FLAB", "STRINGS", "MONO", "PHASE" });
    add ("clipped recording", [] (auto& v) { v.clip = true; }, { "LEVEL" }, { "SUB", "MUD", "STRINGS", "MONO", "PHASE" });
    for (auto& c : cases)
    {
        std::vector<float> R;
        auto L = sim::render (c.v, sr, 14.0f, &R);
        leviathan::Engine e; e.prepare (sr, 512); e.setParams ({});
        runEngine (e, L, R);
        const auto r = leviathan::readOracle (e.oracle);
        std::string lamps;
        for (auto& ck : r.checks) lamps += std::string (" ") + ck.name + ":" + "?o!X"[(int) ck.lamp];
        auto lampOf = [&] (const char* n) { for (auto& ck : r.checks) if (std::string (ck.name) == n) return ck.lamp; return leviathan::Lamp::Unknown; };
        bool ok = r.enough;
        for (auto* w : c.warn) ok = ok && lampOf (w) == leviathan::Lamp::Warn;
        for (auto* q : c.calm)
        {
            bool isWarn = false; for (auto* w : c.warn) isWarn = isWarn || std::string (w) == q;
            if (! isWarn) ok = ok && lampOf (q) != leviathan::Lamp::Warn && lampOf (q) != leviathan::Lamp::Caution;
        }
        check (ok, std::string ("Oracle on ") + c.name + ":" + lamps);
    }
    // 13) AUTO-SET moves the chain the right way
    {
        auto learnFor = [&] (sim::Bass v) { std::vector<float> R; auto L = sim::render (v, sr, 12.0f, &R); leviathan::Engine e; e.prepare (sr, 512); e.setParams ({}); runEngine (e, L, R); return leviathan::learnSettings (e.oracle, {}); };
        sim::Bass base, rum, sq, st, un, boom; rum.rumble = 0.3f; sq.squeakDb = -18; st.stereoFlip = true; un.unevenDb = 7; boom.boomDb = 14;
        const auto b = learnFor (base), r = learnFor (rum), s = learnFor (sq), m = learnFor (st), u = learnFor (un), bm = learnFor (boom);
        std::printf ("   auto-set: sub cut %.0f / %.0f Hz, noise %.2f / %.2f, squeeze %.2f / %.2f, boom %.2f / %.2f, mono lows %d / %d\n",
                     b.subCut, r.subCut, b.noise, s.noise, b.squeeze, u.squeeze, b.boom, bm.boom, (int) b.monoLows, (int) m.monoLows);
        check (r.subCut > b.subCut + 8, "AUTO-SET raises SUB CUT for rumble");
        check (s.noise > b.noise + 0.15f, "AUTO-SET tames string noise harder");
        check (m.monoLows && ! b.monoLows, "AUTO-SET turns on MONO LOWS for stereo lows");
        check (u.squeeze > b.squeeze + 0.1f, "AUTO-SET squeezes uneven notes harder");
        check (bm.boom > b.boom + 0.1f, "AUTO-SET pulls a boomy cab mode harder");
    }
    std::printf ("%s (%d failure%s)\n", failures == 0 ? "ALL PASSED" : "FAILED", failures, failures == 1 ? "" : "s");
    return failures == 0 ? 0 : 1;
}
