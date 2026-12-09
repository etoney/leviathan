// A crude bass generator for the offline tests: a Karplus-Strong string playing an 8th-note riff (E1 to A2) with
// a rest every other bar, through a DI / amp tone, with switchable problems: extra sub and rumble, mud, fuzz on the
// whole bass, uneven notes, a room / cab boom, finger squeaks and fret clank, stereo lows, a DI + amp blend out of
// time or out of polarity, clipping. Not a real bass: it only has to land on the right side of each Oracle check.
// kick() renders a kick drum on beats 1 and 3 of the same tempo, for the sidechain.
#pragma once
#include "../Source/LeviathanEngine.h"
#include <random>
#include <vector>

namespace sim
{
struct Bass
{
    float subDb = 0;          // extra low end under 50 Hz (shelf)
    float rumble = 0;         // level of a sub-sonic rumble (under 25 Hz), relative to the bass
    float mudDb = 0;          // extra 300 Hz
    float fuzz = 0;           // drive of a fuzz on the whole bass, lows included (0 = clean)
    float unevenDb = 0;       // random note-to-note level spread (+-)
    float boomDb = 0;         // a narrow room / cab mode at boomHz
    float boomHz = 98;
    float squeakDb = -120;    // finger squeaks and fret clank between notes, relative to the bass
    bool stereoWide = false;  // L and R lows out of time (a stereo chorus / Haas on the lows)
    bool stereoFlip = false;  // R's lows out of polarity
    float blendMs = 0;        // a DI + amp blend with the amp this late (comb filtering)
    bool blendFlip = false;   // a DI + amp blend with the amp's polarity flipped (the lows cancel)
    float noiseDb = -100;     // hiss floor
    float outDb = -10;        // output level (peak-ish)
    bool clip = false;        // hard clip at 0 dBFS (after +12 dB)
    bool pick = false;        // brighter attack
};

struct String
{
    std::vector<float> buf; int pos = 0; float damp = 0.999f, lp = 0, c = 0.3f;   // c: the loop's one-pole low-pass (lower = darker)
    void pluck (float freq, float sr, float amp, std::mt19937& rng, float bright)
    {
        const int len = std::max (2, (int) (sr / freq));
        buf.assign ((size_t) len, 0.0f); pos = 0;
        std::uniform_real_distribution<float> u (-1, 1);
        float lp = 0;
        for (auto& v : buf) { lp = (1 - bright) * lp + bright * u (rng); v = lp; }
        float mean = 0, pk = 1e-6f;
        for (auto v : buf) mean += v;
        mean /= (float) len;
        for (auto& v : buf) { v -= mean; pk = std::max (pk, std::abs (v)); }
        for (auto& v : buf) v *= amp / pk;
    }
    float tick()
    {
        if (buf.empty()) return 0;
        const int n = (int) buf.size(), nx = (pos + 1) % n;
        (void) nx;
        const float v = buf[(size_t) pos];
        lp += c * (v - lp);
        buf[(size_t) pos] = damp * lp;
        pos = (pos + 1) % n;
        return v;
    }
};

inline float kPiF() { return 3.14159265358979f; }
constexpr float kBpm = 110;
inline float eighthSec() { return 60.0f / kBpm / 2.0f; }

// Renders `seconds` of the riff. Mono unless a stereo option is on (then `right` gets a different R).
inline std::vector<float> render (const Bass& a, float sr, float seconds, std::vector<float>* right = nullptr, unsigned seed = 7)
{
    using leviathan::Biquad;
    std::mt19937 rng (seed);
    std::uniform_real_distribution<float> u (-1, 1);
    std::normal_distribution<float> nd (0, 1);
    const int n = (int) (sr * seconds);
    std::vector<float> di ((size_t) n, 0.0f), squeak ((size_t) n, 0.0f);
    String s;
    const float eighth = eighthSec();
    // E1 E1 G1 A1 | E1 D2 B1 A1 | E2 E1 G1 G2 | A1 C2 B1 rest ...
    const float notes[] = { 41.2f, 41.2f, 49.0f, 55.0f, 41.2f, 73.4f, 61.7f, 55.0f, 82.4f, 41.2f, 49.0f, 98.0f, 55.0f, 65.4f, 61.7f, 0.0f };
    int nextEvent = 0, step = 0;
    Biquad sqBp;
    int sqLeft = 0; float sqFreq = 3000, sqAmp = 0;
    for (int i = 0; i < n; ++i)
    {
        if (i >= nextEvent)
        {
            const int bar = step / 8, p = step % 8;
            const float f = notes[step % 16];
            const bool rest = f <= 0.0f || ((bar % 2 == 1) && p == 7);
            if (rest) s.damp = 0.98f;
            else
            {
                const float lvl = a.unevenDb > 0 ? leviathan::dbToGain (a.unevenDb * u (rng)) : 1.0f;
                s.pluck (f, sr, 0.8f * lvl, rng, a.pick ? 0.8f : 0.5f);
                s.c = a.pick ? 0.45f : 0.3f; s.lp = 0;
                s.damp = std::pow (10.0f, -7.0f / 20.0f / f);   // the note dies away about 7 dB a second
            }
            // string noise: a squeak (a slide on a wound string) or a clank, half-way between some notes
            if (a.squeakDb > -100 && step % 3 == 1) { sqLeft = (int) (0.05f * sr); sqFreq = 2500.0f + 2500.0f * (0.5f + 0.5f * u (rng)); sqAmp = leviathan::dbToGain (a.squeakDb); }
            ++step; nextEvent = (int) ((float) step * eighth * sr);
        }
        di[(size_t) i] = s.tick();
        if (sqLeft > 0 && i > nextEvent - (int) (0.5f * eighth * sr))
        {
            if ((sqLeft & 63) == 0) sqBp.bandpass (sr, sqFreq *= 1.01f, 6.0);
            const float env = std::sin (kPiF() * (float) sqLeft / (0.05f * sr));
            squeak[(size_t) i] = sqBp.process (u (rng)) * sqAmp * env * 6.0f;
            --sqLeft;
        }
    }

    // the tone: a DI with a little body, optional fuzz, then the requested problems
    Biquad body, tilt, sub, mud, boom, top, fuzzLp, ampLp, ampHp;
    body.peak (sr, 100, 0.7, 3); tilt.highShelf (sr, 350, a.pick ? -9 : -14); top.lowpass (sr, 4500, 0.7071);
    sub.lowShelf (sr, 50, a.subDb); mud.peak (sr, 300, 1.2, a.mudDb); boom.peak (sr, a.boomHz, 6.0, a.boomDb);
    fuzzLp.lowpass (sr, 3500, 0.7071);
    ampLp.lowpass (sr, 2500, 0.8); ampHp.highpass (sr, 50, 0.7);
    std::vector<float> out ((size_t) n);
    const int blendD = (int) std::lround (a.blendMs * 0.001f * sr);
    std::vector<float> amp ((size_t) n, 0.0f);
    for (int i = 0; i < n; ++i)
    {
        float x = body.process (di[(size_t) i]);
        if (a.fuzz > 0) x = fuzzLp.process (std::tanh (x * a.fuzz) / std::tanh (a.fuzz) * 0.8f);
        x = top.process (tilt.process (x)) + squeak[(size_t) i];
        out[(size_t) i] = x;
        amp[(size_t) i] = ampLp.process (ampHp.process (x));
    }
    if (a.blendMs > 0 || a.blendFlip)
        for (int i = 0; i < n; ++i)
        {
            const float v = i >= blendD ? amp[(size_t) (i - blendD)] : 0.0f;
            out[(size_t) i] = 0.5f * out[(size_t) i] + 0.5f * (a.blendFlip ? -v : v);
        }
    Biquad rum1, rum2; rum1.lowpass (sr, 20, 0.7071); rum2.lowpass (sr, 20, 0.7071);
    for (int i = 0; i < n; ++i)
    {
        float x = boom.process (mud.process (sub.process (out[(size_t) i])));
        if (a.rumble > 0) x += a.rumble * 30.0f * rum2.process (rum1.process (nd (rng)));
        out[(size_t) i] = x;
    }
    // normalise to the requested peak-ish level
    float pk = 1e-9f; for (auto v : out) pk = std::max (pk, std::abs (v));
    const float g = leviathan::dbToGain (a.outDb) / pk;
    for (auto& v : out) v *= g;

    std::vector<float> L = out, R = out;
    if (a.stereoWide || a.stereoFlip)
    {
        Biquad lp; lp.lowpass (sr, 150, 0.7071);
        const int d = (int) (0.004f * sr);
        for (int i = 0; i < n; ++i)
        {
            if (a.stereoFlip) R[(size_t) i] = out[(size_t) i] - 2.0f * lp.process (out[(size_t) i]);
            else R[(size_t) i] = i >= d ? out[(size_t) (i - d)] : 0.0f;
        }
    }
    const float ng = leviathan::dbToGain (a.noiseDb);
    for (int i = 0; i < n; ++i)
    {
        L[(size_t) i] += ng * nd (rng); R[(size_t) i] += ng * nd (rng);
        if (a.clip) { L[(size_t) i] = std::clamp (L[(size_t) i] * 4.0f, -1.0f, 1.0f); R[(size_t) i] = std::clamp (R[(size_t) i] * 4.0f, -1.0f, 1.0f); }
    }
    if (right) *right = R;
    return L;
}

// A kick drum on beats 1 and 3 (every 4th eighth), a pitch drop from 120 to 50 Hz, for the sidechain.
inline std::vector<float> kick (float sr, float seconds, float levelDb = -6)
{
    const int n = (int) (sr * seconds), every = (int) (4.0f * eighthSec() * sr);
    std::vector<float> k ((size_t) n, 0.0f);
    const float g = leviathan::dbToGain (levelDb);
    for (int start = 0; start < n; start += every)
    {
        float ph = 0;
        for (int i = 0; i < (int) (0.35f * sr) && start + i < n; ++i)
        {
            const float t = (float) i / sr;
            const float f = 50.0f + 70.0f * std::exp (-t * 30.0f);
            ph += 2.0f * kPiF() * f / sr;
            k[(size_t) (start + i)] = g * std::sin (ph) * std::exp (-t * 9.0f);
        }
    }
    return k;
}
} // namespace sim
