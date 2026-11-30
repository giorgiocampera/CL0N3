#pragma once
// CL0N3 · the part that runs on the audio thread: plays each note to the synth, records it,
// waits for the tail and hands the finished take to the writer thread. Nothing here allocates
// or locks while sampling; the buffers are made before the start.
//
//   noise floor (0.6 s) → [bank / program change, 1 s] → for each take:
//      gap (wait until it's quiet) → note-on → hold → note-off → release (until quiet or max) → hand over

#include <juce_audio_basics/juce_audio_basics.h>
#include <juce_audio_devices/juce_audio_devices.h>

#include "Plan.h"

namespace cl0n3
{
    // Sends MIDI to a hardware port right away, from its own thread (the audio thread only queues).
    class MidiSender : private juce::Thread
    {
    public:
        MidiSender();
        ~MidiSender() override;

        bool open (const juce::String& identifier);   // message thread; empty = close
        void close() { open ({}); }
        juce::String openId() const;
        bool isOpen() const;

        void push (const juce::MidiMessage& m);         // any thread, no allocation (3-byte messages)
        void sendNow (const juce::MidiMessage& m);      // message thread (test notes, panic)

    private:
        void run() override;
        juce::AbstractFifo fifo { 1024 };
        std::array<uint32_t, 1024> slots {};
        juce::CriticalSection outLock;
        std::unique_ptr<juce::MidiOutput> out;
        juce::String id;
    };

    struct RecorderConfig
    {
        std::vector<Take> takes;      // what to record now
        std::vector<int> takeIndex;   // their index in the whole plan
        int channel = 1;              // 1..16
        double holdSec = 3.0, releaseSec = 2.0, gapSec = 0.4;
        bool program = false;
        int bankMsb = -1, bankLsb = -1, programNumber = 0;   // 0..127
        bool measureNoise = true;
        float knownNoiseDb = -120.0f;   // until measured
        bool toHost = false;          // MIDI goes out of the plugin (DAW routing) instead of a port
        bool stereo = true;
    };

    struct FinishedTake
    {
        int slot = 0;                 // which take buffer
        int length = 0;
        int noteOnAt = 0, noteOffAt = 0;
        int planIndex = 0;
        int listIndex = 0;
    };

    class Recorder
    {
    public:
        enum class Phase { idle, noise, program, gap, hold, release, waitBuffer, done, aborted };

        explicit Recorder (MidiSender& s) : sender (s) {}

        // Message thread, only while idle. Allocates the take buffers.
        bool start (const RecorderConfig&, double sampleRate, int maxBlock);
        void stop();                  // any thread: note-off, all notes off, back to idle
        bool isRunning() const;

        // Audio thread.
        void process (const juce::AudioBuffer<float>& input, int numInputChannels, int numSamples, juce::MidiBuffer& hostMidi);

        // Writer thread: take finished recordings, give the buffer back when copied.
        bool popFinished (FinishedTake&);
        const juce::AudioBuffer<float>& buffer (int slot) const { return takeBuf[(size_t) slot]; }
        void releaseBuffer (int slot) { busy[(size_t) slot].store (false); }

        // Display.
        Phase phase() const          { return (Phase) phaseNow.load(); }
        int currentListIndex() const { return listPos.load(); }
        int currentPlanIndex() const;
        float inputPeak()            { return peakHold.exchange (0.0f); }
        float noiseDb() const        { return noiseFloor.load(); }
        double sampleRate() const    { return sr; }
        int takesTotal() const       { return (int) cfg.takes.size(); }
        int takesRecorded() const    { return recorded.load(); }
        float phaseProgress() const  { return progress.load(); }   // 0..1 within the current take
        const RecorderConfig& config() const { return cfg; }

        static constexpr int numBuffers = 3;

    private:
        void send (const juce::MidiMessage& m, juce::MidiBuffer& host, int offset);
        void allNotesOff (juce::MidiBuffer& host, int offset);
        void setPhase (Phase p) { phaseNow.store ((int) p); phaseSamples = 0; }
        bool beginTake();

        MidiSender& sender;
        RecorderConfig cfg;
        double sr = 48000.0;
        int maxTakeLen = 0;

        std::array<juce::AudioBuffer<float>, numBuffers> takeBuf;
        std::array<std::atomic<bool>, numBuffers> busy {};
        juce::AudioBuffer<float> noiseBuf;

        juce::AbstractFifo doneFifo { 16 };
        std::array<FinishedTake, 16> doneSlots {};

        std::atomic<int> phaseNow { (int) Phase::idle }, listPos { 0 }, recorded { 0 };
        std::atomic<bool> stopRequest { false };
        std::atomic<float> peakHold { 0.0f }, noiseFloor { -120.0f }, progress { 0.0f };

        // Audio-thread state.
        int phaseSamples = 0, writeSlot = -1, writePos = 0, noteOnAt = 0, noteOffAt = 0;
        int quietSamples = 0, noisePos = 0;
        float takePeak = 0.0f;
        int sounding = -1;   // note currently on, -1 = none
        bool programSent = false;
    };
}
