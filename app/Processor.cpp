#include "Processor.h"
#include "Editor.h"

namespace cl0n3
{
    namespace
    {
        const int stepValues[] = { 1, 2, 3, 4, 6, 12 };

        juce::AudioProcessorValueTreeState::ParameterLayout makeLayout (bool standalone)
        {
            using namespace juce;
            AudioProcessorValueTreeState::ParameterLayout l;
            auto secs = [] (float lo, float hi, float centre)
            {
                NormalisableRange<float> r (lo, hi, 0.05f);
                r.setSkewForCentre (centre);
                return r;
            };
            auto sec = AudioParameterFloatAttributes().withLabel ("s")
                           .withStringFromValueFunction ([] (float v, int) { return String (v, v < 10.0f ? 2 : 1) + " s"; });
            l.add (std::make_unique<AudioParameterInt> (ParameterID { "lowNote", 1 }, "Lowest note", 0, 127, 36));
            l.add (std::make_unique<AudioParameterInt> (ParameterID { "highNote", 1 }, "Highest note", 0, 127, 96));
            l.add (std::make_unique<AudioParameterChoice> (ParameterID { "step", 1 }, "Note step",
                StringArray { "Every key", "Every 2nd key", "Every 3rd key", "Every 4th key", "Every 6th key", "Every octave" }, 2));
            l.add (std::make_unique<AudioParameterInt> (ParameterID { "layers", 1 }, "Velocity layers", 1, 8, 3));
            l.add (std::make_unique<AudioParameterInt> (ParameterID { "minVel", 1 }, "Softest velocity", 1, 127, 48));
            l.add (std::make_unique<AudioParameterInt> (ParameterID { "rr", 1 }, "Round robins", 1, 4, 1));
            l.add (std::make_unique<AudioParameterFloat> (ParameterID { "hold", 1 }, "Hold time", secs (0.1f, 20.0f, 3.0f), 3.0f, sec));
            l.add (std::make_unique<AudioParameterFloat> (ParameterID { "release", 1 }, "Release time", secs (0.1f, 20.0f, 3.0f), 2.0f, sec));
            l.add (std::make_unique<AudioParameterFloat> (ParameterID { "gap", 1 }, "Gap", secs (0.05f, 5.0f, 0.5f), 0.4f, sec));
            l.add (std::make_unique<AudioParameterInt> (ParameterID { "channel", 1 }, "MIDI channel", 1, 16, 1));
            l.add (std::make_unique<AudioParameterBool> (ParameterID { "monitor", 1 }, "Monitor", ! standalone));
            l.add (std::make_unique<AudioParameterBool> (ParameterID { "loop", 1 }, "Loop sustain", true));
            l.add (std::make_unique<AudioParameterChoice> (ParameterID { "normalize", 1 }, "Normalize",
                StringArray { "Keep dynamics", "Each sample", "Off" }, 0));
            l.add (std::make_unique<AudioParameterFloat> (ParameterID { "tail", 1 }, "Tail cut",
                NormalisableRange<float> (-90.0f, -30.0f, 1.0f), -60.0f, AudioParameterFloatAttributes().withLabel ("dB")));
            l.add (std::make_unique<AudioParameterBool> (ParameterID { "stereo", 1 }, "Stereo", true));
            return l;
        }

        juce::String duration (double seconds)
        {
            const int s = (int) std::ceil (seconds);
            if (s < 60) return juce::String (s) + " s";
            if (s < 3600) return juce::String (s / 60) + " min " + juce::String (s % 60).paddedLeft ('0', 2) + " s";
            return juce::String (s / 3600) + " h " + juce::String ((s % 3600) / 60) + " min";
        }
    }

