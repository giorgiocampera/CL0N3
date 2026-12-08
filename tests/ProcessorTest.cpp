// Test builds: a whole sampling session through the processor, as a DAW drives it, against a simulated
// synth that answers the plugin's MIDI output (with latency, noise and a release tail). Then the
// instrument is built and its files are checked.
#include <cstdio>

#include "Processor.h"

using namespace cl0n3;
static int fails = 0;
#define CHECK(c) do { if (! (c)) { std::printf ("FAIL %d: %s\n", __LINE__, #c); ++fails; } } while (0)

namespace
{
    // One voice, monophonic is enough: the plugin plays one note at a time.
    struct FakeSynth
    {
        double sr = 48000.0;
        int note = -1;
        float vel = 0.0f, env = 0.0f, phase = 0.0f;
        bool held = false;
        int latency = 0;   // samples until a note-on is heard
        int pendingOn = -1, pendingVel = 0, waiting = 0;
        juce::Random rnd { 42 };
        std::vector<int> deadNotes;   // notes the synth can't play (silent takes)

        void midi (const juce::MidiMessage& m)
        {
            if (m.isNoteOn())
            {
                if (std::find (deadNotes.begin(), deadNotes.end(), m.getNoteNumber()) != deadNotes.end()) return;
                pendingOn = m.getNoteNumber(); pendingVel = m.getVelocity(); waiting = latency;
            }
            else if (m.isNoteOff() && m.getNoteNumber() == note) held = false;
        }

        void render (juce::AudioBuffer<float>& b, int n)
        {
            for (int i = 0; i < n; ++i)
            {
                if (pendingOn >= 0 && --waiting <= 0) { note = pendingOn; vel = pendingVel / 127.0f; held = true; pendingOn = -1; }
                if (note >= 0)
                {
                    env = held ? juce::jmin (1.0f, env + 1.0f / (0.004f * (float) sr)) : env * std::exp (-1.0f / (0.12f * (float) sr));
                    const float f = 440.0f * std::pow (2.0f, (note - 69) / 12.0f);
                    phase += f / (float) sr;
                    if (phase > 1.0f) phase -= 1.0f;
                    const float s = (std::sin (juce::MathConstants<float>::twoPi * phase) * 0.7f
                                     + std::sin (2.0f * juce::MathConstants<float>::twoPi * phase) * 0.2f) * env * vel * 0.6f;
                    b.setSample (0, i, s);
                    b.setSample (1, i, s * 0.95f);
                    if (! held && env < 1.0e-6f) note = -1;
                }
                else { b.setSample (0, i, 0.0f); b.setSample (1, i, 0.0f); }
                const float noise = (rnd.nextFloat() - 0.5f) * 2.0e-4f;
                b.addSample (0, i, noise);
                b.addSample (1, i, noise);
            }
        }
    };

    void setParam (Processor& p, const char* id, float v)
    {
        auto* prm = p.params.getParameter (id);
        prm->setValueNotifyingHost (prm->convertTo0to1 (v));
    }

    // Runs blocks until the recorder stops (simulated time), returns the number of blocks.
    int runSession (Processor& p, FakeSynth& synth, int block, double maxSeconds)
    {
        juce::AudioBuffer<float> buf (2, block);
        juce::MidiBuffer midi;
        int blocks = 0;
        while (blocks * block < (int) (maxSeconds * synth.sr))
        {
            synth.render (buf, block);
            midi.clear();
            p.processBlock (buf, midi);
            for (const auto m : midi) synth.midi (m.getMessage());
            ++blocks;
            if (! p.running()) break;
            if (blocks % 64 == 0) juce::Thread::sleep (1);   // let the writer keep up
        }
        return blocks;
    }

    void waitFor (const std::function<bool()>& done, int ms = 30000)
    {
        const auto end = juce::Time::getMillisecondCounter() + (juce::uint32) ms;
        while (! done() && juce::Time::getMillisecondCounter() < end) juce::Thread::sleep (10);
    }
}

