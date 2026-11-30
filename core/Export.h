#pragma once
// CL0N3 · instrument files: SFZ, Decent Sampler (.dspreset), MPC keygroup program (.xpm).
// The WAV files themselves are written by the plugin; these writers only produce the text files
// that map the samples over keys, velocities and round robins.
// Plain C++, no JUCE.

#include <string>
#include <vector>

namespace cl0n3
{
    struct SampleRef
    {
        std::string file;          // file name, relative to the sample folder
        int root = 60, lo = 0, hi = 127;
        int loVel = 1, hiVel = 127;
        int velocity = 127;        // the velocity it was played with
        int rr = 1, rrCount = 1;   // round robin position (from 1) and count
        int length = 0;            // samples
        int loopStart = -1;        // first sample of the loop
        int loopEnd = -1;          // last sample of the loop (inclusive); -1 = no loop
    };

    struct InstrumentInfo
    {
        std::string name;          // "Juno-106 Warm Pad"
        std::string synth, patch;
        std::string sampleFolder = "Samples";   // relative to the instrument file, "" = same folder
        double attackSec = 0.002;
        double releaseSec = 0.4;   // measured release of the synth
        bool velocityTracksVolume = false;   // true: one layer, or every sample normalised on its own
        int sampleRate = 48000;
        std::vector<SampleRef> samples;
    };

    std::string writeSfz (const InstrumentInfo&);
    std::string writeDecentSampler (const InstrumentInfo&);
    // MPC: up to 4 velocity layers per keygroup, first round robin only. Samples in the same folder.
    std::string writeMpcKeygroup (const InstrumentInfo&);

    std::string xmlEscape (const std::string&);
}
