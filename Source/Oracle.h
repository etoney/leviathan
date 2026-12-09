// THE ORACLE: turns the engine's measurements of the raw bass into advice for the tone (the playing, the bass, the
// amp and the DI), and AUTO-SET turns them into Leviathan settings. No JUCE, so the offline tests can check it.
//
// It only hears the sound, so it can't see the bass or the amp: each finding says what it heard and the usual fix.
// Thresholds were set on a simulated bass (test/bass_sim.h) and are meant to be tuned on real recordings; FLAB
// (saturation) and STRINGS (string noise) most of all.
#pragma once
#include "LeviathanEngine.h"
#include <string>
#include <vector>

namespace leviathan
{
enum class Lamp { Unknown, Ok, Caution, Warn };

struct Check
{
    const char* name = "";  // lamp label
    Lamp lamp = Lamp::Unknown;
    std::string heard;     // what it heard (shown when not Ok)
    std::string fix;       // the one-line fix
};

struct Reading
{
    float sub = 0, mud = 0, low = 0, top = 0, sat = 0;   // tone metrics (dB; sat 0..10)
    float weight = 5;                                    // LOW END gauge: 0 (thin) .. 10 (heavy), 5 is balanced
    bool enough = false;                                 // heard enough playing for the tone checks
    float seconds = 0;
    std::vector<Check> checks;                           // LEVEL SUB MUD FLAB EVEN STRINGS MONO PHASE
};

inline double dbPow (float db) { return std::pow (10.0, db / 10.0); }
inline float powDb (double p) { return (float) (10.0 * std::log10 (std::max (p, 1e-30))); }

inline void measureTone (const OracleFeatures& o, Reading& r)
{
    float b[OracleFeatures::kBands];
    for (int i = 0; i < OracleFeatures::kBands; ++i) b[i] = o.bandDb[(size_t) i].load (std::memory_order_relaxed);
    auto avg = [&] (std::initializer_list<int> idx) { double s = 0; for (int i : idx) s += dbPow (b[i]); return powDb (s / (double) idx.size()); };
    r.sub = b[0] - avg ({ 1, 2 });                            // under 44 Hz vs 44-177 Hz: sub and rumble
    r.mud = avg ({ 3, 4 }) - 0.5f * (b[2] + avg ({ 5 }));     // 177-707 Hz as a bump over its neighbours
    r.low = avg ({ 1, 2 }) - avg ({ 4, 5 });                  // the weight: 44-177 Hz vs 354 Hz-1.4 kHz
    r.top = avg ({ 6, 7 }) - avg ({ 3, 4 });                  // 1.4-5.7 kHz vs 177-707 Hz: clank and string
    // saturation: distortion squashes each note's attack flat (a clean bass's attack stands a few dB over where the
    // note settles), and a heavily distorted one has hardly any attacks left to find
    const int notes = o.notes.load();
    r.seconds = o.activeSeconds.load();
    const float notesPer10 = (float) notes * 10.0f / std::max (1.0f, r.seconds);
    r.sat = notes >= 6 ? std::clamp ((3.5f - o.punchDb.load()) * 1.7f, 0.0f, 10.0f) : 0.0f;
    if (r.seconds >= 6.0f && notesPer10 < 6.0f) r.sat = std::max (r.sat, 9.5f - 0.5f * notesPer10);
    r.weight = std::clamp (5.0f + (r.low - 10.0f) * 0.4f, 0.0f, 10.0f);
    r.enough = r.seconds >= 3.0f;
}

inline Reading readOracle (const OracleFeatures& o)
{
    Reading r;
    r.checks.reserve (8);   // the checks below hold references into this vector
    measureTone (o, r);
    const float level = o.levelDb.load();

    auto check = [&] (const char* name) -> Check& { Check c; c.name = name; r.checks.push_back (c); return r.checks.back(); };
    auto set = [] (Check& c, Lamp l, const std::string& heard, const std::string& fix) { c.lamp = l; if (l != Lamp::Ok) { c.heard = heard; c.fix = fix; } };
    auto grade = [&] (Check& c, float v, float amber, float red, const std::string& heard, const std::string& fix)
    {
        if (! r.enough) return;
        set (c, v >= red ? Lamp::Warn : v >= amber ? Lamp::Caution : Lamp::Ok, heard, fix);
    };

    // LEVEL
    auto& lvl = check ("LEVEL");
    if (o.clips.load() > 0)
        set (lvl, Lamp::Warn, "Clipping in the recording (" + std::to_string (o.clips.load()) + "x). Nothing can undo that.",
             "Record again with the DI or interface gain lower: peaks around -10 dBFS.");
    else if (r.enough)
    {
        if (level < -42.0f) set (lvl, Lamp::Warn, "Recorded very quietly: noise comes up with it.", "Raise the DI or interface gain until the hardest notes peak around -10 dBFS.");
        else if (level < -34.0f) set (lvl, Lamp::Caution, "Recorded on the quiet side.", "A little more DI or interface gain: peaks around -10 dBFS.");
        else lvl.lamp = Lamp::Ok;
    }

    // SUB
    auto& sub = check ("SUB");
    grade (sub, r.sub, -9.0f, -4.0f, "A lot of deep sub or rumble (under 45 Hz): it eats headroom and blurs the low end.",
           "Turn the bass or amp's low knob down a little (fine if it's a 5-string or drop tuning). SUB CUT takes the rest.");

    // MUD
    auto& mud = check ("MUD");
    grade (mud, r.mud, 5.0f, 7.0f, "A muddy bump in the low mids (200-700 Hz): notes blur together.",
           "Cut the low mids on the amp or bass a little, or move the amp mic off the speaker's centre. RESONANCE takes the rest.");

    // FLAB: distortion on the whole bass, lows included
    auto& flab = check ("FLAB");
    grade (flab, r.sat, 5.5f, 8.5f, "Heavy distortion on the whole bass, lows included: the low end goes flabby.",
           "Distort only the top: blend in a clean DI for the lows, or record clean and use SPLIT with GRIT here.");

    // EVEN: note-to-note level, and notes that boom on a room or cab mode
    auto& even = check ("EVEN");
    {
        const bool comb = o.combDepth.load() >= 9.0f;   // a comb's bumps are PHASE's job
        const float spread = o.noteSpread.load(), boom = comb ? 0.0f : o.boomDb.load();
        if (r.enough && o.notes.load() >= 8)
        {
            if (spread >= 3.6f) set (even, Lamp::Warn, "Notes jump around in level (" + std::to_string ((int) std::lround (spread * 2)) + " dB apart, typically).",
                                     "Even out your picking or plucking strength, or add a compressor while recording. The LEVELER takes the rest.");
            else if (boom >= 7.0f || spread >= 2.6f)
                set (even, boom >= 7.0f ? Lamp::Warn : Lamp::Caution,
                     boom >= 4.5f ? "Some notes boom louder than others (around " + std::to_string ((int) std::lround (o.boomHz.load())) + " Hz): a room or cab ringing."
                                  : "Some notes come out louder than others.",
                     boom >= 4.5f ? "Move the cab or mic away from walls and corners, or record the DI. BOOM takes the rest."
                                  : "Even out your playing a little. The LEVELER takes the rest.");
            else if (boom >= 4.5f)
                set (even, Lamp::Caution, "Some notes boom louder than others (around " + std::to_string ((int) std::lround (o.boomHz.load())) + " Hz): a room or cab ringing.",
                     "Move the cab or mic away from walls and corners, or record the DI. BOOM takes the rest.");
            else even.lamp = Lamp::Ok;
        }
    }

    // STRINGS: finger squeaks, fret clank
    auto& str = check ("STRINGS");
    if (r.enough)
    {
        const int n = o.squeaks.load();
        const float per10 = (float) n * 10.0f / std::max (1.0f, r.seconds);
        if (n >= 3 && per10 >= 4.0f) set (str, Lamp::Warn, "Lots of string noise: finger squeaks and fret clank (" + std::to_string (n) + "x).",
                                          "Lift your fingers off the strings when you shift, try flatwound or coated strings, or lower the treble. NOISE takes the rest.");
        else if (n >= 2 && per10 >= 1.0f) set (str, Lamp::Caution, "Some string squeaks or clank.", "Lift your fingers when you shift. NOISE cleans up the odd one.");
        else str.lamp = Lamp::Ok;
    }

    // MONO: stereo lows that thin out or cancel in mono
    auto& mono = check ("MONO");
    if (r.enough)
    {
        if (! o.stereo.load()) mono.lamp = Lamp::Ok;
        else
        {
            const float side = o.lowSideDb.load(), corr = o.lowCorr.load();
            if (corr < 0.5f || side > -6.0f) set (mono, Lamp::Warn, "The lows differ between left and right: they thin out or cancel in mono.",
                                                  "Record the bass in mono, and keep stereo effects off the low end. MONO LOWS fixes it here.");
            else if (side > -15.0f) set (mono, Lamp::Caution, "Some stereo spread in the lows.", "Keep the low end in mono. MONO LOWS fixes it here.");
            else mono.lamp = Lamp::Ok;
        }
    }

    // PHASE: a DI and an amp blended out of time or out of polarity
    auto& phase = check ("PHASE");
    if (o.activeSeconds.load() >= 5.0f)
    {
        const float depth = o.combDepth.load();
        const int dips = o.combDips.load();
        if (depth >= 10.0f || (depth >= 9.0f && dips >= 2))
            set (phase, Lamp::Warn, "Deep notches in the tone: a DI and amp (or two mics) cancelling each other.",
                 "Line up the DI and amp tracks (nudge the amp earlier), or flip the polarity of one and keep whichever sounds fuller.");
        else if (depth >= 8.0f)
            set (phase, Lamp::Caution, "A notch in the tone, maybe a DI and amp slightly out of time.",
                 "Try flipping the polarity of the amp or DI track, or nudge it a fraction of a millisecond.");
        else phase.lamp = Lamp::Ok;
    }
    else if (r.enough) phase.heard = "Keep playing: PHASE needs a few more seconds of notes.";

    return r;
}

// AUTO-SET: Leviathan settings from what the Oracle heard. Levels, SPLIT's GRIT and SQUASH, KICK SPACE and POLISH
// are left alone.
inline Params learnSettings (const OracleFeatures& o, Params p)
{
    const auto r = readOracle (o);
    auto lampOf = [&] (const char* name) { for (auto& c : r.checks) if (std::string (c.name) == name) return c.lamp; return Lamp::Unknown; };
    const float per10 = (float) o.squeaks.load() * 10.0f / std::max (1.0f, r.seconds);
    const bool comb = o.combDepth.load() >= 9.0f;
    p.subCut  = std::clamp (30.0f + std::max (0.0f, r.sub + 10.0f) * 2.0f, 28.0f, 50.0f);
    p.noise   = std::clamp (0.25f + 0.08f * per10, 0.2f, 0.8f);
    p.depth   = std::clamp (0.3f + o.resonance.load() * 0.15f + std::max (0.0f, r.mud - 4.0f) * 0.05f, 0.25f, 0.7f);
    p.boom    = std::clamp (0.3f + std::max (0.0f, (comb ? 0.0f : o.boomDb.load()) - 2.0f) * 0.1f, 0.25f, 0.8f);
    p.squeeze = std::clamp (0.3f + std::max (0.0f, o.noteSpread.load() - 1.0f) * 0.12f, 0.3f, 0.75f);
    const Lamp m = lampOf ("MONO");
    p.monoLows = m == Lamp::Warn || m == Lamp::Caution || p.monoLows;
    p.thump = r.weight < 3.5f ? 1.5f : (r.weight > 7.0f ? -1.5f : 0.0f);
    p.growl = r.mud > 5.0f ? 1.0f : 0.0f;
    p.clank = r.top < -18.0f ? 1.5f : 0.0f;
    p.sub   = r.sub > -6.0f ? -1.5f : 0.0f;
    p.subOn = p.noiseOn = p.resOn = p.levelOn = p.sculptOn = true;
    p.delta = false;
    return p;
}
} // namespace leviathan
