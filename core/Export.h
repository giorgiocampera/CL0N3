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

    // Korg multisample files (Trinity, Triton, M3, OASYS, Kronos, Nautilus): .KSF = one mono 16-bit sample,
    // .KMP = the keyboard map that points at the .KSF files. Both are big-endian chunk files. The KMP has no
    // velocity layers, one sample per key range. Layout on disk (as the Kronos saves it):
    //     NAME000.KMP   and   NAME000/MS000000.KSF, MS000001.KSF ...
    struct KsfSample
    {
        std::string name;               // shown on the keyboard, 14 characters ("-L" is added)
        std::vector<short> pcm;         // mono, 16 bit
        int sampleRate = 48000;
        int loopStart = -1, loopEnd = -1;   // [start, end): end is the first sample after the loop; -1 = no loop
        int number = 0;                 // sample number inside the set
    };

    struct KmpZone
    {
        int root = 60;                  // original key
        int topKey = 127;               // last key of the zone; it starts after the previous zone
        std::string ksfFile;            // exactly 12 characters: "MS000000.KSF"
    };

    // A KSF with a loop is cut at the loop end and followed by 100 samples of the loop unrolled, as the Kronos
    // writes it. Returns the bytes of the file.
    std::string writeKsf (const KsfSample&);
    std::string writeKmp (const std::string& name, int number, const std::vector<KmpZone>&);

    std::string xmlEscape (const std::string&);
}
