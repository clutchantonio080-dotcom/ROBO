// Offline sound-quality tests for the ROBO engine using a synthetic singing voice
// (glottal pulse train -> formant filters, with vibrato, drift, jitter and breath noise).
#include "../Source/RoboDSP.h"
#include <chrono>
#include <complex>
#include <cstdarg>
#include <cstdio>
#include <random>

using namespace robo;

static const float SR = 48000.0f;
static int failures = 0;

//------------------------------------------------------------------------------
struct Reson
{
    float b0 = 0, a1 = 0, a2 = 0, z1 = 0, z2 = 0;
    void set (float f, float bw)
    {
        const float r = std::exp (-(float) kPi * bw / SR);
        const float th = 2.0f * (float) kPi * f / SR;
        a1 = 2.0f * r * std::cos (th); a2 = -r * r; b0 = 1.0f - r;
    }
    float tick (float x) { const float y = b0 * x + a1 * z1 + a2 * z2; z2 = z1; z1 = y; return y; }
};

// cents(t) gives pitch offset relative to baseHz
template <class F>
static std::vector<float> makeVoice (float baseHz, float seconds, F centsAt, float noiseLevel = 0.003f,
                                     float f1 = 700.0f, float f2 = 1220.0f, float f3 = 2600.0f)
{
    std::mt19937 rng (7);
    std::normal_distribution<float> nd (0.0f, 1.0f);
    Reson r1, r2, r3; r1.set (f1, 90); r2.set (f2, 110); r3.set (f3, 160);
    std::vector<float> x ((size_t) (SR * seconds));
    double phase = 0.0;
    float prevG = 0.0f;
    for (size_t i = 0; i < x.size(); ++i)
    {
        const float t = (float) i / SR;
        const float hz = baseHz * std::exp2 (centsAt (t) / 1200.0f);
        phase += hz / SR; if (phase >= 1.0) phase -= 1.0;
        const float p = (float) phase;
        float g = 0.0f;
        if (p < 0.4f) g = 0.5f * (1.0f - std::cos ((float) kPi * p / 0.4f));
        else if (p < 0.6f) g = std::cos ((float) kPi * 0.5f * (p - 0.4f) / 0.2f);
        const float d = g - prevG; prevG = g;       // radiation: derivative
        float s = r1.tick (d * 20.0f);
        s += 0.6f * r2.tick (d * 20.0f);
        s += 0.3f * r3.tick (d * 20.0f);
        x[i] = s + noiseLevel * nd (rng);
    }
    float pk = 0.0f; for (float v : x) pk = std::max (pk, std::fabs (v));
    for (auto& v : x) v *= 0.5f / pk;
    return x;
}

static std::vector<float> run (const std::vector<float>& x, Engine::Params p)
{
    Engine e; e.prepare (SR, 1); e.setParams (p);
    std::vector<float> y (x.size());
    for (size_t n = 0; n < x.size(); ++n) { float o; e.process (&x[n], &o); y[n] = o; }
    return y;
}

struct PitchStats { float meanCents = 0, stdCents = 0, meanConf = 0; int count = 0; };

static PitchStats measure (const std::vector<float>& y, float expectHz, float t0, float t1)
{
    PitchTracker pt; pt.prepare (SR);
    const int N = pt.window();
    std::vector<double> c; double conf = 0.0;
    for (int end = (int) (t0 * SR); end < (int) (t1 * SR) && end < (int) y.size(); end += 1024)
    {
        const auto r = pt.detect (y.data() + end - N);
        if (! r.voiced) continue;
        c.push_back (1200.0 * std::log2 ((double) SR / r.period / expectHz));
        conf += r.confidence;
    }
    PitchStats s; s.count = (int) c.size();
    if (c.empty()) return s;
    double m = 0; for (double v : c) m += v; m /= c.size();
    double var = 0; for (double v : c) var += (v - m) * (v - m); var /= c.size();
    s.meanCents = (float) m; s.stdCents = (float) std::sqrt (var); s.meanConf = (float) (conf / c.size());
    return s;
}

