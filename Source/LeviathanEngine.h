// Leviathan DSP engine (no JUCE, so the offline tests can build it on their own).
//
// Signal chain, in order:
//   input trim -> CLEANUP (SUB CUT: 24 dB/oct high-pass under the lowest note + NOISE: a string / fret noise tamer that
//      dips the top only while a squeak or clank jumps out of the bass's own top end)
//   -> SPLIT (Linkwitz-Riley crossover: the lows stay clean, optionally mono; GRIT distorts and SQUASH compresses only
//      the top, so the low end never goes flabby)
//   -> RESONANCE (STFT, linked L/R: BOOM evens out notes that boom louder than their neighbours (a room or cab mode),
//      DEPTH ducks narrow ringing peaks in the mids that flare above the tone's own smooth shape)
//   -> LEVELER (an RMS compressor with automatic make-up; PUNCH lets the attack of each note through)
//   -> SCULPT (Sub, Thump, Growl, Clank) -> KICK SPACE (ducks the bass's lows when the kick on the sidechain hits)
//   -> POLISH (HARMONICS: upper harmonics of the low end so it's heard on small speakers, HEAT: soft saturation)
//   -> mix / output trim.
// HEAR REMOVED (delta) plays only what NOISE + RESONANCE take out.
//
// The ORACLE analyser listens to the raw input (the bass as recorded: DI, amp, or both) and keeps running
// measurements: octave-band balance, level and clipping, saturation, note-to-note level spread, string noise,
// stereo lows, and comb-filter dips from a DI + amp blend. Oracle.h turns them into advice.
#pragma once
#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <complex>
#include <cstring>
#include <vector>

namespace leviathan
{
constexpr float kPi = 3.14159265358979f;

inline float dbToGain (float db) { return std::pow (10.0f, db * 0.05f); }
inline float gainToDb (float g, float floorDb = -120.0f) { return g > 0.0f ? std::max (floorDb, 20.0f * std::log10 (g)) : floorDb; }
inline float powToDb (double p, float floorDb = -140.0f) { return p > 1e-30 ? std::max (floorDb, (float) (10.0 * std::log10 (p))) : floorDb; }

//==============================================================================
// RBJ biquad, transposed direct form II
struct Biquad
{
    float b0 = 1, b1 = 0, b2 = 0, a1 = 0, a2 = 0;
    float z1 = 0, z2 = 0;
    void reset() { z1 = z2 = 0; }
    inline float process (float x)
    {
        const float y = b0 * x + z1;
        z1 = b1 * x - a1 * y + z2;
        z2 = b2 * x - a2 * y;
        return y;
    }
    void set (double B0, double B1, double B2, double A0, double A1, double A2)
    {
        b0 = (float) (B0 / A0); b1 = (float) (B1 / A0); b2 = (float) (B2 / A0); a1 = (float) (A1 / A0); a2 = (float) (A2 / A0);
    }
    void lowpass (double sr, double f, double q)
    {
        f = std::min (f, sr * 0.49);
        const double w = 2 * 3.14159265358979 * f / sr, c = std::cos (w), al = std::sin (w) / (2 * q);
        set ((1 - c) / 2, 1 - c, (1 - c) / 2, 1 + al, -2 * c, 1 - al);
    }
    void highpass (double sr, double f, double q)
    {
        f = std::min (f, sr * 0.49);
        const double w = 2 * 3.14159265358979 * f / sr, c = std::cos (w), al = std::sin (w) / (2 * q);
        set ((1 + c) / 2, -(1 + c), (1 + c) / 2, 1 + al, -2 * c, 1 - al);
    }
    void bandpass (double sr, double f, double q)   // 0 dB peak gain
    {
        f = std::min (f, sr * 0.49);
        const double w = 2 * 3.14159265358979 * f / sr, c = std::cos (w), al = std::sin (w) / (2 * q);
        set (al, 0, -al, 1 + al, -2 * c, 1 - al);
    }
    void peak (double sr, double f, double q, double db)
    {
        f = std::min (f, sr * 0.49);
        const double A = std::pow (10.0, db / 40.0), w = 2 * 3.14159265358979 * f / sr, c = std::cos (w), al = std::sin (w) / (2 * q);
        set (1 + al * A, -2 * c, 1 - al * A, 1 + al / A, -2 * c, 1 - al / A);
    }
    void lowShelf (double sr, double f, double db)
    {
        f = std::min (f, sr * 0.49);
        const double A = std::pow (10.0, db / 40.0), w = 2 * 3.14159265358979 * f / sr, c = std::cos (w), s = std::sin (w);
        const double al = s / 2 * std::sqrt (2.0), sa = 2 * std::sqrt (A) * al;
        set (A * ((A + 1) - (A - 1) * c + sa), 2 * A * ((A - 1) - (A + 1) * c), A * ((A + 1) - (A - 1) * c - sa),
             (A + 1) + (A - 1) * c + sa, -2 * ((A - 1) + (A + 1) * c), (A + 1) + (A - 1) * c - sa);
    }
    void highShelf (double sr, double f, double db)
    {
        f = std::min (f, sr * 0.49);
        const double A = std::pow (10.0, db / 40.0), w = 2 * 3.14159265358979 * f / sr, c = std::cos (w), s = std::sin (w);
        const double al = s / 2 * std::sqrt (2.0), sa = 2 * std::sqrt (A) * al;
        set (A * ((A + 1) + (A - 1) * c + sa), -2 * A * ((A - 1) + (A + 1) * c), A * ((A + 1) + (A - 1) * c - sa),
             (A + 1) - (A - 1) * c + sa, 2 * ((A - 1) - (A + 1) * c), (A + 1) - (A - 1) * c - sa);
    }
};

//==============================================================================
// Iterative radix-2 complex FFT with precomputed twiddles
class FFT
{
public:
    void prepare (int n)
    {
        N = n; logN = 0; while ((1 << logN) < N) ++logN;
        tw.resize ((size_t) N / 2);
        for (int i = 0; i < N / 2; ++i) tw[(size_t) i] = std::polar (1.0f, -2.0f * kPi * (float) i / (float) N);
        rev.resize ((size_t) N);
        for (int i = 0; i < N; ++i)
        {
            int r = 0; for (int b = 0; b < logN; ++b) if (i & (1 << b)) r |= 1 << (logN - 1 - b);
            rev[(size_t) i] = r;
        }
    }
    void forward (std::complex<float>* d) const { run (d, false); }
    void inverse (std::complex<float>* d) const { run (d, true); }   // unscaled
    int size() const { return N; }
private:
    void run (std::complex<float>* d, bool inv) const
    {
        for (int i = 0; i < N; ++i) if (i < rev[(size_t) i]) std::swap (d[i], d[rev[(size_t) i]]);
        for (int len = 2; len <= N; len <<= 1)
        {
            const int half = len >> 1, step = N / len;
            for (int i = 0; i < N; i += len)
                for (int j = 0; j < half; ++j)
                {
                    auto w = tw[(size_t) (j * step)]; if (inv) w = std::conj (w);
                    const auto u = d[i + j], v = d[i + j + half] * w;
                    d[i + j] = u + v; d[i + j + half] = u - v;
                }
        }
    }
    int N = 0, logN = 0;
    std::vector<std::complex<float>> tw;
    std::vector<int> rev;
};

//==============================================================================
struct Params
{
    float inputDb = 0;
    bool subOn = true;     float subCut = 32;        // Hz
    bool noiseOn = true;   float noise = 0.35f;      // string / fret noise tamer amount
    bool splitOn = true;   float splitHz = 140, grit = 0, squash = 0.25f; bool monoLows = false;
    bool resOn = true;     float depth = 0.35f, boom = 0.4f, sharp = 0.5f;
    bool levelOn = true;   float squeeze = 0.4f, punch = 0.4f;
    bool sculptOn = true;  float sub = 0, thump = 0, growl = 0, clank = 0;   // dB
    bool kickOn = true;    float duck = 0.5f, duckLen = 120;                 // duck amount, release in ms
    bool polishOn = true;  float harmonics = 0.2f, heat = 0.15f;
    float mix = 1.0f, outputDb = 0;
    bool delta = false;
};

//==============================================================================
// Everything the Oracle has measured on the raw input. Written by the audio thread, read by the UI.
struct OracleFeatures
{
    static constexpr int kBands = 10;   // octave bands centred 31 Hz .. 16 kHz
    std::atomic<float> activeSeconds { 0 };
    std::array<std::atomic<float>, kBands> bandDb {};
    std::atomic<float> levelDb { -100 }, crestDb { 0 }, flatness { 0 }, plateau { 0 };   // plateau: share of time near the peaks
    std::atomic<int> clips { 0 };
    std::atomic<bool> stereo { false };
    std::atomic<float> lowSideDb { -100 }, lowCorr { 1 };     // stereo lows (under 150 Hz): side vs mid, and L/R correlation
    std::atomic<int> notes { 0 };
    std::atomic<float> noteSpread { 0 };                      // standard deviation of note levels, dB
    std::atomic<float> punchDb { 0 };                         // a note's attack over where it settles 100-150 ms later
    std::atomic<int> squeaks { 0 };                           // string / fret noise events
    std::atomic<float> combDepth { 0 };                       // deepest dip in the long-term 200 Hz-4 kHz spectrum, dB
    std::atomic<int> combDips { 0 };                          // how many deep dips (8 dB+)
    std::atomic<float> resonance { 0 };                       // how much ringing the mids suppressor sees
    std::atomic<float> boomDb { 0 }, boomHz { 0 };            // the loudest standing bump in the low end (a room / cab mode)
    std::atomic<int> generation { 0 };                        // bumped on reset
};

// Band edges for OracleFeatures::bandDb (Hz)
inline float bandLo (int b) { static const float e[] = { 22, 44, 88, 177, 354, 707, 1414, 2828, 5657, 11314 }; return e[b]; }
inline float bandHi (int b) { static const float e[] = { 44, 88, 177, 354, 707, 1414, 2828, 5657, 11314, 20000 }; return e[b]; }
inline const char* bandName (int b) { static const char* n[] = { "31", "63", "125", "250", "500", "1k", "2k", "4k", "8k", "16k" }; return n[b]; }

//==============================================================================
class Engine
{
public:
    static constexpr int kDisplayPoints = 160;   // log-spaced 20 Hz .. 20 kHz

