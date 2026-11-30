#pragma once
// CL0N3 · cleaning a take: turning a raw recording into a clean sample.
// Each take is recorded from a little before the note-on to the end of its tail. Here it is
// cleaned: DC offset off, cut to the first sound (latency of MIDI, synth and interface gone),
// tail cut where it drops into the noise, short fade at the end, and, if wanted, a seamless
// sustain loop with a crossfade. Normalising happens later, over the whole instrument.
// Plain C++, no JUCE.

#include <cmath>
#include <vector>

namespace cl0n3
{
    using Channels = std::vector<std::vector<float>>;   // [channel][sample]

    struct ProcessSettings
    {
        double sampleRate = 48000.0;
        double noiseFloorDb = -90.0;   // measured before the first take
        double tailDb = -60.0;         // tail ends this far below the take's peak (or just above the noise)
        double fadeOutMs = 15.0;
        double prePadMs = 1.0;         // kept before the first sound, faded in
        bool loop = false;             // find a sustain loop
        double crossfadeMs = 60.0;
    };

    struct TakeResult
    {
        bool silent = false;       // nothing came back (note outside the synth's range, wrong channel …)
        bool clipped = false;      // the recording hit 0 dBFS
        int length = 0;            // samples after cutting
        float peak = 0.0f;         // linear, after cutting
        double latencyMs = 0.0;    // note-on to first sound
        double releaseSec = 0.0;   // note-off to -40 dB below the sustain level
        int noteOffAt = -1;        // where the note-off is in the cut sample
        int loopStart = -1, loopEnd = -1;   // [start, end): end is the first sample after the loop
        double loopScore = 0.0;    // 0..1, how well the loop points match
    };

    // Measures the noise floor (RMS, dBFS) of a stretch of silence.
    double measureNoiseDb (const Channels& audio);

    // Cleans `audio` in place. noteOnAt / noteOffAt: positions of the MIDI note-on / note-off in the recording.
    TakeResult processTake (Channels& audio, int noteOnAt, int noteOffAt, const ProcessSettings&);

    // Finds a sustain loop in [regionStart, regionEnd) and crossfades it into the audio. Returns false
    // when the sound has no steady part long enough (decaying plucks, very short notes).
    bool findAndBakeLoop (Channels& audio, int regionStart, int regionEnd, double sampleRate, double crossfadeMs,
                          int& loopStart, int& loopEnd, double& score);

    inline float dbToGain (double db) { return db <= -150.0 ? 0.0f : (float) std::pow (10.0, db / 20.0); }
    double gainToDb (double g);

    // Gains for normalising. Keep dynamics: one gain for everything (loudest sample to target).
    // Each: every sample to the target on its own.
    enum class Normalize { keepDynamics = 0, each, off };
    float normalizeGain (Normalize mode, float samplePeak, float instrumentPeak, double targetDb = -1.0);
}