    Processor::Processor()
        : AudioProcessor (BusesProperties()
                              .withInput ("Synth in", juce::AudioChannelSet::stereo(), true)
                              .withOutput ("Output", juce::AudioChannelSet::stereo(), true)),
          params (*this, nullptr, "CL0N3", makeLayout (juce::PluginHostType::getPluginLoadedAs() == wrapperType_Standalone))
    {
        auto& st = params.state;
        if (! st.hasProperty ("sfz")) st.setProperty ("sfz", true, nullptr);
        if (! st.hasProperty ("decent")) st.setProperty ("decent", true, nullptr);
        startTimerHz (10);
    }

   #if CL0N3_SELFTEST
    struct Processor::Demo : juce::HighResolutionTimer
    {
        explicit Demo (Processor& p) : proc (p) { buf.setSize (2, block); }
        ~Demo() override { stopTimer(); }
        void hiResTimerCallback() override
        {
            render();
            midi.clear();
            proc.processBlock (buf, midi);
            for (const auto m : midi)
            {
                const auto msg = m.getMessage();
                if (msg.isNoteOn()) { pending = msg.getNoteNumber(); pendingVel = msg.getFloatVelocity(); wait = 300; }
                else if (msg.isNoteOff() && msg.getNoteNumber() == note) held = false;
                else if (msg.isAllNotesOff()) held = false;
            }
        }
        void render()
        {
            for (int i = 0; i < block; ++i)
            {
                if (pending >= 0 && --wait <= 0) { note = pending; vel = pendingVel; held = true; pending = -1; }
                float s = 0.0f;
                if (note >= 0)
                {
                    env = held ? juce::jmin (1.0f, env + 1.0f / (0.03f * 48000.0f)) : env * std::exp (-1.0f / (0.09f * 48000.0f));
                    const float f = 440.0f * std::pow (2.0f, (float) (note - 69) / 12.0f);
                    for (int v = 0; v < 3; ++v)
                    {
                        ph[v] += f * (1.0f + 0.004f * (float) (v - 1)) / 48000.0f;
                        if (ph[v] >= 1.0f) ph[v] -= 1.0f;
                        s += (2.0f * ph[v] - 1.0f) * 0.33f;
                    }
                    lp += (s - lp) * (0.05f + 0.25f * vel);   // brighter when louder
                    s = lp * env * (0.15f + 0.45f * vel);
                    if (! held && env < 1.0e-5f) note = -1;
                }
                const float n = (rnd.nextFloat() - 0.5f) * 3.0e-4f;
                buf.setSample (0, i, s + n);
                buf.setSample (1, i, s * 0.97f + n);
            }
        }
        Processor& proc;
        static constexpr int block = 480;
        juce::AudioBuffer<float> buf;
        juce::MidiBuffer midi;
        juce::Random rnd { 7 };
        int note = -1, pending = -1, wait = 0;
        float vel = 0.0f, pendingVel = 0.0f, env = 0.0f, lp = 0.0f;
        float ph[3] {};
        bool held = false;
    };

    void Processor::startDemo()
    {
        prepareToPlay (48000.0, Demo::block);
        useHostMidi();
        demo = std::make_unique<Demo> (*this);
        demo->startTimer (10);
    }
   #endif

    Processor::~Processor()
    {
       #if CL0N3_SELFTEST
        demo = nullptr;
       #endif
        stopTimer();
        recorder.stop();
    }

    juce::File Processor::swtdFolder() const
    {
        juce::PropertiesFile::Options o;
        o.applicationName = "CL0N3";
        o.folderName = "SWTD AUDIO";
        o.filenameSuffix = ".settings";
        o.osxLibrarySubFolder = "Application Support";
        return o.getDefaultFile().getParentDirectory();
    }

    void Processor::setText (const juce::String& key, const juce::String& value)
    {
        params.state.setProperty (key, value, nullptr);
    }