int main()
{
    juce::ScopedJuceInitialiser_GUI init;
    juce::TemporaryFile tmpDir;
    const auto root = tmpDir.getFile();
    root.createDirectory();

    Processor p;
    const double sr = 48000.0;
    const int block = 480;
    p.prepareToPlay (sr, block);
    p.useHostMidi();
    p.setText ("folder", root.getFullPathName());
    p.setText ("synth", "TestSynth");
    p.setText ("patch", "Soft Pad");
    p.setFlag ("mpc", true);
    p.setFlag ("digitakt", true);
    p.setFlag ("kmp", true);
    p.setFlag ("program", true);
    p.setNumber ("bankMsb", 2);
    p.setNumber ("programNumber", 11);
    setParam (p, "lowNote", 48);
    setParam (p, "highNote", 60);
    setParam (p, "step", 4);       // every 6th key: 48, 54, 60
    setParam (p, "layers", 2);
    setParam (p, "minVel", 64);
    setParam (p, "hold", 0.6f);
    setParam (p, "release", 0.6f);
    setParam (p, "gap", 0.1f);

    const auto s = p.setup();
    CHECK (s.plan.step == 6);
    CHECK (plannedTakes (s.plan).size() == 6);
    CHECK (s.instrumentName() == "TestSynth Soft Pad");

    FakeSynth synth;
    synth.sr = sr;
    synth.latency = (int) (0.006 * sr);
    synth.deadNotes = { 60 };   // the top note doesn't sound: 2 silent takes

    // The first program change and the notes come out of the plugin's MIDI output.
    juce::String info;
    CHECK (p.start (false, info) == Processor::StartResult::started);
    {
        juce::AudioBuffer<float> buf (2, block);
        juce::MidiBuffer midi;
        bool sawProgram = false, sawBank = false;
        for (int i = 0; i < (int) (2.0 * sr / block); ++i)
        {
            synth.render (buf, block);
            midi.clear();
            p.processBlock (buf, midi);
            for (const auto m : midi)
            {
                const auto msg = m.getMessage();
                if (msg.isProgramChange()) { sawProgram = msg.getProgramChangeNumber() == 11; }
                if (msg.isController() && msg.getControllerNumber() == 0) sawBank = msg.getControllerValue() == 2;
                synth.midi (msg);
            }
        }
        CHECK (sawProgram);
        CHECK (sawBank);
    }
    runSession (p, synth, block, 60.0);
    CHECK (p.rec().phase() == Recorder::Phase::done);
    CHECK (p.rec().takesRecorded() == 6);
    waitFor ([&] { return p.session().handled() >= 6; });
    CHECK (p.session().handled() == 6);

    const auto st = p.session().statuses();
    CHECK (st.size() == 6);
    int silent = 0;
    for (auto& [k, t] : st)
    {
        if (t.silent) { ++silent; CHECK (k.note == 60); continue; }
        CHECK (! t.clipped);
        CHECK (t.latencyMs > 4.0 && t.latencyMs < 20.0);   // 6 ms synth + up to a block
        CHECK (t.looped);
    }
    CHECK (silent == 2);
    std::printf ("  noise floor %.1f dB\n", p.rec().noiseDb());
    CHECK (p.rec().noiseDb() < -70.0f && p.rec().noiseDb() > -100.0f);

    // Build.
    const int before = p.session().buildCount();
    p.session().requestBuild (p.setup());
    waitFor ([&] { return p.session().buildCount() > before; });
    std::printf ("  %s\n", p.session().message().toRawUTF8());
    CHECK (p.session().message().startsWith ("Built TestSynth Soft Pad: 2 notes"));

    const auto dir = root.getChildFile ("TestSynth Soft Pad");
    const auto sfz = dir.getChildFile ("TestSynth Soft Pad.sfz");
    const auto ds = dir.getChildFile ("TestSynth Soft Pad.dspreset");
    CHECK (sfz.existsAsFile());
    CHECK (ds.existsAsFile());
    const auto sfzText = sfz.loadFileAsString();
    CHECK (sfzText.contains ("pitch_keycenter=48 lokey=0 hikey=50"));
    CHECK (sfzText.contains ("pitch_keycenter=54 lokey=51 hikey=127"));
    CHECK (sfzText.contains ("loop_mode=loop_sustain"));
    CHECK (sfzText.contains ("lovel=65 hivel=127"));
    auto wavs = dir.getChildFile ("Samples").findChildFiles (juce::File::findFiles, false, "*.wav");
    CHECK (wavs.size() == 4);
    CHECK (dir.getChildFile ("Samples").getChildFile ("TestSynth_Soft_Pad_C2_v127.wav").existsAsFile());

    // A sample: 24-bit, root note and loop in the smpl chunk, starts with the sound (latency cut).
    {
        juce::WavAudioFormat wav;
        std::unique_ptr<juce::AudioFormatReader> r (wav.createReaderFor (dir.getChildFile ("Samples").getChildFile ("TestSynth_Soft_Pad_Fs2_v64.wav").createInputStream().release(), true));
        CHECK (r != nullptr);
        if (r != nullptr)
        {
            CHECK (r->bitsPerSample == 24);
            CHECK (r->numChannels == 2);
            CHECK (r->metadataValues.getValue ("MidiUnityNote", "") == "54");
            CHECK (r->metadataValues.getValue ("NumSampleLoops", "0") == "1");
            const int ls = r->metadataValues.getValue ("Loop0Start", "0").getIntValue();
            const int le = r->metadataValues.getValue ("Loop0End", "0").getIntValue();
            CHECK (le > ls && ls > 0 && le < (int) r->lengthInSamples);
            juce::AudioBuffer<float> b (2, 200);
            r->read (&b, 0, 200, 0, true, true);
            CHECK (b.getMagnitude (0, 0, 60) < 0.05f);       // starts from (near) silence
            CHECK (b.getMagnitude (0, 60, 140) > 0.005f);    // and the sound comes within a few ms
            // Keep dynamics: the loudest sample of the instrument peaks at -1 dBFS, this soft one lower.
            juce::AudioBuffer<float> all (2, (int) r->lengthInSamples);
            r->read (&all, 0, (int) r->lengthInSamples, 0, true, true);
            const float peak = all.getMagnitude (0, all.getNumSamples());
            CHECK (peak < 0.7f && peak > 0.2f);
        }
    }

    // MPC and Digitakt.
    const auto mpc = dir.getChildFile ("MPC").getChildFile ("TestSynth Soft Pad");
    CHECK (mpc.getChildFile ("TestSynth Soft Pad.xpm").existsAsFile());
    CHECK (mpc.findChildFiles (juce::File::findFiles, false, "*.wav").size() == 4);

    // Korg KMP/KSF: one KMP, a folder with the same name holding one KSF per note.
    const auto kmpDir = dir.getChildFile ("Korg KMP");
    const auto kmps = kmpDir.findChildFiles (juce::File::findFiles, false, "*.KMP");
    CHECK (kmps.size() == 1);
    if (kmps.size() == 1)
        CHECK (kmpDir.getChildFile (kmps[0].getFileNameWithoutExtension()).findChildFiles (juce::File::findFiles, false, "*.KSF").size() == 2);
    {
        const auto keep = juce::SystemStats::getEnvironmentVariable ("CL0N3_KMP_OUT", {});
        if (keep.isNotEmpty()) kmpDir.copyDirectoryTo (juce::File (keep));
    }
    const auto dt = dir.getChildFile ("Digitakt").getChildFile ("TestSynth Soft Pad");
    auto dtw = dt.findChildFiles (juce::File::findFiles, false, "*.wav");
    CHECK (dtw.size() == 2);
    if (! dtw.isEmpty())
    {
        juce::WavAudioFormat wav;
        std::unique_ptr<juce::AudioFormatReader> r (wav.createReaderFor (dtw[0].createInputStream().release(), true));
        CHECK (r != nullptr && r->sampleRate == 48000.0 && r->bitsPerSample == 16 && r->numChannels == 1);
    }

    // The raw takes stay, so another start has nothing left to record and rebuilds instead.
    CHECK (p.session().missingTakes (p.setup()).empty());
    CHECK (p.start (false, info) == Processor::StartResult::nothingToDo);
    waitFor ([&] { return ! p.session().isBuilding(); });

    // More layers: only the new velocities are recorded.
    setParam (p, "layers", 3);   // 64, 96, 127: 96 is new
    CHECK (p.session().missingTakes (p.setup()).size() == 3);
    // Another hold time: the old takes don't fit, the plugin asks first.
    setParam (p, "hold", 1.2f);
    CHECK (p.start (false, info) == Processor::StartResult::needsConfirm);
    setParam (p, "hold", 0.6f);
    CHECK (p.start (false, info) == Processor::StartResult::started);
    synth.deadNotes.clear();
    runSession (p, synth, block, 60.0);
    CHECK (p.rec().takesRecorded() == 3);
    waitFor ([&] { return p.session().handled() >= 3; });

    // Stop in the middle: the note is released, nothing hangs.
    p.setText ("patch", "Second");
    CHECK (p.start (false, info) == Processor::StartResult::started);
    {
        juce::AudioBuffer<float> buf (2, block);
        juce::MidiBuffer midi;
        for (int i = 0; i < (int) (2.0 * sr / block); ++i)
        {
            synth.render (buf, block);
            midi.clear();
            p.processBlock (buf, midi);
            for (const auto m : midi) synth.midi (m.getMessage());
        }
        p.stop();
        midi.clear();
        p.processBlock (buf, midi);
        bool allOff = false;
        for (const auto m : midi) { synth.midi (m.getMessage()); allOff |= m.getMessage().isAllNotesOff(); }
        CHECK (allOff);
        CHECK (! p.running());
    }

    // For screenshots of a finished session: keep the folder.
    if (auto keep = juce::SystemStats::getEnvironmentVariable ("CL0N3_KEEP", {}); keep.isNotEmpty())
        root.copyDirectoryTo (juce::File (keep));

    p.releaseResources();
    if (fails == 0) std::printf ("ProcessorTest passed.\n");
    return fails == 0 ? 0 : 1;
}