    // display data for THE DEPTHS screen (dB), written by the audio thread
    std::array<std::atomic<float>, kDisplayPoints> dispIn {}, dispOut {}, dispCut {};
    std::atomic<float> grNoise { 0 }, grSquash { 0 }, grRes { 0 }, grLevel { 0 }, grKick { 0 };   // dB of reduction, for the plates
    std::atomic<float> inLevel { 0 }, outLevel { 0 };
    std::atomic<bool> kickHeard { false };   // something is coming in on the sidechain
    OracleFeatures oracle;

    void prepare (double sampleRate, int /*maxBlock*/)
    {
        sr = sampleRate;
        N = sr > 140000 ? 8192 : (sr > 70000 ? 4096 : 2048);
        hop = N / 4;
        fft.prepare (N);
        win.assign ((size_t) N, 0.0f); hann.assign ((size_t) N, 0.0f);
        for (int i = 0; i < N; ++i)
        {
            const float h = 0.5f - 0.5f * std::cos (2.0f * kPi * (float) i / (float) N);
            hann[(size_t) i] = h; win[(size_t) i] = std::sqrt (h);
        }
        const int nb = N / 2 + 1;
        for (int c = 0; c < 2; ++c)
        {
            inFifo[c].assign ((size_t) N, 0.0f); outAcc[c].assign ((size_t) N, 0.0f);
            preDelay[c].assign ((size_t) N, 0.0f); dryDelay[c].assign ((size_t) N, 0.0f);
            spec[c].assign ((size_t) N, {});
        }
        scRing.assign ((size_t) N, 0.0f);
        anaFifo.assign ((size_t) N, 0.0f); anaSpec.assign ((size_t) N, {});
        pw.assign ((size_t) nb, 0.0f); fineDb.assign ((size_t) nb, 0.0f); broadDb.assign ((size_t) nb, 0.0f);
        prefix.assign ((size_t) nb + 1, 0.0); gainDb.assign ((size_t) nb, 0.0f); focus.assign ((size_t) nb, 0.0f);
        smIn.assign ((size_t) nb, -120.0f); smOut.assign ((size_t) nb, -120.0f);
        fineHw.assign ((size_t) nb, 1); broadHw.assign ((size_t) nb, 1);
        boomCur.assign ((size_t) nb, -200.0f); ltAvg.assign ((size_t) nb, 0.0); boomFrames = 0;
        ltSpec.assign ((size_t) nb, 0.0); combS.assign ((size_t) nb, 0.0f);
        for (int k = 0; k < nb; ++k)
        {
            const float f = std::max (binHz (k), 1.0f), lf = std::log2 (f);
            // the ring suppressor works from 150 Hz to 5 kHz, fading in and out at the edges (BOOM has the lows)
            const float lo = std::clamp ((lf - std::log2 (150.0f)) / 1.0f, 0.0f, 1.0f);
            const float hi = std::clamp ((std::log2 (5000.0f) - lf) / 0.7f, 0.0f, 1.0f);
            focus[(size_t) k] = lo * hi;
        }
        kb0 = std::max (1, (int) std::floor (28.0 / binHz (1)));
        kb1 = std::min (nb - 2, (int) std::ceil (330.0 / binHz (1)));
        lastSharp = -1;
        for (int p = 0; p < kDisplayPoints; ++p)
        {
            dispIn[(size_t) p] = -120; dispOut[(size_t) p] = -120; dispCut[(size_t) p] = 0;
            const float f = 20.0f * std::pow (1000.0f, (float) p / (float) (kDisplayPoints - 1));
            dispBin[(size_t) p] = std::min (nb - 1, std::max (1, (int) std::lround (f / (float) sr * (float) N)));
        }
        pos = 0; hopCount = 0;
        frameLen = std::max (1, (int) std::lround (sr * 0.01));
        look = std::max (1, (int) std::lround (sr * 0.002));
        subLen = std::max (16, (int) std::lround (sr * 0.005));   // the duck starts 2 ms before the kick lands
        // oracle detectors on the raw input
        for (int c = 0; c < 2; ++c) oLowLp[c].lowpass (sr, 150, 0.7071);
        oHi[0].highpass (sr, 1000, 0.7071); oHi[1].highpass (sr, 1000, 0.7071);
        oHf[0].highpass (sr, 2500, 0.7071); oHf[1].highpass (sr, 2500, 0.7071);
        oBpHp.highpass (sr, 60, 0.7071); oBpLp.lowpass (sr, 1500, 0.7071);
        plWin.assign ((size_t) std::max (16, (int) std::lround (sr * 0.04)), 0.0f);
        resetFilters();
        resetOracle();
        smoothed = target; first = true;
    }

    int latency() const { return N; }
    void setParams (const Params& p) { target = p; }

    void resetOracle()
    {
        auto& o = oracle;
        o.activeSeconds = 0; for (auto& b : o.bandDb) b = -100.0f;
        o.levelDb = -100; o.crestDb = 0; o.flatness = 0; o.plateau = 0; plAcc = 0; plCount = 0; plN = 0; o.clips = 0; o.stereo = false;
        o.lowSideDb = -100; o.lowCorr = 1; o.notes = 0; o.noteSpread = 0; o.punchDb = 0; o.squeaks = 0;
        o.combDepth = 0; o.combDips = 0; o.resonance = 0; o.boomDb = 0; o.boomHz = 0;
        ++o.generation;
        bandPow.fill (0); activeFrames = 0; activeSpecFrames = 0;
        levelPowAcc = 0; crestAcc = 0; flatAcc = 0; resAcc = 0;
        lowMidAcc = 0; lowSideAcc = 0; lowLR = 0; lowLL = 0; lowRR = 0;
        runPeakDb = -120; clipRun = 0; stereoSeen = false;
        hiHist.fill (-140); lowHist.fill (-140); histPos = 0;
        sinceOnset = 100; jumpWait = 0; noteWatch = -1; punchWatch = -1; punchCount = 0; punchAcc = 0; noteMax = -140; noteLevels.fill (0); noteCount = 0;
        squeakHold = 0;
        std::fill (ltSpec.begin(), ltSpec.end(), 0.0);
        fAcc = {}; fN = 0;
    }

