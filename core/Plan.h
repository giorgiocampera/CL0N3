#pragma once
// CL0N3 · what gets sampled: which notes, which velocities, how many round robins, in which order,
// and how the recorded notes are spread over the keyboard and the velocity range afterwards.
// Plain C++, no JUCE.

#include <string>
#include <vector>

namespace cl0n3
{
    struct PlanSettings
    {
        int lowNote = 36;          // C2 (middle C = C3 = 60)
        int highNote = 96;         // C7
        int step = 3;              // semitones between sampled notes: 1, 2, 3, 4, 6, 12
        int layers = 3;            // velocity layers 1..8
        int minVelocity = 48;      // the softest layer; the loudest is always 127
        int roundRobins = 1;       // 1..4 takes of the same note and velocity
        double holdSec = 3.0;      // how long each note is held
        double releaseSec = 2.0;   // longest tail after the note-off
        double gapSec = 0.4;       // silence between takes (at least)
    };

    struct Take
    {
        int note = 60, velocity = 127, layer = 0, rr = 0;   // layer and rr from 0
    };

    std::vector<int> plannedNotes (const PlanSettings&);
    std::vector<int> plannedVelocities (const PlanSettings&);   // softest first
    std::vector<Take> plannedTakes (const PlanSettings&);       // note by note, soft to loud, round robins last
    double estimatedSeconds (const PlanSettings&);              // worst case (full release on every take)

    // Key range of each sampled note: every key plays the nearest recorded note (ties go to the lower one,
    // so a sample is stretched up rather than down). The lowest note reaches down to 0, the highest up to 127.
    struct KeyZone { int root = 60, lo = 0, hi = 127; };
    std::vector<KeyZone> keyZones (const std::vector<int>& sortedRoots);

    // Velocity range of each layer: layer i plays from just above layer i-1 up to its own velocity,
    // the softest from 1, the loudest up to 127.
    struct VelZone { int velocity = 127, lo = 1, hi = 127; };
    std::vector<VelZone> velocityZones (const std::vector<int>& sortedVelocities);

    std::string noteName (int midiNote);           // "C3" for 60, "F#4" for 78
    std::string noteNameForFile (int midiNote);    // "C3", "Fs4" (no # in file names)
    std::string safeFileName (const std::string&); // letters, digits, space, - and _ only, trimmed
}
