#pragma once
// ROBO DSP core v2.
//
//  * PitchTracker : YIN on a 2x-decimated signal, refined at full rate with normalised
//                   cross-correlation (sub-sample period, ~1 cent accuracy).
//  * Engine       : note targeting (scale mask, hysteresis, tolerance, speed), then
//                   pitch-synchronous overlap-add (PSOLA). Grains are one-period-wide,
//                   aligned by waveform correlation, so vowels/formants stay natural.
//                   Unvoiced sound (breaths, S, T, K) passes through untouched.
//
// Header-only, no JUCE dependency. Up to 2 channels share one analysis (stereo-linked).

#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <deque>
#include <vector>

namespace robo
{
constexpr double kPi = 3.14159265358979323846;

inline float hzToMidi (float hz, float refA = 440.0f) { return 69.0f + 12.0f * std::log2 (hz / refA); }
inline float midiToHz (float m, float refA = 440.0f) { return refA * std::exp2 ((m - 69.0f) / 12.0f); }

//==============================================================================
struct Scales
{
    static constexpr int count = 7;

    static const char* name (int i)
    {
        static const char* n[count] = { "Chromatic", "Major", "Minor", "Harmonic Minor",
                                        "Major Pentatonic", "Minor Pentatonic", "Blues" };
        return n[std::clamp (i, 0, count - 1)];
    }

    // relative to the root: bit i = i semitones above the root
    static unsigned relativeMask (int i)
    {
        auto m = [] (std::initializer_list<int> notes) { unsigned b = 0; for (int n : notes) b |= 1u << n; return b; };
        switch (i)
        {
            case 1:  return m ({ 0, 2, 4, 5, 7, 9, 11 });
            case 2:  return m ({ 0, 2, 3, 5, 7, 8, 10 });
            case 3:  return m ({ 0, 2, 3, 5, 7, 8, 11 });
            case 4:  return m ({ 0, 2, 4, 7, 9 });
            case 5:  return m ({ 0, 3, 5, 7, 10 });
            case 6:  return m ({ 0, 3, 5, 6, 7, 10 });
            default: return 0xFFFu;
        }
    }

    // absolute pitch classes (bit 0 = C) for a given key
    static unsigned absoluteMask (int key, int scale)
    {
        const unsigned r = relativeMask (scale);
        key = ((key % 12) + 12) % 12;
        return ((r << key) | (r >> (12 - key))) & 0xFFFu;
    }
};

// Nearest allowed MIDI note to m. mask bit i = pitch class i (C = 0) is allowed.
inline float snapToMask (float m, unsigned mask)
{
    if ((mask & 0xFFFu) == 0) return m;
    const int base = (int) std::floor (m + 0.5f);
    float best = (float) base, bestDist = 1e9f;
    for (int n = base - 7; n <= base + 7; ++n)
    {
        if (! (mask & (1u << (((n % 12) + 12) % 12)))) continue;
        const float d = std::fabs ((float) n - m);
        if (d < bestDist) { bestDist = d; best = (float) n; }
    }
    return best;
}

//==============================================================================
class PitchTracker
{
public:
    struct Result { bool voiced = false; float period = 0.0f; float confidence = 0.0f; };

    void prepare (float sampleRate, float minHz = 80.0f, float maxHz = 1000.0f)
    {
        sr = sampleRate;
        tauMax = (int) (sr / minHz);
        tauMin = std::max (4, (int) (sr / maxHz));
        W = tauMax;
        N = W + tauMax + 8;
        Nd = (N - 2) / 2;
        Wd = W / 2;
        tauMaxD = tauMax / 2;
        tauMinD = std::max (2, tauMin / 2);
        xd.assign ((size_t) Nd, 0.0f);
        cm.assign ((size_t) tauMaxD + 2, 1.0f);
    }

    int window() const { return N; }
    int windowWidth() const { return W; }