static float centroid (const std::vector<float>& y, float t0)
{
    const int N = 8192;
    std::vector<std::complex<double>> a ((size_t) N);
    const int s = (int) (t0 * SR);
    for (int i = 0; i < N; ++i) a[(size_t) i] = y[(size_t) (s + i)] * (0.5 - 0.5 * std::cos (2 * kPi * i / N));
    for (int i = 1, j = 0; i < N; ++i)
    {
        int bit = N >> 1; for (; j & bit; bit >>= 1) j ^= bit; j ^= bit;
        if (i < j) std::swap (a[(size_t) i], a[(size_t) j]);
    }
    for (int len = 2; len <= N; len <<= 1)
    {
        const auto wl = std::polar (1.0, -2 * kPi / len);
        for (int i = 0; i < N; i += len)
        {
            std::complex<double> w (1);
            for (int k = 0; k < len / 2; ++k)
            {
                const auto u = a[(size_t) (i + k)], v = a[(size_t) (i + k + len / 2)] * w;
                a[(size_t) (i + k)] = u + v; a[(size_t) (i + k + len / 2)] = u - v; w *= wl;
            }
        }
    }
    double num = 0, den = 0;
    for (int k = 1; k < N / 2; ++k)
    {
        const double mag = std::abs (a[(size_t) k]);
        const double f = (double) k * SR / N;
        if (f > 5000) break;
        num += f * mag * mag; den += mag * mag;
    }
    return (float) (num / den);
}

static float clickiness (const std::vector<float>& y, size_t a, size_t b)
{
    double e = 0; float mx = 0;
    for (size_t i = a + 2; i < b; ++i)
    {
        e += (double) y[i] * y[i];
        mx = std::max (mx, std::fabs (y[i] - 2 * y[i - 1] + y[i - 2]));
    }
    return mx / (float) std::sqrt (e / (double) (b - a));
}

static void check (const char* name, bool ok, const char* fmt, ...) __attribute__ ((format (printf, 3, 4)));
static void check (const char* name, bool ok, const char* fmt, ...)
{
    char buf[256]; va_list ap; va_start (ap, fmt); vsnprintf (buf, sizeof buf, fmt, ap); va_end (ap);
    std::printf ("%-44s %s  %s\n", name, ok ? "PASS" : "FAIL", buf);
    if (! ok) ++failures;
}

