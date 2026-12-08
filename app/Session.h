#pragma once
// CL0N3 · everything after the recording: the writer thread saves each raw take next to the
// instrument ("CL0N3 takes" folder, so nothing is lost and the instrument can be built again
// with other settings), shows how it went, and builds the instrument files at the end.

#include <juce_audio_formats/juce_audio_formats.h>

#include "Export.h"
#include "Plan.h"
#include "Cleanup.h"
#include "Recorder.h"

namespace cl0n3
{
    struct Setup
    {
        PlanSettings plan;
        int channel = 1;
        bool program = false;
        int bankMsb = -1, bankLsb = -1, programNumber = 0;
        juce::String synth, patch, folder;
        bool stereo = true, loop = true;
        Normalize normalize = Normalize::keepDynamics;
        double tailDb = -60.0;
        bool sfz = true, decent = true, mpc = false, digitakt = false, digitaktMono = true, kmp = false;

        juce::String instrumentName() const;
        juce::File sessionFolder() const;   // <folder>/<instrument name>
    };

    struct TakeKey
    {
        int note = 60, velocity = 127, rr = 0;
        bool operator< (const TakeKey& o) const { return std::tie (note, velocity, rr) < std::tie (o.note, o.velocity, o.rr); }
        bool operator== (const TakeKey& o) const { return note == o.note && velocity == o.velocity && rr == o.rr; }
        juce::String fileName() const;
    };

    struct TakeStatus
    {
        bool silent = false, clipped = false, looped = false;
        float peakDb = -120.0f;
        double latencyMs = 0.0, loopScore = 0.0, releaseSec = 0.0;
    };

    // Min/max overview of one cleaned take for the display.
    struct Overview
    {
        TakeKey key;
        std::vector<float> lo, hi;   // per bin
        float noteOff = -1.0f, loopStart = -1.0f, loopEnd = -1.0f;   // 0..1 of the length, -1 = none
        double seconds = 0.0;
        bool valid = false;
    };

    class Session : private juce::Thread
    {
    public:
        explicit Session (Recorder&);
        ~Session() override;

        // Message thread.
        // Takes already recorded for this instrument (same folder) and whether they fit the settings.
        struct Existing { int count = 0; bool compatible = true; juce::String why; };
        Existing existing (const Setup&, double sampleRate);
        std::vector<Take> missingTakes (const Setup&);   // planned takes not recorded yet
        void discardTakes (const Setup&);                // start over: old takes moved to the trash
        bool begin (const Setup&, double sampleRate, juce::String& error);   // before the recorder starts
        void requestBuild (const Setup&);
        void loadFolder (const Setup&);                  // show what is in the folder already

        std::map<TakeKey, TakeStatus> statuses() const;
        Overview overview (const TakeKey* which = nullptr) const;   // last take, or a chosen one
        Overview loadOverview (const TakeKey&, const Setup&);        // a take of an earlier session, from the disk
        juce::String message() const;
        bool isBuilding() const { return building.load(); }
        int handled() const     { return handledCount.load(); }
        int buildCount() const  { return builds.load(); }
        juce::File lastBuiltFolder() const;

        static juce::String takesFolderName() { return "CL0N3 takes"; }

    private:
        void run() override;
        void handle (const FinishedTake&);
        void build (const Setup&);
        void saveIndex();
        bool loadIndex (const juce::File& folder);
        void setMessage (const juce::String&);
        Overview makeOverview (const TakeKey&, const Channels&, const TakeResult&, double sr) const;

        Recorder& rec;
        mutable juce::CriticalSection lock;

        // Guarded by lock.
        Setup current;
        juce::File folder;                 // the instrument folder
        double sampleRate = 48000.0;
        int channels = 2;
        float noiseDb = -90.0f;
        std::map<TakeKey, TakeStatus> status;
        std::map<TakeKey, std::pair<int, int>> marks;   // note-on / note-off positions in the raw take
        Overview lastOverview;
        std::map<TakeKey, Overview> overviews;
        juce::String msg;
        juce::File builtFolder;

        Setup buildSetup;
        std::atomic<bool> buildRequested { false }, building { false };
        std::atomic<int> handledCount { 0 }, builds { 0 };
        juce::AudioFormatManager formats;
    };

    // WAV helpers (also used by the tests).
    bool writeWav (const juce::File&, const Channels&, double sampleRate, int bits, const std::unordered_map<juce::String, juce::String>& meta = {});
    bool readWav (const juce::File&, Channels&, double& sampleRate);
}