    // L and R may be the same pointer (mono). numCh 1 or 2. sc = the sidechain (the kick), or nullptr.
    void process (float* const* ch, int numCh, int n, const float* const* sc = nullptr, int scCh = 0)
    {
        numCh = std::clamp (numCh, 1, 2);
        int done = 0;
        while (done < n)
        {
            const int len = std::min (32, n - done);
            updateParams();
            float* d[2] = { ch[0] + done, ch[numCh > 1 ? 1 : 0] + done };
            const float* s[2] = { nullptr, nullptr };
            if (sc != nullptr && scCh > 0 && sc[0] != nullptr) { s[0] = sc[0] + done; s[1] = (scCh > 1 && sc[1] != nullptr ? sc[1] : sc[0]) + done; }
            processChunk (d, numCh, len, s);
            done += len;
        }
    }

private:
    //==========================================================================
    float binHz (int k) const { return (float) k * (float) sr / (float) N; }

    void resetFilters()
    {
        for (int c = 0; c < 2; ++c)
        {
            for (auto& b : subHp[c]) b.reset();
            for (auto& b : xLp[c]) b.reset();
            for (auto& b : xHp[c]) b.reset();
            noiseShelf[c] = Biquad(); gritLp[c].reset();
            subF[c].reset(); thumpF[c].reset(); growlF[c].reset(); clankF[c].reset();
            kickLp[c].reset(); for (auto& b : hLp[c]) b.reset(); for (auto& b : hBp[c]) b.reset();
            dcX[c] = dcY[c] = 0;
        }
        noiseSc.reset(); noiseLow.reset(); lvHp.reset(); scLp[0].reset(); scLp[1].reset();
        nLong = -30.0f; nGr = 0; nShelfDb = 0; nSeen = 0; sfN = 0; inCount = 0; sfCount = 0; sfHf = sfFull = sfLow = 0;
        sfHfDb.fill (-140); sfFullDb.fill (-140); sfLowP.fill (0); noiseDecision.fill (0);
        sqEnv = 0; sqLong = 1e-6f; sqInLong = sqOutLong = 1e-6f; sqMakeup = 0; sqGr = 0;
        gInLong = gOutLong = 1e-6f; gMakeup = 0;
        pkEnv = 0; pkLong = 1e-4f; pkMakeup = 0; lvlInLong = lvlOutLong = 1e-6f; playEnv = 1e-4f; playLong = 1e-4f;
        scEnv = 0; scPeak = 1e-4f; duckGr = 0; shelfDb = 0; kickCoefCount = 0; scQuiet = 1 << 30; hEnv = 0;
        std::fill (scRing.begin(), scRing.end(), 0.0f); scPos = 0;
        std::fill (gainDb.begin(), gainDb.end(), 0.0f);
    }

    static float approach (float cur, float tgt, float k) { return cur + (tgt - cur) * k; }

    void updateParams()
    {
        const float k = first ? 1.0f : 0.25f;   // ~4 ms per 32-sample chunk at 48 kHz
        auto& s = smoothed; const auto& t = target;
        s.inputDb = approach (s.inputDb, t.inputDb, k);
        s.subCut = approach (s.subCut, t.subCut, k);
        s.noise = approach (s.noise, t.noise, k);
        s.splitHz = approach (s.splitHz, t.splitHz, k); s.grit = approach (s.grit, t.grit, k); s.squash = approach (s.squash, t.squash, k);
        s.depth = approach (s.depth, t.depth, k); s.boom = approach (s.boom, t.boom, k); s.sharp = t.sharp;
        s.squeeze = approach (s.squeeze, t.squeeze, k); s.punch = approach (s.punch, t.punch, k);
        s.sub = approach (s.sub, t.sub, k); s.thump = approach (s.thump, t.thump, k);
        s.growl = approach (s.growl, t.growl, k); s.clank = approach (s.clank, t.clank, k);
        s.duck = approach (s.duck, t.duck, k); s.duckLen = approach (s.duckLen, t.duckLen, k);
        s.harmonics = approach (s.harmonics, t.harmonics, k); s.heat = approach (s.heat, t.heat, k);
        s.mix = approach (s.mix, t.mix, k); s.outputDb = approach (s.outputDb, t.outputDb, k);
        // switches fade rather than click
        const bool on[kStages] = { t.subOn, t.noiseOn, t.splitOn, t.resOn, t.levelOn, t.sculptOn, t.kickOn, t.polishOn };
        auto toggle = [&] (float& f, bool v)
        {
            f = first ? (v ? 1.0f : 0.0f) : approach (f, v ? 1.0f : 0.0f, 0.2f);
            if (std::abs (f - (v ? 1.0f : 0.0f)) < 1e-3f) f = v ? 1.0f : 0.0f;
        };
        for (int i = 0; i < kStages; ++i) toggle (fade[i], on[i]);
        toggle (deltaFade, t.delta); toggle (monoFade, t.monoLows && t.splitOn);
        s.delta = t.delta; s.monoLows = t.monoLows;
        first = false;

        for (int c = 0; c < 2; ++c)
        {
            subHp[c][0].highpass (sr, s.subCut, 0.5412); subHp[c][1].highpass (sr, s.subCut, 1.3066);   // 4th-order Butterworth
            for (auto& b : xLp[c]) b.lowpass (sr, s.splitHz, 0.7071);     // Linkwitz-Riley 4: two Butterworths each way
            for (auto& b : xHp[c]) b.highpass (sr, s.splitHz, 0.7071);
            gritLp[c].lowpass (sr, 5500, 0.7071);
            const float sc = fade[5];
            subF[c].lowShelf (sr, 45, s.sub * sc);
            thumpF[c].peak (sr, 100, 1.0, s.thump * sc);
            growlF[c].peak (sr, 700, 0.9, s.growl * sc);
            clankF[c].peak (sr, 2500, 1.0, s.clank * sc);
            kickLp[c].lowShelf (sr, 140, shelfDb);
            hLp[c][0].lowpass (sr, 110, 0.7071); hLp[c][1].lowpass (sr, 110, 0.7071);
            hBp[c][0].highpass (sr, 160, 0.7071); hBp[c][1].highpass (sr, 160, 0.7071); hBp[c][2].lowpass (sr, 1500, 0.7071);
        }
        noiseSc.highpass (sr, 2500, 0.7071); noiseLow.lowpass (sr, 200, 0.7071);
        lvHp.highpass (sr, 50, 0.5);
        scLp[0].lowpass (sr, 150, 0.7071); scLp[1].lowpass (sr, 150, 0.7071);
    }