int main()
{
    Engine probe; probe.prepare (SR, 1);
    const int lag = probe.latencySamples();
    std::printf ("latency %d samples = %.1f ms\n\n", lag, 1000.0f * lag / SR);

    auto vibrato = [] (float t) { return -20.0f + 35.0f * std::sin (2.0f * (float) kPi * 5.5f * t) + 8.0f * std::sin (2.0f * (float) kPi * 0.7f * t); };

    // ---- 1. Hard tune flattens pitch onto the note ------------------------
    {
        const auto x = makeVoice (220.0f, 3.0f, vibrato);
        Engine::Params p; p.speedMs = 0.0f;
        const auto y = run (x, p);
        const auto in = measure (x, 220.0f, 1.0f, 2.8f);
        const auto out = measure (y, 220.0f, 1.0f + 0.0f, 2.8f);
        check ("input voice wobble", true, "mean %+.1f std %.1f cents", in.meanCents, in.stdCents);
        check ("hard tune lands on the note", std::fabs (out.meanCents) < 5.0f, "mean %+.1f cents", out.meanCents);
        check ("hard tune flattens vibrato", out.stdCents < 6.0f, "std %.1f cents (input %.1f)", out.stdCents, in.stdCents);
        check ("output stays periodic (not scratchy)", out.meanConf > 0.93f * in.meanConf, "periodicity %.3f vs input %.3f", out.meanConf, in.meanConf);
        check ("no clicks", clickiness (y, (size_t) (1.0f * SR), (size_t) (2.8f * SR)) < 1.6f * clickiness (x, (size_t) (1.0f * SR), (size_t) (2.8f * SR)),
               "click %.2f vs input %.2f", clickiness (y, (size_t) (1.0f * SR), (size_t) (2.8f * SR)), clickiness (x, (size_t) (1.0f * SR), (size_t) (2.8f * SR)));
    }

    // ---- 2. Speed: natural settings keep life, slow keeps vibrato ---------
    {
        const auto x = makeVoice (220.0f, 3.0f, vibrato);
        const auto in = measure (x, 220.0f, 1.0f, 2.8f);
        Engine::Params p; p.speedMs = 25.0f;
        const auto y25 = run (x, p);
        const auto o25 = measure (y25, 220.0f, 1.0f, 2.8f);
        check ("25 ms speed: centred, vibrato eased", std::fabs (o25.meanCents) < 8.0f && o25.stdCents > 0.45f * in.stdCents && o25.stdCents < 0.85f * in.stdCents,
               "mean %+.1f std %.1f (input %.1f)", o25.meanCents, o25.stdCents, in.stdCents);
        p.speedMs = 120.0f;
        const auto y120 = run (x, p);
        const auto o120 = measure (y120, 220.0f, 1.0f, 2.8f);
        check ("120 ms speed: vibrato kept, pitch centred", std::fabs (o120.meanCents) < 8.0f && o120.stdCents > 0.8f * in.stdCents,
               "mean %+.1f std %.1f (input %.1f)", o120.meanCents, o120.stdCents, in.stdCents);
    }

    // ---- 2b. Tolerance leaves in-range singing alone ----------------------
    {
        const auto x = makeVoice (220.0f, 3.0f, [] (float t) { return 25.0f * std::sin (2.0f * (float) kPi * 5.5f * t); });
        Engine::Params p; p.speedMs = 0.0f; p.toleranceCents = 40.0f;
        const auto y = run (x, p);
        const auto in = measure (x, 220.0f, 1.0f, 2.8f);
        const auto out = measure (y, 220.0f, 1.0f, 2.8f);
        check ("tolerance 40c: natural singing untouched", std::fabs (out.stdCents - in.stdCents) < 3.0f && std::fabs (out.meanCents - in.meanCents) < 3.0f,
               "std %.1f vs %.1f", out.stdCents, in.stdCents);
    }

    // ---- 2c. Note change glide is smooth ---------------------------------
    {
        const auto x = makeVoice (220.0f, 3.0f, [] (float t) { // A3 -> B3 slide, then hold with a slight flat
            const float u = std::clamp ((t - 1.2f) / 0.15f, 0.0f, 1.0f);
            return 200.0f * (u * u * (3.0f - 2.0f * u)) - 15.0f; });
        Engine::Params p; p.speedMs = 25.0f;
        const auto y = run (x, p);
        const auto out = measure (y, midiToHz (59.0f), 2.0f, 2.9f);
        check ("slide A3 to B3 settles on B3", std::fabs (out.meanCents) < 6.0f && out.stdCents < 5.0f, "mean %+.1f std %.1f", out.meanCents, out.stdCents);
        const float ck = clickiness (y, (size_t) (1.0f * SR), (size_t) (2.9f * SR)), ci = clickiness (x, (size_t) (1.0f * SR), (size_t) (2.9f * SR));
        check ("slide has no clicks", ck < 1.6f * ci, "click %.2f vs input %.2f", ck, ci);
    }

    // ---- 3. Big shift keeps the vowel (formants) ------------------------
    {
        const auto x = makeVoice (220.0f, 3.0f, [] (float) { return 0.0f; });
        Engine::Params p; p.speedMs = 0.0f; p.mask = 1u << 1; // only C#
        const auto y = run (x, p);
        const float target = midiToHz (61.0f);
        const auto out = measure (y, target, 1.0f, 2.8f);
        const float c0 = centroid (x, 1.5f), c1 = centroid (y, 1.5f);
        check ("shift +3.9 st lands on C#4", std::fabs (out.meanCents) < 10.0f, "mean %+.1f cents", out.meanCents);
        check ("shift keeps formants (centroid)", c1 / c0 > 0.85f && c1 / c0 < 1.15f, "centroid %.0f -> %.0f Hz (x%.2f)", c0, c1, c1 / c0);
        check ("shifted voice stays periodic", out.meanConf > 0.9f, "periodicity %.3f", out.meanConf);
    }

    // ---- 4. Untouched when amount = 0 -----------------------------------
    {
        const auto x = makeVoice (196.0f, 2.5f, vibrato);
        Engine::Params p; p.amount = 0.0f;
        const auto y = run (x, p);
        double dot = 0, ex = 0, ey = 0;
        for (size_t i = (size_t) (1.0f * SR); i < (size_t) (2.4f * SR); ++i)
        {
            const double a = x[i - (size_t) lag], b = y[i];
            dot += a * b; ex += a * a; ey += b * b;
        }
        const double c = dot / std::sqrt (ex * ey);
        check ("amount 0 is transparent (aligned)", c > 0.97, "correlation %.4f", c);
    }

    // ---- 5. Breath/noise passes untouched --------------------------------
    {
        std::mt19937 rng (3); std::normal_distribution<float> nd (0, 0.1f);
        std::vector<float> x ((size_t) (SR * 2.0f));
        for (auto& v : x) v = nd (rng);
        Engine::Params p; p.speedMs = 0.0f;
        const auto y = run (x, p);
        double ex = 0, ey = 0;
        for (size_t i = (size_t) (0.5f * SR); i < x.size(); ++i) { ex += (double) x[i - (size_t) lag] * x[i - (size_t) lag]; ey += (double) y[i] * y[i]; }
        const float db = 10.0f * std::log10 ((float) (ey / ex));
        check ("noise level preserved", std::fabs (db) < 1.0f, "%+.2f dB", db);
    }

    // ---- 6. Phrases with gaps and consonant bursts ----------------------
    {
        auto x = makeVoice (247.0f, 4.0f, vibrato);
        std::mt19937 rng (9); std::normal_distribution<float> nd (0, 0.15f);
        for (size_t i = 0; i < x.size(); ++i)
        {
            const float t = (float) i / SR; const float ph = std::fmod (t, 1.0f);
            if (ph > 0.7f && ph < 0.78f) x[i] = nd (rng) * 0.6f;   // S burst
            else if (ph >= 0.78f && ph < 0.9f) x[i] = 0.0f;       // breath gap
        }
        Engine::Params p; p.speedMs = 10.0f;
        const auto y = run (x, p);
        float pk = 0, pki = 0; bool finite = true;
        for (size_t i = 0; i < y.size(); ++i) { pk = std::max (pk, std::fabs (y[i])); pki = std::max (pki, std::fabs (x[i])); finite &= std::isfinite (y[i]); }
        check ("phrases with gaps stay stable", finite && pk < 1.5f * pki, "peak %.2f (input %.2f)", pk, pki);
    }

    // ---- 7. Silence and stereo link -------------------------------------
    {
        Engine e; e.prepare (SR, 1);
        float pk = 0;
        for (int i = 0; i < 48000; ++i) { float z[2] = { 0, 0 }, o[2]; e.process (z, o); pk = std::max (pk, std::fabs (o[0])); }
        check ("silence stays silent", pk == 0.0f, "peak %g", pk);

        const auto v = makeVoice (220.0f, 1.5f, vibrato);
        Engine s; s.prepare (SR, 2);
        Engine::Params p; p.speedMs = 0.0f; s.setParams (p);
        float maxDiff = 0;
        for (size_t i = 0; i < v.size(); ++i) { const float in2[2] = { v[i], v[i] }; float o[2]; s.process (in2, o); maxDiff = std::max (maxDiff, std::fabs (o[0] - o[1])); }
        check ("stereo channels stay phase-locked", maxDiff < 1e-6f, "max L-R %g", maxDiff);
    }

    // ---- CPU --------------------------------------------------------------
    {
        const auto v = makeVoice (220.0f, 10.0f, vibrato);
        Engine s; s.prepare (SR, 2); Engine::Params p; p.speedMs = 20.0f; s.setParams (p);
        const auto t0 = std::chrono::steady_clock::now();
        float acc = 0;
        for (size_t i = 0; i < v.size(); ++i) { const float in2[2] = { v[i], v[i] }; float o[2]; s.process (in2, o); acc += o[0]; }
        const double sec = std::chrono::duration<double> (std::chrono::steady_clock::now() - t0).count();
        check ("stereo CPU well under realtime", sec < 2.0 && std::isfinite (acc), "10 s of audio in %.2f s (%.0fx realtime)", sec, 10.0 / sec);
    }

    std::printf (failures ? "\n%d FAILED\n" : "\nALL PASSED\n", failures);
    return failures ? 1 : 0;
}