    // x: N samples, newest last.
    Result detect (const float* x)
    {
        Result res;

        double e = 0.0;
        for (int i = N - W; i < N; ++i) e += (double) x[i] * x[i];
        if (std::sqrt (e / W) < 0.0015) return res;

        for (int i = 0; i < Nd; ++i) xd[(size_t) i] = 0.25f * x[2 * i] + 0.5f * x[2 * i + 1] + 0.25f * x[2 * i + 2];

        // --- YIN on decimated signal -------------------------------------
        float run = 0.0f;
        int best = -1, gmin = -1;
        float gminVal = 1e9f;
        for (int tau = 1; tau <= tauMaxD; ++tau)
        {
            float d = 0.0f;
            for (int j = 0; j < Wd; ++j) { const float df = xd[(size_t) j] - xd[(size_t) (j + tau)]; d += df * df; }
            run += d;
            cm[(size_t) tau] = run > 0.0f ? d * (float) tau / run : 1.0f;
            if (tau >= tauMinD && cm[(size_t) tau] < gminVal) { gminVal = cm[(size_t) tau]; gmin = tau; }
            const int t = tau - 1;
            if (t > tauMinD && cm[(size_t) t] < 0.15f && cm[(size_t) tau] >= cm[(size_t) t] && cm[(size_t) t] <= cm[(size_t) t - 1])
            { best = t; break; }
        }
        if (best < 0) best = gmin;
        if (best < 2 || cm[(size_t) best] > 0.30f) return res;

        float tauD = (float) best;
        if (best < tauMaxD)
        {
            const float a = cm[(size_t) best - 1], b = cm[(size_t) best], c = cm[(size_t) best + 1];
            const float den = a - 2.0f * b + c;
            if (std::fabs (den) > 1e-9f) tauD += 0.5f * (a - c) / den;
        }

        // --- refine at full rate with normalised cross-correlation ---------
        const int t0 = (int) std::lround (2.0f * tauD);
        float r[7];
        int bi = -1;
        float bv = -2.0f;
        double ea = 0.0;
        for (int j = 0; j < W; ++j) ea += (double) x[j] * x[j];
        for (int k = -3; k <= 3; ++k)
        {
            const int t = t0 + k;
            r[k + 3] = -2.0f;
            if (t < tauMin || t + W > N) continue;
            double dot = 0.0, eb = 0.0;
            for (int j = 0; j < W; ++j) { dot += (double) x[j] * x[j + t]; eb += (double) x[j + t] * x[j + t]; }
            r[k + 3] = (float) (dot / std::sqrt (ea * eb + 1e-12));
            if (r[k + 3] > bv) { bv = r[k + 3]; bi = k + 3; }
        }
        if (bi < 0 || bv < 0.7f) return res;

        float period = (float) (t0 + bi - 3);
        if (bi > 0 && bi < 6)
        {
            const float a = r[bi - 1], b = r[bi], c = r[bi + 1];
            const float den = a - 2.0f * b + c;
            if (std::fabs (den) > 1e-9f) period += juce_clamp (0.5f * (a - c) / den, -1.0f, 1.0f);
        }

        res.voiced = true;
        res.period = period;
        res.confidence = bv;
        return res;
    }

private:
    static float juce_clamp (float v, float lo, float hi) { return v < lo ? lo : (v > hi ? hi : v); }

    float sr = 48000.0f;
    int tauMax = 600, tauMin = 48, W = 600, N = 1208, Nd = 603, Wd = 300, tauMaxD = 300, tauMinD = 24;
    std::vector<float> xd, cm;
};

//==============================================================================
class Engine
{
public:
    struct Params
    {
        unsigned mask = 0xFFF;         // allowed pitch classes (bit 0 = C)
        float speedMs = 25.0f;         // 0 = instant (hard tune), larger = gentler glide
        float toleranceCents = 0.0f;   // dead-zone around the target note that is left natural
        float amount = 1.0f;           // 0..1 how much correction is applied
        float mix = 1.0f;              // dry/wet
        float refHz = 440.0f;          // A4
    };

    void prepare (double sampleRate, int numChannels)
    {
        sr = (float) sampleRate;
        nch = std::clamp (numChannels, 1, 2);
        tracker.prepare (sr);
        hop = std::max (32, (int) (sr / 375.0f));
        Pmax = (int) (sr / 80.0f);
        lag = (int) std::ceil (2.5 * Pmax) + 64;
        Pu = std::max (64, (int) (sr * 0.010f));

        ringSize = 1;
        while (ringSize < 8 * Pmax + 4096) ringSize <<= 1;
        ringMask = ringSize - 1;
        for (int c = 0; c < 2; ++c) { in[(size_t) c].assign ((size_t) ringSize, 0.0f); acc[(size_t) c].assign ((size_t) ringSize, 0.0f); }
        mono.assign ((size_t) ringSize, 0.0f);
        ws.assign ((size_t) ringSize, 0.0f);
        scratch.assign ((size_t) tracker.window(), 0.0f);
        reset();
    }

