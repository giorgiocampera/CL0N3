#pragma once
// CL0N3 · the plugin. Sits on an audio track that hears the synth, plays every note to the synth
// (through a MIDI port or out of the plugin into the DAW), records the answers and turns them into
// a sample instrument.

#include <juce_audio_devices/juce_audio_devices.h>
#include <juce_audio_processors/juce_audio_processors.h>

#include "Br41nrodLink.h"
#include "Recorder.h"
#include "Session.h"

namespace cl0n3
{
    class Processor : public juce::AudioProcessor, private juce::Timer
    {
    public:
        Processor();
        ~Processor() override;

        // ---- AudioProcessor
        void prepareToPlay (double sampleRate, int maxBlock) override;
        void releaseResources() override {}
        bool isBusesLayoutSupported (const BusesLayout&) const override;
        void processBlock (juce::AudioBuffer<float>&, juce::MidiBuffer&) override;
        juce::AudioProcessorEditor* createEditor() override;
        bool hasEditor() const override { return true; }
        const juce::String getName() const override { return "CL0N3"; }
        bool acceptsMidi() const override { return true; }
        bool producesMidi() const override { return true; }
        bool isMidiEffect() const override { return false; }
        double getTailLengthSeconds() const override { return 0.0; }
        int getNumPrograms() override { return 1; }
        int getCurrentProgram() override { return 0; }
        void setCurrentProgram (int) override {}
        const juce::String getProgramName (int) override { return {}; }
        void changeProgramName (int, const juce::String&) override {}
        void getStateInformation (juce::MemoryBlock&) override;
        void setStateInformation (const void*, int) override;

        // ---- Used by the editor (message thread)
        juce::AudioProcessorValueTreeState params;
        bool isStandalone() const { return wrapperType == wrapperType_Standalone; }

        Setup setup() const;                    // everything set right now
        juce::String text (const juce::String& key) const { return params.state.getProperty (key).toString(); }
        void setText (const juce::String& key, const juce::String& value);
        bool flag (const juce::String& key, bool def) const { return (bool) params.state.getProperty (key, def); }
        void setFlag (const juce::String& key, bool v) { params.state.setProperty (key, v, nullptr); }
        int number (const juce::String& key, int def) const { return (int) params.state.getProperty (key, def); }
        void setNumber (const juce::String& key, int v) { params.state.setProperty (key, v, nullptr); }

        // MIDI destination: a port (identifier), or the DAW when empty and "toHost" is set.
        bool toHost() const { return flag ("toHost", false); }
        void useHostMidi();
        bool useMidiPort (const juce::String& identifier, const juce::String& name);
        juce::String midiPortName() const { return text ("midiOutName"); }
        bool midiPortOpen() const { return sender.isOpen(); }
        juce::Array<juce::MidiDeviceInfo> midiOutputs() const { return juce::MidiOutput::getAvailableDevices(); }

        // Sampling.
        enum class StartResult { started, nothingToDo, needsConfirm, failed };
        StartResult start (bool startOver, juce::String& info);
        void stop();
        void retake (const TakeKey&);
        bool running() const { return recorder.isRunning(); }
        void build();
        void testNote();

        Recorder& rec() { return recorder; }
        Session& session() { return sess; }
        double currentSampleRate() const { return sr.load(); }
        int inputChannels() const { return getTotalNumInputChannels(); }
        bool hasAudioInput() const { return audioSeen.load(); }

        juce::File swtdFolder() const;          // shared SWTD AUDIO settings folder
        std::vector<link::RigDevice> rig() const { return link::readRig (swtdFolder()); }
        juce::String patchNameFromLibrarian() const;

       #if CL0N3_SELFTEST
        // Test builds: a simulated synth answers the plugin's MIDI, driven by a timer (no audio device needed).
        void startDemo();
       #endif

        // UI size kept in the project (and as the default for new windows, see Editor).
        double uiScale = 0.0;

    private:
        void timerCallback() override;
        void pushHost (const juce::MidiMessage&);   // test notes when the DAW gets the MIDI

        MidiSender sender;
        Recorder recorder { sender };
        Session sess { recorder };

        juce::AbstractFifo hostFifo { 64 };
        std::array<uint32_t, 64> hostSlots {};

        std::atomic<double> sr { 48000.0 };
        std::atomic<int> maxBlock { 2048 };
        std::atomic<bool> audioSeen { false };
        bool autoBuildPending = false;
        int testNoteOffIn = 0;
        Setup runSetup;

       #if CL0N3_SELFTEST
        struct Demo;
        std::unique_ptr<Demo> demo;
       #endif

        JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (Processor)
    };
}