    void processChunk (float* d[2], int numCh, int n, const float* sc[2])
    {
        const float inG = dbToGain (smoothed.inputDb), outG = dbToGain (smoothed.outputDb);
        const float fsr = (float) sr;
        auto coef = [fsr] (float sec) { return std::exp (-1.0f / (sec * fsr)); };
        const float aNA = coef (0.001f), aNR = coef (0.04f);
        const float aSqA = coef (0.004f), aSqR = coef (0.12f), aLong = coef (2.0f);
        const float aPkA = coef (0.002f + 0.03f * smoothed.punch), aPkR = coef (0.15f);
        const float aPlay = coef (0.3f), aPlayLong = coef (4.0f);
        const float aScA = coef (0.0003f), aScR = coef (std::max (0.02f, smoothed.duckLen * 0.001f)), aScPk = coef (3.0f);
        const float aHA = coef (0.005f), aHR = coef (0.08f);
        float peakIn = 0, peakOut = 0, maxNoise = 0, maxSq = 0, maxLvl = 0, maxKick = 0;

        const float noiseAmt = smoothed.noise * fade[1];
        const float sqAmt = smoothed.squash * fade[2], grit = smoothed.grit;
        const float gritDrive = 1.0f + 60.0f * grit * grit;
        const float pkAmt = smoothed.squeeze * fade[4];
        const float duckAmt = smoothed.duck * fade[6];
        const float harm = smoothed.harmonics * fade[7], heat = smoothed.heat * fade[7];
        const float drive = 1.0f + 5.0f * heat, bias = 0.12f * heat;
        const float tb = std::tanh (bias);
        const bool haveSc = sc[0] != nullptr;

        for (int i = 0; i < n; ++i)
        {
            float x[2], raw[2];
            for (int c = 0; c < 2; ++c) raw[c] = c < numCh ? d[c][i] : d[0][i];
            analyseSample (raw[0], raw[1], numCh > 1);
            for (int c = 0; c < 2; ++c) { x[c] = raw[c] * inG; peakIn = std::max (peakIn, std::abs (x[c])); }

            // CLEANUP: SUB CUT
            for (int c = 0; c < 2; ++c)
            {
                if (fade[0] > 0) { const float v = subHp[c][1].process (subHp[c][0].process (x[c])); x[c] += (v - x[c]) * fade[0]; }
                else { subHp[c][0].reset(); subHp[c][1].reset(); }
            }

            // CLEANUP: NOISE, the detector. A finger squeak or fret clank is a burst where the top (above 2.5 kHz)
            // jumps far above the bass's own top/body balance while the lows stay put. A new note's attack is just as
            // bright, but the lows come up with it, within 30 ms. The STFT's delay lets the detector wait and see
            // before it decides, so plucks keep their attack; the cut itself happens after RESONANCE (below).
            {
                const float m = 0.5f * (x[0] + x[1]);
                const float b = noiseSc.process (m), l = noiseLow.process (m);
                sfHf += (double) b * b; sfFull += (double) m * m; sfLow += (double) l * l;
                if (++sfN >= subLen) { endNoiseSubframe(); sfHf = sfFull = sfLow = 0; sfN = 0; }
                ++inCount;
            }

            // SPLIT: the lows stay clean (and mono, with MONO LOWS); SQUASH and GRIT work on the top only
            {
                float lo[2], hi[2];
                for (int c = 0; c < 2; ++c)
                {
                    lo[c] = xLp[c][1].process (xLp[c][0].process (x[c]));
                    hi[c] = xHp[c][1].process (xHp[c][0].process (x[c]));
                }
                if (monoFade > 0) { const float m = 0.5f * (lo[0] + lo[1]); for (auto& v : lo) v += (m - v) * monoFade; }
                // SQUASH: RMS compressor on the top over its own 2 s level, automatic make-up
                const float lv = 0.5f * (hi[0] * hi[0] + hi[1] * hi[1]);
                sqEnv = lv > sqEnv ? aSqA * sqEnv + (1 - aSqA) * lv : aSqR * sqEnv + (1 - aSqR) * lv;
                const bool playing = sqEnv > 1e-10f && sqEnv > sqLong * 0.01f;
                if (playing) sqLong = aLong * sqLong + (1 - aLong) * std::max (lv, 1e-12f);
                float gr = 0;
                if (sqAmt > 0 && sqEnv > 1e-10f)
                {
                    const float thrDb = powToDb (sqLong) + 4.0f - 10.0f * smoothed.squash, ratio = 2.0f + 8.0f * smoothed.squash;
                    const float over = powToDb (sqEnv) - thrDb, knee = 6.0f;
                    if (over > knee * 0.5f) gr = over * (1 - 1 / ratio);
                    else if (over > -knee * 0.5f) { const float t = over + knee * 0.5f; gr = (1 - 1 / ratio) * t * t / (2 * knee); }
                    gr *= std::min (1.0f, fade[2] * 4.0f);
                }
                sqGr = gr; maxSq = std::max (maxSq, gr);
                const float g0 = dbToGain (-gr);
                if (playing) { sqInLong = aLong * sqInLong + (1 - aLong) * lv; sqOutLong = aLong * sqOutLong + (1 - aLong) * lv * g0 * g0; }
                sqMakeup = std::clamp (powToDb (sqInLong + 1e-14) - powToDb (sqOutLong + 1e-14), 0.0f, 12.0f);
                const float sg = g0 * dbToGain (sqMakeup * std::min (1.0f, sqAmt * 4.0f));
                float lvOut = 0;
                for (int c = 0; c < 2; ++c)
                {
                    hi[c] *= sg;
                    // GRIT: drive the top into a soft clipper, take the fizz off, keep the level (make-up)
                    if (grit > 0.001f)
                    {
                        const float sat = gritLp[c].process (std::tanh (gritDrive * hi[c]) / std::sqrt (gritDrive));
                        hi[c] += (sat * dbToGain (gMakeup) - hi[c]) * std::min (1.0f, grit * 5.0f);
                    }
                    else gritLp[c].reset();
                    lvOut += 0.5f * hi[c] * hi[c];
                }
                if (grit > 0.001f && playing)
                {
                    const float lin = lv * sg * sg;
                    gInLong = aLong * gInLong + (1 - aLong) * lin; gOutLong = aLong * gOutLong + (1 - aLong) * lvOut * dbToGain (-2.0f * gMakeup);
                    gMakeup = std::clamp (powToDb (gInLong + 1e-14) - powToDb (gOutLong + 1e-14), -6.0f, 24.0f);
                }
                for (int c = 0; c < 2; ++c) x[c] += (lo[c] + hi[c] - x[c]) * fade[2];
            }

            // STFT (RESONANCE): read the delayed output, write the input
            float tamed[2], dry[2], pre[2];
            for (int c = 0; c < 2; ++c)
            {
                tamed[c] = outAcc[c][(size_t) pos]; outAcc[c][(size_t) pos] = 0.0f;
                dry[c] = dryDelay[c][(size_t) pos]; dryDelay[c][(size_t) pos] = raw[c] * inG;
                pre[c] = preDelay[c][(size_t) pos]; preDelay[c][(size_t) pos] = x[c];
                inFifo[c][(size_t) pos] = x[c];
            }
            anaFifo[(size_t) pos] = 0.5f * (raw[0] + raw[1]);
            pos = (pos + 1) % N;
            if (++hopCount >= hop) { hopCount = 0; processFrame(); }

            // CLEANUP: NOISE, the cut: a smooth high shelf dips the top only over the bursts the detector flagged
            float y[2] = { tamed[0], tamed[1] };
            float nrem[2] = { 0, 0 };
            {
                const long long at = inCount - N;   // the input sample this output sample came from
                const float tgt = at >= 0 && noiseAmt > 0 ? noiseDecision[(size_t) ((at / subLen) % (long long) noiseDecision.size())] * std::min (1.0f, noiseAmt * 4.0f) : 0.0f;
                nGr = tgt > nGr ? nGr + (tgt - nGr) * (1.0f - aNA) : nGr + (tgt - nGr) * (1.0f - aNR);
                if (nGr < 0.05f) nGr = 0;
                maxNoise = std::max (maxNoise, nGr);
                if (((i & 7) == 0 && std::abs (nGr - nShelfDb) > 0.1f) || (nGr <= 0.0f && nShelfDb > 0.0f))
                {
                    nShelfDb = nGr;
                    for (int c = 0; c < 2; ++c) noiseShelf[c].highShelf (sr, 2000, -nGr);
                }
                if (nShelfDb > 0 || noiseAmt > 0)
                    for (int c = 0; c < 2; ++c) { const float v = noiseShelf[c].process (y[c]); nrem[c] = y[c] - v; y[c] = v; }
            }
            // what NOISE + RESONANCE removed
            const float removed[2] = { nrem[0] + pre[0] - tamed[0], nrem[1] + pre[1] - tamed[1] };

            // LEVELER: an RMS compressor over the playing level (the detector ignores the deep sub, so it doesn't
            // pump on the lowest notes), with automatic make-up; held still between notes so noise isn't pulled up
            {
                const float m = lvHp.process (0.5f * (y[0] + y[1]));
                const float lvl = m * m, full = 0.5f * (y[0] * y[0] + y[1] * y[1]);
                pkEnv = lvl > pkEnv ? aPkA * pkEnv + (1 - aPkA) * lvl : aPkR * pkEnv + (1 - aPkR) * lvl;
                playEnv = aPlay * playEnv + (1 - aPlay) * lvl;
                const bool playing = playEnv > 1e-8f && playEnv > playLong * 0.03f;
                if (playing) { pkLong = aLong * pkLong + (1 - aLong) * std::max (lvl, 1e-10f); playLong = aPlayLong * playLong + (1 - aPlayLong) * playEnv; }
                float grDb = 0;
                if (pkAmt > 0 && pkEnv > 1e-9f)
                {
                    const float thrDb = powToDb (pkLong) + 5.0f - 8.0f * smoothed.squeeze;
                    const float ratio = 2.0f + 6.0f * smoothed.squeeze, knee = 6.0f, over = powToDb (pkEnv) - thrDb;
                    if (over > knee * 0.5f) grDb = over * (1 - 1 / ratio);
                    else if (over > -knee * 0.5f) { const float t = over + knee * 0.5f; grDb = (1 - 1 / ratio) * t * t / (2 * knee); }
                    grDb *= std::min (1.0f, fade[4] * 4.0f);
                }
                maxLvl = std::max (maxLvl, grDb);
                const float g0 = dbToGain (-grDb);
                if (playing) { lvlInLong = aLong * lvlInLong + (1 - aLong) * full; lvlOutLong = aLong * lvlOutLong + (1 - aLong) * full * g0 * g0; }
                pkMakeup = std::clamp (powToDb (lvlInLong + 1e-14) - powToDb (lvlOutLong + 1e-14), 0.0f, 12.0f);
                const float gain = g0 * dbToGain (pkMakeup * std::min (1.0f, fade[4] * 4.0f));
                y[0] *= gain; y[1] *= gain;
            }

            // SCULPT
            for (int c = 0; c < 2; ++c) y[c] = clankF[c].process (growlF[c].process (thumpF[c].process (subF[c].process (y[c]))));

            // KICK SPACE: the kick on the sidechain, delayed to line up with the (delayed) bass, ducks the bass's lows
            {
                float s = 0;
                if (haveSc) s = 0.5f * (sc[0][i] + sc[1][i]);
                s = scLp[1].process (scLp[0].process (s));
                const float sd = scRing[(size_t) ((scPos + look) % N)];   // written N - look samples ago
                scRing[(size_t) scPos] = s; scPos = (scPos + 1) % N;
                const float a = std::abs (sd);
                scEnv = a > scEnv ? aScA * scEnv + (1 - aScA) * a : aScR * scEnv + (1 - aScR) * a;
                scPeak = std::max (scEnv, aScPk * scPeak);
                scQuiet = std::abs (s) > 1e-4f ? 0 : std::min (scQuiet + 1, 1 << 30);
                float tgt = 0;
                if (duckAmt > 0 && scEnv > 1e-5f)
                {
                    const float kick = std::clamp ((gainToDb (scEnv) - (gainToDb (scPeak) - 24.0f)) / 18.0f, 0.0f, 1.0f);
                    tgt = 14.0f * smoothed.duck * kick * std::min (1.0f, fade[6] * 4.0f);
                }
                duckGr = tgt > duckGr ? duckGr + (tgt - duckGr) * 0.3f : tgt;   // the release lives in scEnv
                maxKick = std::max (maxKick, duckGr);
                // a low shelf (exactly flat at 0 dB) whose gain follows the duck, updated every 16 samples
                if (--kickCoefCount <= 0 || (duckGr > 0.01f) != (shelfDb < -0.01f))
                {
                    kickCoefCount = 16;
                    if (std::abs (-duckGr - shelfDb) > 0.02f || (duckGr <= 0.01f && shelfDb != 0.0f))
                    {
                        shelfDb = duckGr > 0.01f ? -duckGr : 0.0f;
                        for (int c = 0; c < 2; ++c) kickLp[c].lowShelf (sr, 140, shelfDb);
                    }
                }
                if (shelfDb != 0.0f) for (int c = 0; c < 2; ++c) y[c] = kickLp[c].process (y[c]);
                else for (int c = 0; c < 2; ++c) kickLp[c].process (y[c]);
            }

            // POLISH: HARMONICS (upper harmonics of the lows, so small speakers show the low notes) + HEAT
            {
                float lo[2];
                for (int c = 0; c < 2; ++c) lo[c] = hLp[c][1].process (hLp[c][0].process (y[c]));
                const float a = 0.5f * (std::abs (lo[0]) + std::abs (lo[1]));
                hEnv = a > hEnv ? aHA * hEnv + (1 - aHA) * a : aHR * hEnv + (1 - aHR) * a;
                for (int c = 0; c < 2; ++c)
                {
                    const float u = lo[c] / (hEnv + 1e-6f);
                    const float nl = (0.6f * std::tanh (2.5f * u) + 0.4f * std::abs (u)) * hEnv;   // odd + even harmonics, scaled back
                    const float h = hBp[c][2].process (hBp[c][1].process (hBp[c][0].process (nl)));
                    if (harm > 0) y[c] += h * harm * 12.0f;
                }
                if (heat > 0)
                    for (int c = 0; c < 2; ++c)
                    {
                        float s = (std::tanh (drive * y[c] + bias) - tb) / drive;
                        const float dc = s - dcX[c] + 0.9995f * dcY[c]; dcX[c] = s; dcY[c] = dc;   // DC blocker for the bias
                        y[c] += (dc - y[c]) * std::min (1.0f, heat * 6.0f);
                    }
            }

            for (int c = 0; c < 2; ++c)
            {
                const float wet = y[c] * (1 - deltaFade) + removed[c] * deltaFade;
                const float mixAmt = deltaFade > 0 ? std::max (smoothed.mix, deltaFade) : smoothed.mix;
                float out = (wet * mixAmt + dry[c] * (1 - mixAmt)) * outG;
                if (! std::isfinite (out)) out = 0;
                peakOut = std::max (peakOut, std::abs (out));
                if (c < numCh) d[c][i] = out;
            }
        }
        grNoise.store (maxNoise, std::memory_order_relaxed);
        grSquash.store (maxSq, std::memory_order_relaxed);
        grLevel.store (maxLvl, std::memory_order_relaxed);
        grKick.store (maxKick, std::memory_order_relaxed);
        kickHeard.store (haveSc && scQuiet < (int) (2.0 * sr), std::memory_order_relaxed);
        inLevel.store (std::max (inLevel.load (std::memory_order_relaxed), peakIn), std::memory_order_relaxed);
        outLevel.store (std::max (outLevel.load (std::memory_order_relaxed), peakOut), std::memory_order_relaxed);
    }

