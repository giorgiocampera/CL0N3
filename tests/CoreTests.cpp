// CL0N3 core tests: plan, key/velocity zones, cleaning a take, loop finding, instrument files.
#include "Export.h"
#include "Plan.h"
#include "Cleanup.h"

#include <cmath>
#include <cstdio>
#include <random>
#include <string>
#include <tuple>

using namespace cl0n3;

static int failures = 0;
#define CHECK(cond) do { if (! (cond)) { std::printf ("FAIL %s:%d  %s\n", __FILE__, __LINE__, #cond); ++failures; } } while (0)

static bool contains (const std::string& s, const std::string& part) { return s.find (part) != std::string::npos; }

// A fake synth note: silence, then (after `latency` s) a saw-ish tone with attack, sustain and release.
static Channels fakeNote (double sr, double latency, double hold, double release, double freq, float level, float noise, unsigned seed = 1)
{
    const int pre = (int) (sr * 0.02);
    const int n = pre + (int) (sr * (latency + hold + release + 1.0));
    Channels a (2, std::vector<float> ((size_t) n, 0.0f));
    std::mt19937 rng (seed);
    std::normal_distribution<float> nd (0.0f, 1.0f);
    const int on = pre + (int) (sr * latency);
    const int off = pre + (int) (sr * hold);
    double ph = 0.0;
    for (int i = 0; i < n; ++i)
    {
        float env = 0.0f;
        if (i >= on)
        {
            const double t = (i - on) / sr;
            env = (float) std::min (1.0, t / 0.005);
            if (i >= off) env *= (float) std::exp (-(i - off) / sr * 6.9 / std::max (0.01, release));   // -60 dB after `release`
        }
        ph += freq / sr;
        constexpr double pi = 3.14159265358979323846;
        const float tone = (float) (std::sin (2.0 * pi * ph) * 0.7 + std::sin (4.0 * pi * ph) * 0.2);
        const float s = tone * env * level + nd (rng) * noise;
        a[0][(size_t) i] = s;
        a[1][(size_t) i] = s * 0.9f;
    }
    return a;
}