    void reset()
    {
        for (int c = 0; c < 2; ++c) { std::fill (in[(size_t) c].begin(), in[(size_t) c].end(), 0.0f); std::fill (acc[(size_t) c].begin(), acc[(size_t) c].end(), 0.0f); }
        std::fill (mono.begin(), mono.end(), 0.0f);
        std::fill (ws.begin(), ws.end(), 0.0f);
        n = 0; hopCount = 0; histCount = 0;
        nextCenter = (double) lag;
        marks.clear(); chainValid = false; lastGrainVoiced = false;
        trackVoiced = false; trackPeriod = 200.0f; unvoicedHops = 99;
        wasVoiced = false; haveTarget = false; corr = 0.0f; lastMidi = 0.0f; jumpCount = 0; medCount = 0;
        uiVoiced.store (false); uiDetectedMidi.store (0.0f); uiTargetMidi.store (0.0f); uiCorrection.store (0.0f);
    }

    void setParams (const Params& p) { params = p; }
    int latencySamples() const { return lag; }

    // in/out: nch floats each.
    void process (const float* inFrame, float* outFrame)
    {
        const long long t = n;
        const size_t idx = (size_t) (t & ringMask);
        float m = inFrame[0];
        if (nch == 2) m = 0.5f * (inFrame[0] + inFrame[1]);
        for (int c = 0; c < nch; ++c) in[(size_t) c][idx] = inFrame[c];
        mono[idx] = m;

        if (++hopCount >= hop) { hopCount = 0; analyse(); }
        updateMarks();
        schedule();

        const float w = ws[idx];
        const size_t di = (size_t) ((t - lag) & ringMask);
        for (int c = 0; c < nch; ++c)
        {
            const float wet = w > 1e-4f ? acc[(size_t) c][idx] / w : 0.0f;
            const float dry = in[(size_t) c][di];
            outFrame[c] = dry + (wet - dry) * params.mix;
            acc[(size_t) c][idx] = 0.0f;
        }
        ws[idx] = 0.0f;
        ++n;
    }

    // UI feedback
    bool isVoiced() const { return uiVoiced.load(); }
    float getDetectedMidi() const { return uiDetectedMidi.load(); }
    float getTargetMidi() const { return uiTargetMidi.load(); }
    float getCorrection() const { return uiCorrection.load(); }

private:
    struct Hist { double tc = 0.0; bool voiced = false; float period = 200.0f; float corr = 0.0f; float midi = 0.0f; float lock = 0.0f; };
    struct Look { bool voiced = false; float period = 200.0f; float corr = 0.0f; float midi = 0.0f; float lock = 0.0f; };

    //-------------------------------------------------------------------------
    void analyse()
    {
        const int N = tracker.window();
        for (int i = 0; i < N; ++i)
            scratch[(size_t) i] = mono[(size_t) ((n - N + 1 + i) & ringMask)];

        const auto r = tracker.detect (scratch.data());

        Hist h;
        if (r.voiced)
        {
            unvoicedHops = 0;
            float midi = hzToMidi (sr / r.period, params.refHz);

            // reject sudden octave/outlier jumps for a few hops
            if (wasVoiced && std::fabs (midi - lastMidi) > 3.5f && jumpCount < 3)
            {
                ++jumpCount;
                midi = lastMidi;
            }
            else jumpCount = 0;
            lastMidi = midi;

            // 3-point median
            med[(size_t) (medCount++ % 3)] = midi;
            float mm = midi;
            if (medCount >= 3)
            {
                const float a = med[0], b = med[1], c = med[2];
                mm = std::max (std::min (a, b), std::min (std::max (a, b), c));
            }

            // note target with hysteresis
            const float nearest = snapToMask (mm, params.mask);
            const bool curAllowed = haveTarget && (params.mask & (1u << (((int) curTarget % 12 + 12) % 12)));
            if (! haveTarget || ! curAllowed || (params.mask & 0xFFFu) == 0)
            {
                curTarget = nearest; haveTarget = true;
            }
            else if (nearest != curTarget)
            {
                constexpr float hyst = 0.30f;
                if (std::fabs (mm - curTarget) - std::fabs (mm - nearest) > 2.0f * hyst) curTarget = nearest;
            }

            // tolerance dead-zone, amount
            float e = ((params.mask & 0xFFFu) == 0) ? 0.0f : (curTarget - mm);
            const float tol = params.toleranceCents * 0.01f;
            e = std::fabs (e) <= tol ? 0.0f : e - (e > 0 ? tol : -tol);
            const float target = std::clamp (e * params.amount, -12.0f, 12.0f);

            // speed: one-pole glide of the correction
            const float hopSec = (float) hop / sr;
            const float a = params.speedMs <= 0.5f ? 1.0f : 1.0f - std::exp (-hopSec / (params.speedMs * 0.001f));
            corr = wasVoiced ? corr + a * (target - corr) : target;
            wasVoiced = true;
            const float lockAmt = (e != 0.0f) ? a * params.amount : 0.0f;

            trackVoiced = true;
            trackPeriod = r.period;

            uiVoiced.store (true);
            uiDetectedMidi.store (mm);
            uiTargetMidi.store (curTarget);
            uiCorrection.store (corr);

            h.voiced = true; h.period = r.period; h.corr = corr; h.midi = mm; h.lock = lockAmt;
        }
        else
        {
            if (++unvoicedHops >= 3) { trackVoiced = false; wasVoiced = false; medCount = 0; uiVoiced.store (false); }
            h.voiced = unvoicedHops < 3 && wasVoiced;
            h.period = trackPeriod; h.corr = corr; h.midi = lastMidi; h.lock = 0.0f;
        }

        h.tc = (double) (n - N + 1) + 0.5 * ((double) tracker.windowWidth() + (double) h.period);
        if (histCount > 0)
        {
            const double prev = hist[(size_t) ((histCount - 1) & 255)].tc;
            if (h.tc <= prev) h.tc = prev + 1.0;
        }
        hist[(size_t) (histCount & 255)] = h;
        ++histCount;
    }