    Setup Processor::setup() const
    {
        auto raw = [this] (const char* id) { return params.getRawParameterValue (id)->load(); };
        Setup s;
        s.plan.lowNote = (int) raw ("lowNote");
        s.plan.highNote = (int) raw ("highNote");
        s.plan.step = stepValues[juce::jlimit (0, 5, (int) raw ("step"))];
        s.plan.layers = (int) raw ("layers");
        s.plan.minVelocity = (int) raw ("minVel");
        s.plan.roundRobins = (int) raw ("rr");
        s.plan.holdSec = std::round (raw ("hold") * 100.0) / 100.0;
        s.plan.releaseSec = std::round (raw ("release") * 100.0) / 100.0;
        s.plan.gapSec = raw ("gap");
        s.channel = (int) raw ("channel");
        s.loop = raw ("loop") > 0.5f;
        s.stereo = raw ("stereo") > 0.5f;
        s.normalize = (Normalize) juce::jlimit (0, 2, (int) raw ("normalize"));
        s.tailDb = raw ("tail");
        s.program = flag ("program", false);
        s.bankMsb = number ("bankMsb", -1);
        s.bankLsb = number ("bankLsb", -1);
        s.programNumber = number ("programNumber", 0);
        s.synth = text ("synth");
        s.patch = text ("patch");
        s.folder = text ("folder");
        s.sfz = flag ("sfz", true);
        s.decent = flag ("decent", true);
        s.mpc = flag ("mpc", false);
        s.digitakt = flag ("digitakt", false);
        s.digitaktMono = flag ("digitaktMono", true);
        s.kmp = flag ("kmp", false);
        return s;
    }

    void Processor::useHostMidi()
    {
        sender.close();
        setFlag ("toHost", true);
    }

    bool Processor::useMidiPort (const juce::String& identifier, const juce::String& name)
    {
        setFlag ("toHost", false);
        setText ("midiOutId", identifier);
        setText ("midiOutName", name);
        return sender.open (identifier);
    }

    juce::String Processor::patchNameFromLibrarian() const
    {
        if (! flag ("program", false)) return {};
        return link::patchName (swtdFolder(), midiPortName(), number ("bankMsb", -1), number ("bankLsb", -1), number ("programNumber", 0));
    }

    // ---------------------------------------------------------------------------------------------
    Processor::StartResult Processor::start (bool startOver, juce::String& info)
    {
        if (recorder.isRunning()) return StartResult::failed;
        const auto s = setup();

        if (! toHost() && ! sender.isOpen())
        {
            // Reopen the saved port (by name too, the identifier can change between sessions).
            juce::String id = text ("midiOutId");
            for (auto& d : midiOutputs())
                if (d.identifier == id || d.name == midiPortName()) { id = d.identifier; break; }
            if (id.isEmpty() || ! sender.open (id))
            {
                info = midiPortName().isEmpty() ? "Pick the MIDI port your synth is on (top right)."
                                                : midiPortName() + " can't be opened. Is another app (or your DAW) using it? On Windows a port works in one app at a time.";
                return StartResult::failed;
            }
        }

        const double rate = sr.load();
        const auto ex = sess.existing (s, rate);
        if (ex.count > 0 && ! ex.compatible)
        {
            if (! startOver)
            {
                info = juce::String (ex.count) + " takes of " + s.instrumentName() + " were recorded with " + ex.why
                     + ". Start over? The old takes go to the trash.";
                return StartResult::needsConfirm;
            }
            sess.discardTakes (s);
        }

        const auto missing = sess.missingTakes (s);
        if (missing.empty())
        {
            info = "Every take is recorded already. Building the instrument again.";
            build();
            return StartResult::nothingToDo;
        }

        RecorderConfig cfg;
        cfg.takes = missing;
        const auto all = plannedTakes (s.plan);
        for (auto& t : missing)
            for (int i = 0; i < (int) all.size(); ++i)
                if (all[(size_t) i].note == t.note && all[(size_t) i].velocity == t.velocity && all[(size_t) i].rr == t.rr) { cfg.takeIndex.push_back (i); break; }
        cfg.channel = s.channel;
        cfg.holdSec = s.plan.holdSec;
        cfg.releaseSec = s.plan.releaseSec;
        cfg.gapSec = s.plan.gapSec;
        cfg.program = s.program;
        cfg.bankMsb = s.bankMsb;
        cfg.bankLsb = s.bankLsb;
        cfg.programNumber = s.programNumber;
        cfg.toHost = toHost();
        cfg.stereo = s.stereo;

        juce::String error;
        if (! sess.begin (s, rate, error)) { info = error; return StartResult::failed; }
        if (! recorder.start (cfg, rate, maxBlock.load())) { info = "Could not start."; return StartResult::failed; }
        runSetup = s;
        autoBuildPending = true;
        info = (missing.size() < all.size() ? "Going on: " : "Sampling: ") + juce::String ((int) missing.size()) + " takes, about "
             + duration ((double) missing.size() * (s.plan.holdSec + s.plan.releaseSec * 0.6 + s.plan.gapSec + 0.1) + 1.6) + ".";
        return StartResult::started;
    }