int main()
{
    // ---- Plan
    {
        PlanSettings p;
        p.lowNote = 36; p.highNote = 96; p.step = 3; p.layers = 3; p.minVelocity = 48; p.roundRobins = 2;
        auto notes = plannedNotes (p);
        CHECK (notes.size() == 21);
        CHECK (notes.front() == 36 && notes.back() == 96);
        auto vels = plannedVelocities (p);
        CHECK (vels.size() == 3 && vels[0] == 48 && vels[2] == 127);
        CHECK (plannedTakes (p).size() == 21 * 3 * 2);
        p.layers = 1;
        CHECK (plannedVelocities (p) == std::vector<int> { 127 });
        p.layers = 8; p.minVelocity = 120;   // fewer distinct velocities than layers: no duplicates
        auto v8 = plannedVelocities (p);
        for (size_t i = 1; i < v8.size(); ++i) CHECK (v8[i] > v8[i - 1]);
        CHECK (estimatedSeconds (p) > 0.0);
    }

    // ---- Zones
    {
        auto z = keyZones ({ 36, 39, 42 });
        CHECK (z.size() == 3);
        CHECK (z[0].lo == 0 && z[0].hi == 37);
        CHECK (z[1].lo == 38 && z[1].hi == 40);
        CHECK (z[2].lo == 41 && z[2].hi == 127);
        auto z4 = keyZones ({ 48, 52 });     // gap 4: 48,49 | 50,51,52 (middle key goes up)
        CHECK (z4[0].hi == 49 && z4[1].lo == 50);
        auto v = velocityZones ({ 48, 88, 127 });
        CHECK (v[0].lo == 1 && v[0].hi == 48 && v[1].lo == 49 && v[1].hi == 88 && v[2].lo == 89 && v[2].hi == 127);
        CHECK (noteName (60) == "C3" && noteName (78) == "F#4" && noteNameForFile (78) == "Fs4");
        CHECK (safeFileName ("Juno/106: Pad?") == "Juno-106- Pad");
        CHECK (safeFileName ("") == "Untitled");
    }

    // ---- Cleaning a take
    {
        const double sr = 48000.0;
        auto a = fakeNote (sr, 0.007, 1.0, 0.5, 220.0, 0.5f, 0.0003f);
        const int pre = (int) (sr * 0.02);
        Channels silence { std::vector<float> (a[0].begin(), a[0].begin() + pre) };
        ProcessSettings st;
        st.sampleRate = sr;
        st.noiseFloorDb = measureNoiseDb (silence);
        CHECK (st.noiseFloorDb < -60.0 && st.noiseFloorDb > -80.0);
        auto r = processTake (a, pre, pre + (int) (sr * 1.0), st);
        CHECK (! r.silent);
        CHECK (! r.clipped);
        CHECK (std::abs (r.latencyMs - 7.0) < 1.5);               // MIDI + synth latency found and cut
        CHECK (r.length == (int) a[0].size());
        CHECK (r.length > (int) (sr * 1.2) && r.length < (int) (sr * 1.7));   // tail cut in the noise
        CHECK (r.releaseSec > 0.25 && r.releaseSec < 0.5);         // -40 dB of a -60 dB/0.5 s release ≈ 0.33 s
        CHECK (std::abs (a[0].back()) < 1.0e-3f);                  // faded out
        CHECK (std::abs (a[0].front()) < 1.0e-3f);                 // starts quietly

        // A note that never sounded.
        Channels quiet (2, std::vector<float> ((size_t) sr, 0.0f));
        std::mt19937 rng (3);
        std::normal_distribution<float> nd (0.0f, 0.0003f);
        for (auto& ch : quiet) for (auto& s : ch) s = nd (rng);
        CHECK (processTake (quiet, 100, 20000, st).silent);

        // Clipping is reported.
        auto loud = fakeNote (sr, 0.003, 0.3, 0.2, 110.0, 1.6f, 0.0f);
        for (auto& ch : loud) for (auto& s : ch) s = std::max (-1.0f, std::min (1.0f, s));
        CHECK (processTake (loud, pre, pre + (int) (sr * 0.3), st).clipped);
    }

    // ---- Loop
    {
        const double sr = 44100.0;
        const int pre = (int) (sr * 0.02);
        auto a = fakeNote (sr, 0.004, 2.0, 0.3, 261.63, 0.4f, 0.0f);
        ProcessSettings st;
        st.sampleRate = sr;
        st.loop = true;
        auto r = processTake (a, pre, pre + (int) (sr * 2.0), st);
        CHECK (r.loopStart > 0 && r.loopEnd > r.loopStart);
        CHECK (r.loopEnd <= r.noteOffAt);
        CHECK (r.loopEnd - r.loopStart > (int) (sr * 0.15));
        CHECK (r.loopScore > 0.95);
        // The jump from loop end back to loop start is smooth.
        const float jump = std::abs (a[0][(size_t) r.loopEnd - 1] - a[0][(size_t) r.loopStart - 1]);
        CHECK (jump < 0.05f);

        // A plucked (decaying) note gets no loop.
        auto pluck = fakeNote (sr, 0.004, 2.0, 0.3, 261.63, 0.4f, 0.0f);
        for (int i = pre; i < (int) pluck[0].size(); ++i)
            for (auto& ch : pluck) ch[(size_t) i] *= (float) std::exp (-(i - pre) / sr * 4.0);
        auto rp = processTake (pluck, pre, pre + (int) (sr * 2.0), st);
        CHECK (rp.loopStart < 0);
    }

    // ---- Normalize
    {
        CHECK (std::abs (normalizeGain (Normalize::keepDynamics, 0.1f, 0.5f, 0.0) - 2.0f) < 1.0e-4f);
        CHECK (std::abs (normalizeGain (Normalize::each, 0.1f, 0.5f, 0.0) - 10.0f) < 1.0e-3f);
        CHECK (normalizeGain (Normalize::off, 0.1f, 0.5f) == 1.0f);
    }

    // ---- Instrument files
    {
        InstrumentInfo in;
        in.name = "Juno & Friends <Pad>";
        in.synth = "Juno-106";
        in.releaseSec = 0.8;
        auto kz = keyZones ({ 48, 60 });
        auto vz = velocityZones ({ 64, 127 });
        for (int k = 0; k < 2; ++k)
            for (int v = 0; v < 2; ++v)
                for (int rr = 1; rr <= 2; ++rr)
                {
                    SampleRef s;
                    s.file = "JunoPad_" + noteNameForFile (kz[(size_t) k].root) + "_v" + std::to_string (vz[(size_t) v].velocity) + "_rr" + std::to_string (rr) + ".wav";
                    s.root = kz[(size_t) k].root; s.lo = kz[(size_t) k].lo; s.hi = kz[(size_t) k].hi;
                    s.loVel = vz[(size_t) v].lo; s.hiVel = vz[(size_t) v].hi; s.velocity = vz[(size_t) v].velocity;
                    s.rr = rr; s.rrCount = 2; s.length = 48000;
                    if (k == 0) { s.loopStart = 10000; s.loopEnd = 30000; }
                    in.samples.push_back (s);
                }
        const auto sfz = writeSfz (in);
        CHECK (contains (sfz, "default_path=Samples/"));
        CHECK (contains (sfz, "seq_length=2 seq_position=2"));
        CHECK (contains (sfz, "pitch_keycenter=48 lokey=0 hikey=53 lovel=1 hivel=64"));
        CHECK (contains (sfz, "loop_mode=loop_sustain loop_start=10000 loop_end=30000"));
        CHECK (contains (sfz, "ampeg_release=0.8"));
        CHECK (contains (sfz, "amp_veltrack=0"));

        const auto ds = writeDecentSampler (in);
        CHECK (contains (ds, "<DecentSampler minVersion="));
        CHECK (contains (ds, "Juno &amp; Friends &lt;Pad&gt;"));
        CHECK (contains (ds, "seqMode=\"round_robin\""));
        CHECK (contains (ds, "path=\"Samples/JunoPad_C2_v64_rr1.wav\" rootNote=\"48\" loNote=\"0\" hiNote=\"53\" loVel=\"1\" hiVel=\"64\""));
        CHECK (contains (ds, "loopEnabled=\"true\""));
        CHECK (contains (ds, "ENV_RELEASE"));

        const auto xpm = writeMpcKeygroup (in);
        CHECK (contains (xpm, "<Program type=\"Keygroup\">"));
        CHECK (contains (xpm, "<KeygroupNumKeygroups>2</KeygroupNumKeygroups>"));
        CHECK (contains (xpm, "<SampleName>JunoPad_C2_v64_rr1</SampleName>"));
        CHECK (! contains (xpm, "_rr2"));
        CHECK (contains (xpm, "<RootNote>49</RootNote>"));
        CHECK (contains (xpm, "<VelEnd>64</VelEnd>"));
    }

    // ---- Korg KSF / KMP --------------------------------------------------------------------------------
    {
        auto be32 = [] (const std::string& s, size_t at) {
            return ((unsigned) (unsigned char) s[at] << 24) | ((unsigned) (unsigned char) s[at + 1] << 16)
                 | ((unsigned) (unsigned char) s[at + 2] << 8) | (unsigned) (unsigned char) s[at + 3];
        };
        // chunk walk: returns { id, offset of data, size } for the k-th chunk
        auto chunkAt = [&] (const std::string& f, int k) {
            size_t p = 0;
            for (int i = 0; i < k; ++i) p += 8 + be32 (f, p + 4);
            return std::make_tuple (f.substr (p, 4), p + 8, (size_t) be32 (f, p + 4));
        };

        KsfSample ks;
        ks.name = "Juno-106 Warm Pad C3";
        ks.sampleRate = 44100;
        ks.number = 7;
        for (int i = 0; i < 1000; ++i) ks.pcm.push_back ((short) (i * 30 - 15000));
        auto plain = writeKsf (ks);
        auto [id0, o0, s0] = chunkAt (plain, 0);
        CHECK (id0 == "SMP1" && s0 == 32);
        CHECK (std::get<0> (chunkAt (plain, 1)) == "SNO1" && std::get<0> (chunkAt (plain, 2)) == "NAME" && std::get<0> (chunkAt (plain, 3)) == "SMD1");
        CHECK (plain.substr (o0, 16) == "Juno-106 Warm -L");   // 14 characters + "-L"
        CHECK (be32 (plain, o0 + 24) == 0 && be32 (plain, o0 + 28) == 999);   // no loop: loop end = last sample
        auto [id3, o3, s3] = chunkAt (plain, 3);
        CHECK (s3 == 12 + 2000);
        CHECK (be32 (plain, o3) == 44100 && (unsigned char) plain[o3 + 6] == 1 && (unsigned char) plain[o3 + 7] == 16 && be32 (plain, o3 + 8) == 1000);
        CHECK ((unsigned char) plain[o3 + 12] == ((unsigned short) -15000 >> 8) && (unsigned char) plain[o3 + 13] == (((unsigned short) -15000) & 0xFF));   // big-endian

        ks.loopStart = 200; ks.loopEnd = 600;
        auto looped = writeKsf (ks);
        auto [idl, ol, sl] = chunkAt (looped, 0);
        CHECK (be32 (looped, ol + 24) == 200 && be32 (looped, ol + 28) == 600);
        auto [idd, od, sd] = chunkAt (looped, 3);
        CHECK (be32 (looped, od + 8) == 700);           // loop end + 100 unrolled samples
        auto sampleAt = [&] (size_t i) { return (short) (((unsigned char) looped[od + 12 + 2 * i] << 8) | (unsigned char) looped[od + 13 + 2 * i]); };
        CHECK (sampleAt (600) == sampleAt (200));        // the sample at the loop end is the loop start
        CHECK (sampleAt (650) == sampleAt (250));
        CHECK (sampleAt (599) == ks.pcm[599]);

        std::vector<KmpZone> zs = { { 48, 53, "MS012000.KSF" }, { 60, 127, "MS012001.KSF" } };
        auto kmp = writeKmp ("Juno Pad", 12, zs);
        CHECK (std::get<0> (chunkAt (kmp, 0)) == "MSP1" && std::get<2> (chunkAt (kmp, 0)) == 18);
        CHECK (std::get<0> (chunkAt (kmp, 1)) == "MNO1" && std::get<0> (chunkAt (kmp, 2)) == "NAME" && std::get<0> (chunkAt (kmp, 3)) == "RLP1");
        CHECK (std::get<0> (chunkAt (kmp, 4)) == "RLP3" && std::get<2> (chunkAt (kmp, 4)) == 12 && std::get<0> (chunkAt (kmp, 5)) == "RLP2" && std::get<2> (chunkAt (kmp, 5)) == 8);
        auto [idm, om, sm] = chunkAt (kmp, 0);
        CHECK ((unsigned char) kmp[om + 16] == 2 && (unsigned char) kmp[om + 17] == 1);
        auto [idr, orr, sr_] = chunkAt (kmp, 3);
        CHECK (sr_ == 36 && (unsigned char) kmp[orr] == 48 && (unsigned char) kmp[orr + 1] == 53 && (unsigned char) kmp[orr + 4] == 64);
        CHECK (kmp.substr (orr + 6, 12) == "MS012000.KSF" && kmp.substr (orr + 18 + 6, 12) == "MS012001.KSF");
    }

    if (failures == 0) std::printf ("All CL0N3 core tests passed.\n");
    return failures == 0 ? 0 : 1;
}