    //==========================================================================
    // NOISE: one 5 ms subframe of the detector is done. Subframe j is judged 6 subframes (30 ms) later, when it's
    // known whether the lows came up after it (a note) or not (string noise).
    void endNoiseSubframe()
    {
        const int H = (int) sfHfDb.size();
        const int cur = (int) (sfCount % H);
        sfHfDb[(size_t) cur] = powToDb (sfHf / sfN); sfFullDb[(size_t) cur] = powToDb (sfFull / sfN); sfLowP[(size_t) cur] = (float) (sfLow / sfN);
        ++sfCount;
        const long long j = sfCount - 1 - 6;
        if (j < 14) return;
        auto at = [H] (long long q) { return (size_t) (((q % H) + H) % H); };
        auto low3 = [&] (long long q) { return powToDb ((sfLowP[at (q)] + sfLowP[at (q - 1)] + sfLowP[at (q - 2)]) / 3.0 + 1e-20); };
        // a note starting anywhere from 40 ms before to 30 ms after: the lows rise 1.5 dB+ within 15 ms
        float rise = -100;
        for (long long q = j - 8; q <= j + 6; ++q) rise = std::max (rise, low3 (q) - low3 (q - 3));
        const float ratio = sfHfDb[at (j)] - sfFullDb[at (j)];
        const bool sound = sfFullDb[at (j)] > -80.0f;
        const float thr = 16.0f - 8.0f * smoothed.noise;
        float gr = 0;
        if (sound)
        {
            // the bass's usual top/body balance: learnt fast at first, then slowly, and spikes barely count
            ++nSeen;
            const float rate = nSeen < 100 ? 0.05f : (ratio < nLong + 6.0f ? 0.005f : 0.0005f);
            nLong += (ratio - nLong) * rate;
            const float excess = ratio - nLong - thr;
#ifdef LEVIATHAN_DEBUG_NOISE
            if (excess > 0) std::printf ("  t %.3f ratio %.1f long %.1f rise %.1f full %.1f\n", (double) j * subLen / sr, ratio, nLong, rise, sfFullDb[at (j)]);
#endif
            if (excess > 0 && rise < 1.5f) gr = std::min (18.0f * smoothed.noise, excess * (0.8f + 1.2f * smoothed.noise));
        }
        noiseDecision[(size_t) (j % (long long) noiseDecision.size())] = gr;
    }

