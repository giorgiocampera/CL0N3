#include "Process.h"

#include <algorithm>
#include <numeric>

namespace cl0n3
{
    double gainToDb (double g) { return g <= 1.0e-9 ? -180.0 : 20.0 * std::log10 (g); }

    float normalizeGain (Normalize mode, float samplePeak, float instrumentPeak, double targetDb)
    {
        const float target = dbToGain (targetDb);
        switch (mode)
        {
            case Normalize::keepDynamics: return instrumentPeak > 1.0e-6f ? target / instrumentPeak : 1.0f;
            case Normalize::each:         return samplePeak > 1.0e-6f ? target / samplePeak : 1.0f;
            case Normalize::off:          break;
        }
        return 1.0f;
    }

    double measureNoiseDb (const Channels& audio)
    {
        double sum = 0.0;
        size_t count = 0;
        for (auto& ch : audio)
        {
            for (float s : ch) sum += (double) s * s;
            count += ch.size();
        }
        if (count == 0) return -120.0;
        return std::max (-120.0, gainToDb (std::sqrt (sum / (double) count)));
    }

    namespace
    {
        std::vector<float> monoMix (const Channels& a, int from, int to)
        {
            std::vector<float> m ((size_t) std::max (0, to - from), 0.0f);
            if (a.empty()) return m;
            const float k = 1.0f / (float) a.size();
            for (auto& ch : a)
                for (int i = from; i < to; ++i) m[(size_t) (i - from)] += ch[(size_t) i] * k;
            return m;
        }

        // RMS of all channels over [from, to).
        double rms (const Channels& a, int from, int to)
        {
            from = std::max (0, from);
            if (a.empty()) return 0.0;
            to = std::min (to, (int) a[0].size());
            if (to <= from) return 0.0;
            double s = 0.0;
            for (auto& ch : a)
                for (int i = from; i < to; ++i) s += (double) ch[(size_t) i] * ch[(size_t) i];
            return std::sqrt (s / ((double) (to - from) * (double) a.size()));
        }

        double correlation (const float* a, const float* b, int n, int stride)
        {
            double ab = 0, aa = 0, bb = 0;
            for (int i = 0; i < n; i += stride)
            {
                ab += (double) a[i] * b[i];
                aa += (double) a[i] * a[i];
                bb += (double) b[i] * b[i];
            }
            if (aa <= 1.0e-12 || bb <= 1.0e-12) return 0.0;
            return ab / std::sqrt (aa * bb);
        }
    }

    bool findAndBakeLoop (Channels& audio, int rs, int re, double sr, double crossfadeMs,
                          int& loopStart, int& loopEnd, double& score)
    {
        loopStart = loopEnd = -1;
        score = 0.0;
        if (audio.empty()) return false;
        const int n = (int) audio[0].size();
        const int W = std::max (64, (int) (sr * 0.02));        // compared window before the loop points
        const int after = W / 2;                               // and after them
        const int minLoop = (int) (sr * 0.15);
        re = std::min (re, n - after);
        rs = std::max (rs, W + 8);
        if (re - rs < minLoop + W) return false;

        // Only for sounds that hold: the end of the region may be at most 12 dB below its start.
        const double startLevel = rms (audio, rs, rs + (int) (sr * 0.05));
        const double endLevel = rms (audio, re - (int) (sr * 0.05), re);
        if (startLevel <= 1.0e-6 || endLevel < startLevel * 0.25) return false;

        const auto m = monoMix (audio, 0, n);
        const int E = re;
        const float* endWin = m.data() + (E - W);
        const int span = W + after;

        // Coarse search on every 4th sample (and every 4th sample of the window), then refine the best.
        constexpr int D = 4;
        const int sLo = rs, sHi = E - minLoop;
        const double longest = (double) (E - sLo);
        struct Cand { int s; double score; };
        std::vector<Cand> best;
        for (int s = sLo; s <= sHi; s += D)
        {
            const double c = correlation (endWin, m.data() + (s - W), span, D);
            const double v = c + 0.04 * ((double) (E - s) / longest);   // a little bonus for longer loops
            if (best.size() < 8) best.push_back ({ s, v });
            else
            {
                auto worst = std::min_element (best.begin(), best.end(), [] (auto& a, auto& b) { return a.score < b.score; });
                if (v > worst->score) *worst = { s, v };
            }
        }
        if (best.empty()) return false;

        int bestS = -1;
        double bestScore = -2.0, bestCorr = 0.0;
        for (auto& c : best)
            for (int s = std::max (sLo, c.s - D * 2); s <= std::min (sHi, c.s + D * 2); ++s)
            {
                const double corr = correlation (endWin, m.data() + (s - W), span, 1);
                const double v = corr + 0.04 * ((double) (E - s) / longest);
                if (v > bestScore) { bestScore = v; bestS = s; bestCorr = corr; }
            }
        if (bestS < 0 || bestCorr < 0.5) return false;

        // Crossfade: the last X samples before the loop end blend into the X samples before the loop start,
        // so playback runs on smoothly from the end into the start.
        const int S = bestS;
        const int X = std::max (16, std::min ({ (int) (crossfadeMs * 0.001 * sr), (E - S) / 2, S }));
        const bool linear = bestCorr > 0.85;   // well matched: linear; less so: equal power
        for (auto& ch : audio)
            for (int i = 0; i < X; ++i)
            {
                const float t = (float) (i + 1) / (float) (X + 1);
                const float gOut = linear ? 1.0f - t : std::sqrt (1.0f - t);
                const float gIn  = linear ? t : std::sqrt (t);
                auto& y = ch[(size_t) (E - X + i)];
                y = y * gOut + ch[(size_t) (S - X + i)] * gIn;
            }

        loopStart = S;
        loopEnd = E;
        score = std::max (0.0, std::min (1.0, bestCorr));
        return true;
    }