    void Processor::retake (const TakeKey& key)
    {
        if (recorder.isRunning()) return;
        const auto s = setup();
        if (! toHost() && ! sender.isOpen()) return;
        RecorderConfig cfg;
        const auto all = plannedTakes (s.plan);
        for (int i = 0; i < (int) all.size(); ++i)
            if (all[(size_t) i].note == key.note && all[(size_t) i].velocity == key.velocity && all[(size_t) i].rr == key.rr)
            {
                cfg.takes.push_back (all[(size_t) i]);
                cfg.takeIndex.push_back (i);
            }
        if (cfg.takes.empty()) return;
        cfg.channel = s.channel;
        cfg.holdSec = s.plan.holdSec;
        cfg.releaseSec = s.plan.releaseSec;
        cfg.gapSec = s.plan.gapSec;
        cfg.toHost = toHost();
        cfg.stereo = s.stereo;
        cfg.program = s.program;
        cfg.bankMsb = s.bankMsb; cfg.bankLsb = s.bankLsb; cfg.programNumber = s.programNumber;
        juce::String error;
        if (! sess.begin (s, sr.load(), error)) return;
        if (recorder.start (cfg, sr.load(), maxBlock.load()))
        {
            runSetup = s;
            autoBuildPending = true;
        }
    }

    void Processor::stop()
    {
        recorder.stop();
        autoBuildPending = false;
    }

    void Processor::build()
    {
        if (! sess.isBuilding()) sess.requestBuild (setup());
    }

    void Processor::pushHost (const juce::MidiMessage& m)
    {
        const int size = juce::jmin (3, m.getRawDataSize());
        uint32_t packed = (uint32_t) size << 24;
        for (int i = 0; i < size; ++i) packed |= (uint32_t) m.getRawData()[i] << (16 - 8 * i);
        const auto scope = hostFifo.write (1);
        if (scope.blockSize1 > 0) hostSlots[(size_t) scope.startIndex1] = packed;
        else if (scope.blockSize2 > 0) hostSlots[(size_t) scope.startIndex2] = packed;
    }

    void Processor::testNote()
    {
        if (recorder.isRunning()) return;
        const int ch = (int) params.getRawParameterValue ("channel")->load();
        if (! toHost() && ! sender.isOpen())
        {
            juce::String id = text ("midiOutId");
            for (auto& d : midiOutputs())
                if (d.identifier == id || d.name == midiPortName()) { sender.open (d.identifier); break; }
        }
        const auto on = juce::MidiMessage::noteOn (ch, 60, (juce::uint8) 100);
        if (toHost()) pushHost (on); else sender.sendNow (on);
        testNoteOffIn = 8;
    }