    //==========================================================================
    void processFrame()
    {
        const int nb = N / 2 + 1;
        for (int c = 0; c < 2; ++c)
        {
            auto* s = spec[c].data();
            for (int j = 0; j < N; ++j) s[j] = { inFifo[c][(size_t) ((pos + j) % N)] * win[(size_t) j], 0.0f };
            fft.forward (s);
        }
        for (int k = 0; k < nb; ++k) pw[(size_t) k] = std::norm (spec[0][(size_t) k]) + std::norm (spec[1][(size_t) k]);

        // fine envelope: mean power over +-sharpness/2 octaves (removes the harmonic comb, keeps resonant bumps)
        if (std::abs (smoothed.sharp - lastSharp) > 1e-4f)
        {
            lastSharp = smoothed.sharp;
            const double oct = 1.0 / 3.0 * std::pow (0.25, (double) lastSharp);   // 1/3 oct (broad) .. 1/12 oct (surgical)
            // never narrower than +-100 Hz, so a bass's own harmonics are never mistaken for ringing peaks
            const int minHw = std::max (1, (int) std::ceil (100.0 / binHz (1)));
            for (int k = 0; k < nb; ++k)
            {
                fineHw[(size_t) k] = std::max (minHw, (int) std::lround ((double) k * (std::pow (2.0, oct * 0.5) - 1.0)));
                broadHw[(size_t) k] = std::max (fineHw[(size_t) k] * 3, std::max (3, (int) std::lround ((double) k * (std::pow (2.0, 0.75) - 1.0))));
            }
        }
        prefix[0] = 0; for (int k = 0; k < nb; ++k) prefix[(size_t) k + 1] = prefix[(size_t) k] + pw[(size_t) k];
        float frameMax = -200;
        for (int k = 0; k < nb; ++k)
        {
            const int a = std::max (0, k - fineHw[(size_t) k]), b = std::min (nb - 1, k + fineHw[(size_t) k]);
            fineDb[(size_t) k] = powToDb ((prefix[(size_t) b + 1] - prefix[(size_t) a]) / (double) (b - a + 1) + 1e-20);
            frameMax = std::max (frameMax, fineDb[(size_t) k]);
        }
        prefix[0] = 0; for (int k = 0; k < nb; ++k) prefix[(size_t) k + 1] = prefix[(size_t) k] + fineDb[(size_t) k];
        for (int k = 0; k < nb; ++k)
        {
            const int a = std::max (0, k - broadHw[(size_t) k]), b = std::min (nb - 1, k + broadHw[(size_t) k]);
            broadDb[(size_t) k] = (float) ((prefix[(size_t) b + 1] - prefix[(size_t) a]) / (double) (b - a + 1));
        }
        const bool sound = frameMax > -100.0f;

        // BOOM: a room or cab mode makes every note that lands on it boom. It shows as a bump that stays put in the
        // long-term low end (a few seconds of playing), against the level an octave either side. While a note
        // sounds there (the bin is at or above its usual level), that bump is pulled back.
        float lowMax = -200;
        for (int k = kb0; k <= kb1; ++k)
        {
            boomCur[(size_t) k] = powToDb (0.25 * pw[(size_t) k - 1] + 0.5 * pw[(size_t) k] + 0.25 * pw[(size_t) k + 1] + 1e-20);
            lowMax = std::max (lowMax, boomCur[(size_t) k]);
        }
        if (sound && lowMax > frameMax - 40.0f)
        {
            ++boomFrames;
            const double kk = std::max (1.0 / (4.0 * (double) sr / hop), 1.0 / (double) boomFrames);
            for (int k = kb0; k <= kb1; ++k) ltAvg[(size_t) k] += (std::pow (10.0, boomCur[(size_t) k] * 0.1) - ltAvg[(size_t) k]) * kk;
        }
        const float boomAmt = smoothed.boom * fade[3];
        float standing = 0, standingHz = 0;
        std::array<float, 64> boomTgt {};
        if (boomFrames > 50)
            for (int k = std::max (kb0, 2); k <= kb1 && k - kb0 < 64; ++k)
            {
                double sum = 0; int cnt = 0;
                for (int j = std::max (kb0, k / 2); j <= std::min (kb1, k * 2); ++j)
                    if (std::abs (j - k) > 1) { sum += powToDb (ltAvg[(size_t) j] + 1e-20); ++cnt; }
                if (cnt == 0) continue;
                const float lt = powToDb (ltAvg[(size_t) k] + 1e-20);
                const float bump = lt - (float) (sum / cnt);
                if (bump > standing) { standing = bump; standingHz = binHz (k); }
                const float present = std::clamp ((boomCur[(size_t) k] - lt + 6.0f) / 6.0f, 0.0f, 1.0f);
                const float over = bump - (3.5f - 2.0f * smoothed.boom);
                if (sound && over > 0)
                    boomTgt[(size_t) (k - kb0)] = -std::min (3.0f + 9.0f * smoothed.boom, over * (0.8f + 1.0f * smoothed.boom)) * present * std::min (1.0f, boomAmt * 3.0f);
            }
#ifdef LEVIATHAN_DEBUG_BOOM
        if (activeSpecFrames % 400 == 0) { for (int k = kb0; k <= kb1; ++k) std::printf (" %.0f:%.1f", binHz (k), powToDb (ltAvg[(size_t) k] + 1e-20)); std::printf ("\n"); }
#endif

        // gain per bin: cut the excess of the fine envelope over the broad one, only where it flares, plus BOOM
        const float depth = smoothed.depth * fade[3];
        const float thr = 6.0f - 3.0f * depth;
        const float maxCut = 3.0f + 12.0f * depth;
        const float frameRate = (float) sr / (float) hop;
        const float aAtt = std::exp (-1.0f / (0.006f * frameRate)), aRel = std::exp (-1.0f / (0.12f * frameRate));
        double resSum = 0, resW = 0, grSum = 0, grW = 0;
        for (int k = 1; k < nb; ++k)
        {
            const float excess = fineDb[(size_t) k] - broadDb[(size_t) k];
            const float audible = std::clamp ((fineDb[(size_t) k] - (frameMax - 60.0f)) / 12.0f, 0.0f, 1.0f);
            const float w = focus[(size_t) k] * audible;
            const float over = std::max (0.0f, excess - thr);
            resSum += over * w; resW += w;
            float tgt = -std::min (maxCut, over * (0.4f + 0.8f * depth)) * w * std::min (1.0f, depth * 2.5f);
            if (k >= kb0 && k <= kb1 && k - kb0 < 64) tgt += boomTgt[(size_t) (k - kb0)];
            float& g = gainDb[(size_t) k];
            g = tgt < g ? aAtt * g + (1 - aAtt) * tgt : aRel * g + (1 - aRel) * tgt;
            const float pp = pw[(size_t) k];
            grSum += (double) -g * pp; grW += pp;
        }
        gainDb[0] = 0;
        if (oracleActive && resW > 0) resAcc += (resSum / resW - resAcc) * 0.01;
        if (oracleActive) { oracle.boomDb.store (standing, std::memory_order_relaxed); oracle.boomHz.store (standingHz, std::memory_order_relaxed); }

        for (int c = 0; c < 2; ++c)
        {
            auto* s = spec[c].data();
            for (int k = 0; k < nb; ++k)
            {
                const float g = dbToGain (gainDb[(size_t) k]);
                s[k] *= g;
                if (k > 0 && k < N / 2) s[N - k] = std::conj (s[k]);
            }
            fft.inverse (s);
            const float scale = 1.0f / ((float) N * 2.0f);   // sqrt-hann x sqrt-hann = hann, which sums to 2 at 75% overlap
            for (int j = 0; j < N; ++j) outAcc[c][(size_t) ((pos + j) % N)] += s[j].real() * win[(size_t) j] * scale;
        }
        grRes.store (grW > 0 ? (float) (grSum / grW) : 0.0f, std::memory_order_relaxed);

        // THE DEPTHS display: smoothed input / output spectra and the cut curve
        const float aDisp = 0.7f;
        const float norm = 10.0f * std::log10 ((float) N * (float) N * 0.375f / 4.0f) - 18.0f;   // roughly dBFS per 1/6 octave
        for (int p = 0; p < kDisplayPoints; ++p)
        {
            const int k = dispBin[(size_t) p];
            const int hw = std::max (1, (int) std::lround ((double) k * 0.06));   // ~1/6 octave
            const int a = std::max (1, k - hw), b = std::min (nb - 1, k + hw);
            double s = 0, so = 0;
            for (int j = a; j <= b; ++j) { s += pw[(size_t) j]; so += pw[(size_t) j] * dbToGain (2.0f * gainDb[(size_t) j]); }
            const float inDb = powToDb (s / (b - a + 1) + 1e-20) - norm, outDb = powToDb (so / (b - a + 1) + 1e-20) - norm;
            smIn[(size_t) k] = aDisp * smIn[(size_t) k] + (1 - aDisp) * inDb;
            smOut[(size_t) k] = aDisp * smOut[(size_t) k] + (1 - aDisp) * outDb;
            dispIn[(size_t) p].store (smIn[(size_t) k], std::memory_order_relaxed);
            dispOut[(size_t) p].store (smOut[(size_t) k], std::memory_order_relaxed);
            dispCut[(size_t) p].store (gainDb[(size_t) k], std::memory_order_relaxed);
        }

        analyseSpectrum();
    }