    TakeResult processTake (Channels& audio, int noteOnAt, int noteOffAt, const ProcessSettings& st)
    {
        TakeResult r;
        if (audio.empty() || audio[0].empty()) { r.silent = true; return r; }
        const int n = (int) audio[0].size();
        const double sr = st.sampleRate;
        noteOnAt = std::max (0, std::min (noteOnAt, n - 1));
        noteOffAt = std::max (noteOnAt, std::min (noteOffAt, n));

        // Clipping is judged on the raw signal.
        float rawPeak = 0.0f;
        for (auto& ch : audio)
            for (float s : ch) rawPeak = std::max (rawPeak, std::abs (s));
        r.clipped = rawPeak >= 0.999f;

        // DC offset off (measured over the part before the note sounds, where there is one, else the whole take).
        for (auto& ch : audio)
        {
            const int to = noteOnAt > (int) (sr * 0.005) ? noteOnAt : n;
            const double mean = std::accumulate (ch.begin(), ch.begin() + to, 0.0) / (double) to;
            if (std::abs (mean) > 1.0e-5)
                for (auto& s : ch) s -= (float) mean;
        }

        std::vector<float> env ((size_t) n, 0.0f);
        for (auto& ch : audio)
            for (int i = 0; i < n; ++i) env[(size_t) i] = std::max (env[(size_t) i], std::abs (ch[(size_t) i]));
        const float peak = *std::max_element (env.begin() + noteOnAt, env.end());

        const float noise = dbToGain (st.noiseFloorDb);
        if (peak < std::max (noise * 10.0f, dbToGain (-75.0))) { r.silent = true; return r; }

        // First sound.
        float thr = std::max (noise * 8.0f, peak * 0.005f);   // noise peaks reach about 4.5x its RMS
        thr = std::min (thr, peak * 0.25f);
        int onset = -1;
        for (int i = noteOnAt; i < n; ++i)
            if (env[(size_t) i] > thr) { onset = i; break; }
        if (onset < 0) { r.silent = true; return r; }
        r.latencyMs = (onset - noteOnAt) * 1000.0 / sr;
        const int start = std::max (0, onset - (int) (st.prePadMs * 0.001 * sr));

        // End of the tail: last 5 ms stretch above the tail threshold.
        const int hop = std::max (16, (int) (sr * 0.005));
        const float tailThr = std::max (noise * 2.0f, peak * dbToGain (st.tailDb));
        int lastLoud = onset;
        for (int h = n / hop - 1; h >= 0; --h)
            if (rms (audio, h * hop, (h + 1) * hop) > tailThr) { lastLoud = (h + 1) * hop; break; }
        const int fade = (int) (st.fadeOutMs * 0.001 * sr);
        int end = std::min (n, std::max (lastLoud + fade, onset + hop * 4));

        // Release: from the note-off until the level is 40 dB below where it was.
        if (noteOffAt > onset && noteOffAt < n)
        {
            const double before = rms (audio, noteOffAt - hop * 4, noteOffAt);
            if (before > tailThr)
            {
                int h = noteOffAt;
                for (; h + hop <= n; h += hop)
                    if (rms (audio, h, h + hop) < before * 0.01) break;
                r.releaseSec = (double) (std::min (h, end) - noteOffAt) / sr;
            }
        }

        // Sustain loop (before cutting, positions are in the raw take).
        if (st.loop && noteOffAt > onset)
        {
            const int rs = onset + std::max ((int) (sr * 0.15), (noteOffAt - onset) / 5);
            const int re = noteOffAt - (int) (sr * 0.01);
            int ls = -1, le = -1;
            double sc = 0.0;
            if (findAndBakeLoop (audio, rs, re, sr, st.crossfadeMs, ls, le, sc))
            {
                r.loopStart = ls - start;
                r.loopEnd = le - start;
                r.loopScore = sc;
                end = std::max (end, le + 1);
            }
        }

        // Cut, fade in over the few samples before the first sound, fade out at the end.
        end = std::min (end, n);
        for (auto& ch : audio)
        {
            std::vector<float> cut (ch.begin() + start, ch.begin() + end);
            const int pre = onset - start;
            for (int i = 0; i < pre; ++i)
                cut[(size_t) i] *= 0.5f - 0.5f * std::cos (3.14159265f * (float) i / (float) pre);
            const int f = std::min (fade, (int) cut.size() / 2);
            if (r.loopEnd < 0 || r.loopEnd < (int) cut.size() - f)   // never fade inside the loop
                for (int i = 0; i < f; ++i)
                    cut[cut.size() - 1 - (size_t) i] *= 0.5f - 0.5f * std::cos (3.14159265f * (float) i / (float) f);
            ch = std::move (cut);
        }

        r.length = end - start;
        r.noteOffAt = noteOffAt - start;
        r.peak = 0.0f;
        for (auto& ch : audio)
            for (float s : ch) r.peak = std::max (r.peak, std::abs (s));
        return r;
    }
}