    void Processor::timerCallback()
    {
        if (testNoteOffIn > 0 && --testNoteOffIn == 0)
        {
            const auto off = juce::MidiMessage::noteOff ((int) params.getRawParameterValue ("channel")->load(), 60);
            if (toHost()) pushHost (off); else sender.sendNow (off);
        }

        const auto ph = recorder.phase();
        if (autoBuildPending)
        {
            if (ph == Recorder::Phase::done && sess.handled() >= recorder.takesRecorded())
            {
                autoBuildPending = false;
                // Build with the export settings of now (the user may have changed formats while sampling).
                auto s = setup();
                s.plan = runSetup.plan;
                sess.requestBuild (s);
            }
            else if (ph == Recorder::Phase::aborted) autoBuildPending = false;
        }
    }

    // ---------------------------------------------------------------------------------------------
    void Processor::prepareToPlay (double sampleRate, int block)
    {
        if (recorder.isRunning() && std::abs (sampleRate - sr.load()) > 0.5) recorder.stop();
        sr.store (sampleRate);
        maxBlock.store (juce::jmax (block, 4096));
    }

    bool Processor::isBusesLayoutSupported (const BusesLayout& l) const
    {
        const auto in = l.getMainInputChannelSet(), out = l.getMainOutputChannelSet();
        const bool inOk = in == juce::AudioChannelSet::mono() || in == juce::AudioChannelSet::stereo();
        const bool outOk = out == juce::AudioChannelSet::mono() || out == juce::AudioChannelSet::stereo();
        return inOk && outOk;
    }

    void Processor::processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midi)
    {
        juce::ScopedNoDenormals noDenormals;
        const int n = buffer.getNumSamples();
        const int nIn = getTotalNumInputChannels(), nOut = getTotalNumOutputChannels();
        midi.clear();   // the DAW's own MIDI is not passed on to the synth

        while (hostFifo.getNumReady() > 0)
        {
            uint32_t packed = 0;
            {
                const auto scope = hostFifo.read (1);
                if (scope.blockSize1 > 0) packed = hostSlots[(size_t) scope.startIndex1];
                else if (scope.blockSize2 > 0) packed = hostSlots[(size_t) scope.startIndex2];
            }
            const int size = (int) (packed >> 24);
            if (size > 0) midi.addEvent (juce::MidiMessage ((int) (packed >> 16) & 0xff, (int) (packed >> 8) & 0xff, (int) packed & 0xff), 0);
        }

        if (! audioSeen.load() && nIn > 0 && buffer.getMagnitude (0, 0, n) > 1.0e-6f) audioSeen.store (true);
        recorder.process (buffer, nIn, n, midi);

        if (params.getRawParameterValue ("monitor")->load() < 0.5f) buffer.clear();
        else
        {
            if (nIn == 1 && nOut >= 2) buffer.copyFrom (1, 0, buffer, 0, 0, n);
            for (int c = juce::jmax (nIn, 2); c < nOut; ++c) buffer.clear (c, 0, n);
        }
    }

    juce::AudioProcessorEditor* Processor::createEditor() { return new Editor (*this); }

    void Processor::getStateInformation (juce::MemoryBlock& dest)
    {
        auto state = params.copyState();
        if (uiScale > 0.0) state.setProperty ("uiScale", uiScale, nullptr);
        if (auto xml = state.createXml()) copyXmlToBinary (*xml, dest);
    }

    void Processor::setStateInformation (const void* data, int size)
    {
        if (auto xml = getXmlFromBinary (data, size))
            if (xml->hasTagName (params.state.getType()))
            {
                params.replaceState (juce::ValueTree::fromXml (*xml));
                uiScale = (double) params.state.getProperty ("uiScale", 0.0);
                if (! toHost() && text ("midiOutId").isNotEmpty())
                {
                    for (auto& d : midiOutputs())
                        if (d.identifier == text ("midiOutId") || d.name == midiPortName()) { sender.open (d.identifier); break; }
                }
            }
    }
}

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter() { return new cl0n3::Processor(); }