    //==========================================================================
    // ORACLE: spectral side (raw mono input)
    void analyseSpectrum()
    {
        if (! oracleActive) return;
        const int nb = N / 2 + 1;
        auto* s = anaSpec.data();
        for (int j = 0; j < N; ++j) s[j] = { anaFifo[(size_t) ((pos + j) % N)] * hann[(size_t) j], 0.0f };
        fft.forward (s);
        ++activeSpecFrames;
        const double k = std::max (0.004, 1.0 / (double) activeSpecFrames);   // running mean, then ~6 s memory
        for (int b = 0; b < OracleFeatures::kBands; ++b)
        {
            const int a = std::max (1, (int) (bandLo (b) / sr * N)), e = std::min (nb - 1, std::max (a + 1, (int) (bandHi (b) / sr * N)));
            double sum = 0; for (int j = a; j < e; ++j) sum += std::norm (s[j]);
            bandPow[(size_t) b] += (sum - bandPow[(size_t) b]) * k;
            oracle.bandDb[(size_t) b].store (powToDb (bandPow[(size_t) b] + 1e-20) - 10.0f * std::log10 ((float) N * (float) N), std::memory_order_relaxed);
        }
        // spectral flatness 400 Hz-3 kHz (distortion fills the gaps between a bass's harmonics). Each bin is measured
        // against the mean of its own 1/3 octave, so the tone's overall tilt doesn't count.
        {
            const int a = (int) (400.0 / sr * N), e = (int) (3000.0 / sr * N);
            double lg = 0, tot = 0; int cnt = 0;
            for (int j = a; j < e; ++j)
            {
                const int j0 = std::max (1, (int) (j / 1.12)), j1 = std::min (nb - 1, (int) (j * 1.12) + 1);
                double local = 0; for (int q = j0; q <= j1; ++q) local += std::norm (s[q]);
                local = local / (j1 - j0 + 1) + 1e-20;
                lg += std::log ((std::norm (s[j]) + 1e-20) / local); tot += local; ++cnt;
            }
            if (cnt > 0 && tot > 1e-16)
            {
                flatAcc += (std::exp (lg / cnt) - flatAcc) * k;
                oracle.flatness.store ((float) flatAcc, std::memory_order_relaxed);
            }
        }
        // comb-filter dips (a DI and an amp blended slightly out of time): deep notches that stay put in the
        // long-term spectrum while the notes move around them
        {
            const double kl = std::max (0.002, 1.0 / (double) activeSpecFrames);
            for (int j = 1; j < nb; ++j) ltSpec[(size_t) j] += (std::norm (s[j]) - ltSpec[(size_t) j]) * kl;
            if (activeSpecFrames % 24 == 0 && activeSpecFrames >= 200)
            {
                const int a = (int) (200.0 / sr * N), e = std::min (nb - 2, (int) (4000.0 / sr * N));
                for (int j = std::max (1, a / 2); j < std::min (nb - 1, e * 2); ++j)
                {
                    const int hw = std::max (1, (int) std::lround (j * 0.06));   // 1/6 octave wide
                    double sum = 0; int cnt = 0;
                    for (int q = std::max (1, j - hw); q <= std::min (nb - 1, j + hw); ++q) { sum += ltSpec[(size_t) q]; ++cnt; }
                    combS[(size_t) j] = powToDb (sum / cnt + 1e-30);
                }
                float deepest = 0; int dips = 0, lastDip = -1000;
                std::vector<float> dd ((size_t) nb, 0.0f);
                for (int j = a; j < e; ++j)
                {
                    const int hw = std::max (3, (int) std::lround (j * 0.41));   // +-1/2 octave
                    double sum = 0; int cnt = 0;
                    for (int q = std::max (std::max (1, a / 2), j - hw); q <= std::min (e * 2 - 1, j + hw); ++q) { sum += combS[(size_t) q]; ++cnt; }
                    dd[(size_t) j] = (float) (sum / std::max (1, cnt)) - combS[(size_t) j];
                }
                for (int j = a + 1; j < e - 1; ++j)
                {
                    const float v = dd[(size_t) j];
                    if (v < 6.0f || v < dd[(size_t) j - 1] || v < dd[(size_t) j + 1]) continue;
                    deepest = std::max (deepest, v);
                    if (v >= 8.0f && j > lastDip * 1.25) { ++dips; lastDip = j; }
                }
                oracle.combDepth.store (deepest, std::memory_order_relaxed);
                oracle.combDips.store (dips, std::memory_order_relaxed);
            }
        }
        oracle.resonance.store ((float) resAcc, std::memory_order_relaxed);
    }

    //==========================================================================
    // ORACLE: time side, 10 ms frames of the raw input
    void analyseSample (float l, float r, bool isStereo)
    {
        const float m = 0.5f * (l + r);
        fAcc.mid += (double) m * m;
        const float bm = oBpLp.process (oBpHp.process (m));   // 60 Hz-1.5 kHz: crest without rumble or fizz
        fAcc.peak = std::max (fAcc.peak, std::abs (bm)); fAcc.bp += (double) bm * bm;
        // saturation: a clipped bass spends far more of its time near its peaks (flat tops), judged on 40 ms windows
        plWin[(size_t) plN++] = bm;
        if (plN >= (int) plWin.size())
        {
            float pk = 0; for (auto v : plWin) pk = std::max (pk, std::abs (v));
            if (oracleActive && pk > 1e-4f)
            {
                int c = 0; for (auto v : plWin) if (std::abs (v) > 0.7f * pk) ++c;
                ++plCount;
                plAcc += ((double) c / (double) plWin.size() - plAcc) * std::max (0.01, 1.0 / (double) plCount);
                oracle.plateau.store ((float) plAcc, std::memory_order_relaxed);
            }
            plN = 0;
        }
        const float ll = oLowLp[0].process (l), lr = oLowLp[1].process (r);
        fAcc.lowMid += 0.25 * (double) (ll + lr) * (ll + lr); fAcc.lowSide += 0.25 * (double) (ll - lr) * (ll - lr);
        fAcc.lowLR += (double) ll * lr; fAcc.lowLL += (double) ll * ll; fAcc.lowRR += (double) lr * lr;
        const float h = oHi[1].process (oHi[0].process (m)); fAcc.hi += (double) h * h;
        const float f = oHf[1].process (oHf[0].process (m)); fAcc.hf += (double) f * f;
        if (isStereo && std::abs (l - r) > 1e-6f) stereoSeen = true;
        const bool hot = std::abs (l) >= 0.998f || std::abs (r) >= 0.998f;
        clipRun = hot ? clipRun + 1 : 0;
        if (clipRun == 3) oracle.clips.fetch_add (1, std::memory_order_relaxed);
        if (++fN >= frameLen) { endFrame(); fAcc = {}; fN = 0; }
    }