    bool lookup (double c, Look& out) const
    {
        const int cnt = std::min (histCount, 256);
        if (cnt < 2) return false;
        const Hist& newest = hist[(size_t) ((histCount - 1) & 255)];
        if (c >= newest.tc) { out = { newest.voiced, newest.period, newest.corr, newest.midi, newest.lock }; return true; }
        for (int k = 1; k < cnt; ++k)
        {
            const int j = (histCount - 1 - k) & 255;
            const Hist& a = hist[(size_t) j];
            if (a.tc <= c)
            {
                const Hist& b = hist[(size_t) ((j + 1) & 255)];
                const float f = (float) ((c - a.tc) / (b.tc - a.tc));
                out.voiced = a.voiced && b.voiced;
                out.period = a.period + f * (b.period - a.period);
                out.corr = a.corr + f * (b.corr - a.corr);
                out.midi = a.midi + f * (b.midi - a.midi);
                out.lock = a.lock + f * (b.lock - a.lock);
                return true;
            }
        }
        return false;
    }

    //-------------------------------------------------------------------------
    float X (long long i) const { return mono[(size_t) (i & ringMask)]; }

    void updateMarks()
    {
        if (! trackVoiced) { chainValid = false; return; }
        const double P = trackPeriod;
        if (! chainValid)
        {
            marks.clear();
            marks.push_back ((double) (n - lag));
            chainValid = true;
        }

        for (;;)
        {
            const double last = marks.back();
            const double expct = last + P;
            const int L = std::max (8, (int) std::lround (P));
            const int half = L / 2;
            const int range = std::max (2, (int) std::ceil (0.15 * P));
            const long long smin = (long long) std::floor (expct) - range;
            const long long smax = (long long) std::ceil (expct) + range;
            if (smax + half + 3 > n) break;

            const long long ia = (long long) std::llround (last);
            double ea = 0.0;
            for (int k = 0; k < L; ++k) { const float v = X (ia - half + k); ea += (double) v * v; }

            const int nc = (int) (smax - smin + 1);
            if ((int) rbuf.size() < nc) rbuf.resize ((size_t) nc);
            int bi = 0; float bv = -2.0f;
            for (int ci = 0; ci < nc; ++ci)
            {
                const long long s = smin + ci;
                double dot = 0.0, eb = 0.0;
                for (int k = 0; k < L; ++k) { const float b = X (s - half + k); dot += (double) X (ia - half + k) * b; eb += (double) b * b; }
                const float r = (float) (dot / std::sqrt (ea * eb + 1e-12));
                rbuf[(size_t) ci] = r;
                if (r > bv) { bv = r; bi = ci; }
            }
            double m = (double) (smin + bi);
            if (bi > 0 && bi < nc - 1)
            {
                const float a = rbuf[(size_t) bi - 1], b = rbuf[(size_t) bi], c = rbuf[(size_t) bi + 1];
                const float den = a - 2.0f * b + c;
                if (std::fabs (den) > 1e-9f) m += std::clamp (0.5f * (a - c) / den, -1.0f, 1.0f);
            }
            marks.push_back (m);
            if (marks.size() > 256) marks.pop_front();
        }
    }

    // index of the analysis mark closest to c, or -1
    int nearestMark (double c) const
    {
        if (marks.empty()) return -1;
        int best = 0; double bd = 1e18;
        for (int i = (int) marks.size() - 1; i >= 0; --i)
        {
            const double d = std::fabs (marks[(size_t) i] - c);
            if (d < bd) { bd = d; best = i; }
            else if (marks[(size_t) i] < c) break;
        }
        return best;
    }

    float cubic (const std::vector<float>& v, double pos) const
    {
        const long long i1 = (long long) std::floor (pos);
        const float f = (float) (pos - (double) i1);
        const float y0 = v[(size_t) ((i1 - 1) & ringMask)];
        const float y1 = v[(size_t) (i1 & ringMask)];
        const float y2 = v[(size_t) ((i1 + 1) & ringMask)];
        const float y3 = v[(size_t) ((i1 + 2) & ringMask)];
        const float c1 = 0.5f * (y2 - y0);
        const float c2 = y0 - 2.5f * y1 + 2.0f * y2 - 0.5f * y3;
        const float c3 = 0.5f * (y3 - y0) + 1.5f * (y1 - y2);
        return ((c3 * f + c2) * f + c1) * f + y1;
    }

    void schedule()
    {
        for (;;)
        {
            double c = nextCenter - (double) lag;
            Look L;
            const bool have = lookup (c, L);
            bool voiced = have && L.voiced;

            double P = (double) Pu, Pl = P, H = P, half = P, src = c;
            if (voiced)
            {
                P = std::clamp ((double) L.period, (double) sr / 1000.0, (double) Pmax);
                Pl = P;
                int mi = nearestMark (c);
                if (mi >= 0 && std::fabs (marks[(size_t) mi] - c) <= 0.6 * P)
                {
                    // first voiced grain after unvoiced audio: lock grain phase to the source
                    if (! lastGrainVoiced)
                    {
                        nextCenter = marks[(size_t) mi] + (double) lag;
                        c = marks[(size_t) mi];
                    }
                    src = marks[(size_t) mi];
                    const double next = (mi + 1 < (int) marks.size()) ? marks[(size_t) mi + 1] - marks[(size_t) mi]
                                      : (mi > 0 ? marks[(size_t) mi] - marks[(size_t) mi - 1] : P);
                    if (next > 0.7 * P && next < 1.3 * P) Pl = next;
                }
                else src = c;

                // correction in semitones; at high speed also lock the local pitch to the note
                const float localRel = hzToMidi (sr / (float) Pl, params.refHz);
                const float semis = std::clamp (L.corr + L.lock * (L.midi - localRel), -12.0f, 12.0f);
                const double ratio = std::exp2 ((double) semis / 12.0);
                H = Pl / ratio;
                half = std::max (Pl, H);
            }

            if (nextCenter - half > (double) n) break;
            src = std::min (src, (double) n - half - 3.0);

            const long long j0 = std::max ((long long) std::ceil (nextCenter - half), n);
            const long long j1 = (long long) std::floor (nextCenter + half);
            for (long long j = j0; j <= j1; ++j)
            {
                const double u = (double) j - nextCenter;
                const float w = 0.5f + 0.5f * (float) std::cos (kPi * u / half);
                if (w <= 0.0f) continue;
                const size_t jj = (size_t) (j & ringMask);
                for (int ch = 0; ch < nch; ++ch)
                    acc[(size_t) ch][jj] += w * cubic (in[(size_t) ch], src + u);
                ws[jj] += w;
            }
            nextCenter += H;
            lastGrainVoiced = voiced;
        }
    }

    //-------------------------------------------------------------------------
    Params params;
    PitchTracker tracker;
    float sr = 48000.0f;
    int nch = 1, hop = 128, Pmax = 600, lag = 1564, Pu = 480;
    int ringSize = 8192, ringMask = 8191;
    std::array<std::vector<float>, 2> in, acc;
    std::vector<float> mono, ws, scratch, rbuf;
    long long n = 0;
    int hopCount = 0;

    std::array<Hist, 256> hist {};
    int histCount = 0;

    std::deque<double> marks;
    bool chainValid = false, trackVoiced = false, lastGrainVoiced = false;
    float trackPeriod = 200.0f;
    double nextCenter = 0.0;

    int unvoicedHops = 99, jumpCount = 0, medCount = 0;
    bool wasVoiced = false, haveTarget = false;
    float corr = 0.0f, lastMidi = 0.0f, curTarget = 0.0f;
    float med[3] = { 0, 0, 0 };

    std::atomic<bool> uiVoiced { false };
    std::atomic<float> uiDetectedMidi { 0.0f }, uiTargetMidi { 0.0f }, uiCorrection { 0.0f };
};

} // namespace robo