    void endFrame()
    {
        auto& o = oracle;
        const double ms = fAcc.mid / fN;
        const float db = powToDb (ms);
        runPeakDb = std::max (db, runPeakDb - 0.06f);   // falls 6 dB per second
        const float hiDb = powToDb (fAcc.hi / fN), hfDb = powToDb (fAcc.hf / fN);
        const float lowDb = powToDb (fAcc.lowMid / fN);
        // the lows are judged over 30 ms (a 10 ms frame is shorter than one cycle of a low E)
        float hiMin = 1e9f; double lowSum = 0;
        for (auto v : hiHist) hiMin = std::min (hiMin, v);
        for (auto v : lowHist) lowSum += std::pow (10.0, v * 0.1);
        const float lowBefore = powToDb (lowSum / 3.0);
        hiHist[(size_t) histPos] = hiDb; lowHist[(size_t) histPos] = lowDb; histPos = (histPos + 1) % (int) hiHist.size();

        oracleActive = db > -60.0f && db > runPeakDb - 26.0f;
        const float playDb = powToDb (levelPowAcc + 1e-20);
        ++sinceOnset;
        if (squeakHold > 0) --squeakHold;
        if (oracleActive)
        {
            ++activeFrames;
            const double k = std::max (0.0025, 1.0 / (double) activeFrames);
            levelPowAcc += (ms - levelPowAcc) * k;
            crestAcc += ((gainToDb (fAcc.peak) - powToDb (fAcc.bp / fN)) - crestAcc) * k;
            lowMidAcc += (fAcc.lowMid / fN - lowMidAcc) * k; lowSideAcc += (fAcc.lowSide / fN - lowSideAcc) * k;
            lowLR += (fAcc.lowLR - lowLR) * k; lowLL += (fAcc.lowLL - lowLL) * k; lowRR += (fAcc.lowRR - lowRR) * k;
            o.activeSeconds.store ((float) activeFrames * 0.01f, std::memory_order_relaxed);
            o.levelDb.store (powToDb (levelPowAcc), std::memory_order_relaxed);
            o.crestDb.store ((float) crestAcc, std::memory_order_relaxed);
            o.stereo.store (stereoSeen, std::memory_order_relaxed);
            o.lowSideDb.store (powToDb (lowSideAcc + 1e-20) - powToDb (lowMidAcc + 1e-20), std::memory_order_relaxed);
            o.lowCorr.store ((float) (lowLR / std::sqrt (std::max (1e-30, lowLL * lowRR))), std::memory_order_relaxed);

            // a jump in the top end: a new note (the lows come up with it, now or in the next frame) or string noise
            // (a squeak or clank: the lows don't move, and the burst sits high, above 2.5 kHz, where a pluck's attack
            // has most of its energy lower down)
            if (jumpWait > 0)
            {
                const float body = powToDb (0.5 * (std::pow (10.0, lowDb * 0.1) + std::pow (10.0, jumpLow * 0.1))) - jumpLowMin;
                if (body >= 1.5f && db > playDb - 24.0f)
                {
                    noteWatch = 0; noteMax = std::max (db, jumpDb); sinceOnset = 0;
                    punchWatch = 0; punchAttack = noteMax; punchSus = 0;
                }
                else if (jumpTilt > -2.0f && squeakHold == 0) { o.squeaks.fetch_add (1, std::memory_order_relaxed); squeakHold = 12; }
                jumpWait = 0;
            }
            else if (hiDb > hiMin + 9.0f && hiDb > -90.0f && sinceOnset > 6)
            {
                jumpWait = 1; jumpLow = lowDb; jumpLowMin = lowBefore; jumpTilt = hfDb - hiDb; jumpDb = db;
            }
            // punch: each note's attack vs where it settles 100-150 ms later. Distortion squashes the attack flat.
            if (punchWatch >= 0 && sinceOnset > 0)
            {
                ++punchWatch;
                if (punchWatch <= 2) punchAttack = std::max (punchAttack, db);
                if (punchWatch >= 10) punchSus += ms;
                if (punchWatch == 14)
                {
                    const float pn = punchAttack - powToDb (punchSus / 5.0);
                    ++punchCount;
                    punchAcc += (pn - punchAcc) * std::max (0.05, 1.0 / (double) punchCount);
                    o.punchDb.store ((float) punchAcc, std::memory_order_relaxed);
                    punchWatch = -1;
                }
            }
            if (noteWatch >= 0)
            {
                noteMax = std::max (noteMax, db);
                if (++noteWatch >= 8)
                {
                    noteLevels[(size_t) (noteCount % (int) noteLevels.size())] = noteMax;
                    ++noteCount; noteWatch = -1;
                    const int nn = std::min (noteCount, (int) noteLevels.size());
                    o.notes.store (noteCount, std::memory_order_relaxed);
                    if (nn >= 4)
                    {
                        double mean = 0; for (int q = 0; q < nn; ++q) mean += noteLevels[(size_t) q];
                        mean /= nn;
                        double var = 0; for (int q = 0; q < nn; ++q) var += (noteLevels[(size_t) q] - mean) * (noteLevels[(size_t) q] - mean);
                        o.noteSpread.store ((float) std::sqrt (var / nn), std::memory_order_relaxed);
                    }
                }
            }
        }
        else { noteWatch = -1; punchWatch = -1; }
    }

    //==========================================================================
    static constexpr int kStages = 8;   // sub, noise, split, resonance, leveler, sculpt, kick, polish
    double sr = 48000;
    int N = 2048, hop = 512, pos = 0, hopCount = 0, kb0 = 1, kb1 = 14;
    FFT fft;
    std::vector<float> win, hann;
    std::vector<float> inFifo[2], outAcc[2], preDelay[2], dryDelay[2], anaFifo, scRing;
    std::vector<std::complex<float>> spec[2], anaSpec;
    std::vector<float> pw, fineDb, broadDb, gainDb, focus, smIn, smOut, boomCur, combS;
    std::vector<double> prefix, ltSpec, ltAvg;
    long boomFrames = 0;
    std::vector<int> fineHw, broadHw;
    std::array<int, kDisplayPoints> dispBin {};
    float lastSharp = -1;

    Params target, smoothed;
    bool first = true;
    float fade[kStages] {}, deltaFade = 0, monoFade = 0;

    Biquad subHp[2][2], xLp[2][2], xHp[2][2], noiseShelf[2], gritLp[2], subF[2], thumpF[2], growlF[2], clankF[2], kickLp[2], hLp[2][2], hBp[2][3];
    Biquad noiseSc, noiseLow, lvHp, scLp[2];
    float nLong = -30.0f, nGr = 0, nShelfDb = 0;
    int nSeen = 0, subLen = 240, sfN = 0;
    long long inCount = 0, sfCount = 0;
    double sfHf = 0, sfFull = 0, sfLow = 0;
    std::array<float, 32> sfHfDb {}, sfFullDb {}, sfLowP {};   // the last 32 subframes (5 ms each)
    std::array<float, 64> noiseDecision {};                    // dB of cut per subframe, decided 30 ms late
    float sqEnv = 0, sqLong = 1e-6f, sqInLong = 1e-6f, sqOutLong = 1e-6f, sqMakeup = 0, sqGr = 0, gInLong = 1e-6f, gOutLong = 1e-6f, gMakeup = 0;
    float pkEnv = 0, pkLong = 1e-4f, pkMakeup = 0, lvlInLong = 1e-6f, lvlOutLong = 1e-6f, playEnv = 1e-4f, playLong = 1e-4f;
    float scEnv = 0, scPeak = 1e-4f, duckGr = 0, hEnv = 0, shelfDb = 0; int kickCoefCount = 0;
    int scPos = 0, look = 96, scQuiet = 1 << 30;
    float dcX[2] {}, dcY[2] {};

    // oracle state
    struct FrameAcc { double mid = 0, lowMid = 0, lowSide = 0, lowLR = 0, lowLL = 0, lowRR = 0, hi = 0, hf = 0, bp = 0; float peak = 0; } fAcc;
    int fN = 0, frameLen = 480, clipRun = 0;
    Biquad oLowLp[2], oHi[2], oHf[2], oBpHp, oBpLp;
    std::vector<float> plWin;
    int plN = 0; long plCount = 0; double plAcc = 0;
    bool oracleActive = false, stereoSeen = false;
    std::array<double, OracleFeatures::kBands> bandPow {};
    long activeFrames = 0, activeSpecFrames = 0;
    double levelPowAcc = 0, crestAcc = 0, flatAcc = 0, resAcc = 0, lowMidAcc = 0, lowSideAcc = 0, lowLR = 0, lowLL = 0, lowRR = 0;
    float runPeakDb = -120;
    std::array<float, 3> hiHist {}, lowHist {};
    int histPos = 0, jumpWait = 0, sinceOnset = 100, noteWatch = -1, punchWatch = -1, punchCount = 0, noteCount = 0, squeakHold = 0;
    double punchSus = 0, punchAcc = 0;
    float punchAttack = 0, noteMax = -140, jumpLow = 0, jumpLowMin = 0, jumpTilt = 0, jumpDb = 0;
    std::array<float, 32> noteLevels {};
};
} // namespace leviathan
