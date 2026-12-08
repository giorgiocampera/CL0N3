#include "Editor.h"

#if JucePlugin_Build_Standalone
 #include <juce_audio_utils/juce_audio_utils.h>
 #include <juce_audio_plugin_client/Standalone/juce_StandaloneFilterWindow.h>
#endif

namespace cl0n3
{
    using namespace ui;
    namespace col = swtd::colours;

    namespace
    {
        const juce::String dot = juce::String::fromUTF8 ("  \xC2\xB7  ");
        const juce::String ell = juce::String::fromUTF8 ("\xE2\x80\xA6");

        juce::String duration (double seconds)
        {
            const int s = juce::jmax (0, (int) std::ceil (seconds));
            if (s < 60) return juce::String (s) + " s";
            if (s < 3600) return juce::String (s / 60) + " min " + juce::String (s % 60).paddedLeft ('0', 2) + " s";
            return juce::String (s / 3600) + " h " + juce::String ((s % 3600) / 60).paddedLeft ('0', 2) + " min";
        }

        void panel (juce::Graphics& g, juce::Rectangle<int> r) { swtd::drawPanel (g, r.toFloat(), 7.0f); }
    }

    class Editor::Content : public juce::Component
    {
    public:
        Content (Processor& p, Editor& e)
            : proc (p), editor (e),
              channel ("Channel", 1, 16, 1),
              bankMsb ("Bank MSB", -1, 127, -1), bankLsb ("Bank LSB", -1, 127, -1), program ("Program", 1, 128, 1),
              lowNote ("Lowest note", 0, 127, 36), highNote ("Highest note", 0, 127, 96),
              layers ("Velocity layers", 1, 8, 3), minVel ("Softest", 1, 127, 48), rr ("Round robins", 1, 4, 1),
              hold ("Hold", 1, 200, 30), release ("Release (max)", 1, 200, 20), gap ("Gap", 1, 50, 4),
              tail ("Tail cut", -90, -30, -60)
        {
            // ---- Header: MIDI destination
            midiOut.onChange = [this] { pickMidi(); };
            midiOut.setTextWhenNothingSelected ("Pick the port your synth is on");
            midiOut.setTextWhenNoChoicesAvailable ("No MIDI ports found");
            midiOut.setTooltip ("Where the notes go. A MIDI port reaches the synth directly. "
                                "\"DAW\" sends the notes out of this plugin, for DAWs that can route plugin MIDI to an external instrument.");
            addAndMakeVisible (midiOut);
            bind (channel, "channel");
            channel.setTooltip ("The MIDI channel your synth listens on.");
            addAndMakeVisible (channel);
            testBtn.onClick = [this] { proc.testNote(); message = "Test note: C3 for a moment. You should see the meter move."; };
            testBtn.setTooltip ("Plays C3 once, to check the MIDI and audio connection.");
            addAndMakeVisible (testBtn);

            // ---- Source
            for (auto* ed : { &synthEd, &patchEd })
            {
                ed->setFont (text (16.0f));
                ed->setIndents (8, 6);
                ed->setJustification (juce::Justification::centredLeft);
                addAndMakeVisible (*ed);
            }
            synthEd.setTextToShowWhenEmpty ("e.g. Juno-106", col::textOff);
            patchEd.setTextToShowWhenEmpty ("e.g. Warm Pad", col::textOff);
            synthEd.setText (proc.text ("synth"), false);
            patchEd.setText (proc.text ("patch"), false);
            synthEd.onTextChange = [this] { proc.setText ("synth", synthEd.getText()); autoSynth = {}; nameChanged(); };
            patchEd.onTextChange = [this] { proc.setText ("patch", patchEd.getText()); autoPatch = {}; nameChanged(); };

            rigBtn.onClick = [this] { showRig(); };
            rigBtn.setTooltip ("Take port, channel and program from BR41NROD's rig and current song.");
            addAndMakeVisible (rigBtn);

            progBtn.getProperties().set ("led", true);
            progBtn.setClickingTogglesState (false);
            progBtn.onClick = [this] { proc.setFlag ("program", ! proc.flag ("program", false)); programChanged(); };
            progBtn.setTooltip ("Send bank select and a program change before sampling, so the right patch is loaded.");
            addAndMakeVisible (progBtn);
            auto offText = [] (int v) { return v < 0 ? juce::String ("off") : juce::String (v); };
            bankMsb.textFromValue = offText;
            bankLsb.textFromValue = offText;
            bankMsb.setValue (proc.number ("bankMsb", -1));
            bankLsb.setValue (proc.number ("bankLsb", -1));
            program.setValue (proc.number ("programNumber", 0) + 1);
            bankMsb.onChange = [this] (int v) { proc.setNumber ("bankMsb", v); programChanged(); };
            bankLsb.onChange = [this] (int v) { proc.setNumber ("bankLsb", v); programChanged(); };
            program.onChange = [this] (int v) { proc.setNumber ("programNumber", v - 1); programChanged(); };
            bankMsb.setTooltip ("Bank select MSB (CC 0). \"off\" sends none.");
            bankLsb.setTooltip ("Bank select LSB (CC 32). \"off\" sends none.");
            program.setTooltip ("Program number as most synths show it (1-128).");
            for (auto* s : { &bankMsb, &bankLsb, &program }) addAndMakeVisible (*s);

            addAndMakeVisible (meter);
            for (auto* b : { &monitorBtn, &stereoBtn, &loopBtn, &sfzBtn, &dsBtn, &mpcBtn, &dtBtn, &kmpBtn })
            {
                b->getProperties().set ("led", true);
                b->setClickingTogglesState (false);
                addAndMakeVisible (*b);
            }
            toggleParam (monitorBtn, "monitor");
            toggleParam (stereoBtn, "stereo");
            toggleParam (loopBtn, "loop");
            monitorBtn.setTooltip ("Hear the synth through the plugin.");
            stereoBtn.setTooltip ("Record and save in stereo. Off: mono samples (half the size).");
            loopBtn.setTooltip ("Find a seamless loop in the held part of every note, so notes can be held longer than recorded.");
            toggleFlag (sfzBtn, "sfz", true);
            toggleFlag (dsBtn, "decent", true);
            toggleFlag (mpcBtn, "mpc", false);
            toggleFlag (dtBtn, "digitakt", false);
            toggleFlag (kmpBtn, "kmp", false);
            sfzBtn.setTooltip ("SFZ: plays in sforzando, Sitala, TAL-Sampler, Bitwig, Logic's Sampler (import) and many more.");
            dsBtn.setTooltip ("Decent Sampler preset (free player) with attack, release, tone and reverb knobs.");
            mpcBtn.setTooltip ("MPC keygroup program (.xpm) with its samples, up to 4 velocity layers.");
            dtBtn.setTooltip ("Digitakt: one 48 kHz 16-bit mono sample per note (loudest layer), ready for Elektron Transfer.");
            kmpBtn.setTooltip ("Korg KMP/KSF multisample for Kronos, Nautilus, Triton, M3: mono 16-bit, one sample per note (loudest layer), with loop.");

            // ---- Sampling
            static const char* noteNames[] = { "C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B" };
            auto noteText = [] (int v) { return juce::String (noteNames[v % 12]) + juce::String (v / 12 - 2) + "  (" + juce::String (v) + ")"; };
            lowNote.textFromValue = noteText;
            highNote.textFromValue = noteText;
            lowNote.bigStep = highNote.bigStep = 12;
            lowNote.setTooltip ("Middle C = C3 (60). Shift-click: octave steps.");
            highNote.setTooltip ("Middle C = C3 (60). Shift-click: octave steps.");
            bind (lowNote, "lowNote");
            bind (highNote, "highNote");
            bind (layers, "layers");
            bind (minVel, "minVel");
            bind (rr, "rr");
            minVel.setTooltip ("Velocity of the softest layer. The loudest is always 127.");
            rr.setTooltip ("Takes of the same note and velocity; the sampler alternates between them (good for analog drift and noisy sounds).");
            auto secs = [] (int v) { return juce::String (v / 10.0, 1) + " s"; };
            hold.textFromValue = release.textFromValue = gap.textFromValue = secs;
            bindTenths (hold, "hold");
            bindTenths (release, "release");
            bindTenths (gap, "gap");
            hold.setTooltip ("How long each note is held. Longer = longer sustain in the sample (or a better loop).");
            release.setTooltip ("Longest tail recorded after the note-off. Recording stops earlier when it's quiet.");
            gap.setTooltip ("At least this much silence between notes.");
            for (auto* s : { &lowNote, &highNote, &layers, &minVel, &rr, &hold, &release, &gap }) addAndMakeVisible (*s);

            stepBox.addItemList ({ "Every key", "Every 2nd key", "Every 3rd key", "Every 4th key", "Every 6th key", "Every octave" }, 1);
            stepBox.onChange = [this] { setParam ("step", (float) (stepBox.getSelectedId() - 1)); };
            hostMenuOnRightClick (stepBox, "step");
            addAndMakeVisible (stepBox);
            addAndMakeVisible (keys);

            // ---- Instrument
            normBox.addItemList ({ "Keep dynamics", "Each sample", "Off" }, 1);
            normBox.onChange = [this] { setParam ("normalize", (float) (normBox.getSelectedId() - 1)); };
            normBox.setTooltip ("Keep dynamics: one gain for the whole instrument, soft layers stay soft. Each sample: every sample as loud as possible.");
            hostMenuOnRightClick (normBox, "normalize");
            addAndMakeVisible (normBox);
            tail.textFromValue = [] (int v) { return juce::String (v) + " dB"; };
            bind (tail, "tail");
            tail.setTooltip ("The tail ends where it falls this far below the peak (or into the noise floor, whichever comes first).");
            addAndMakeVisible (tail);

            folderBtn.onClick = [this] { chooseFolder(); };
            folderBtn.getProperties().set ("plainText", true);
            folderBtn.setTooltip ("Where instruments are saved. Each one gets its own folder, named after synth and patch.");
            addAndMakeVisible (folderBtn);
            buildBtn.onClick = [this] { proc.build(); message = {}; };
            buildBtn.setTooltip ("Build the instrument from the recorded takes again (after changing formats, loop or normalize).");
            addAndMakeVisible (buildBtn);
            openBtn.onClick = [this]
            {
                auto f = proc.setup().sessionFolder();
                if (! f.isDirectory()) f = f.getParentDirectory();
                if (f.isDirectory()) f.revealToUser();
                else message = "Nothing saved yet.";
            };
            addAndMakeVisible (openBtn);

            // ---- Takes
            grid.onSelect = [this] (const TakeKey& k) { selected = k; hasSelection = true; showSelected(); };
            grid.onRetake = [this] (const TakeKey& k) { proc.retake (k); hasSelection = false; };
            addAndMakeVisible (grid);
            addAndMakeVisible (wave);
            startBtn.getProperties().set ("big", 20.0f);
            startBtn.getProperties().set ("solid", true);
            startBtn.onClick = [this] { startStop(); };
            addAndMakeVisible (startBtn);

            refreshDevices();
            refresh (true);
            proc.session().loadFolder (proc.setup());
        }

       #if CL0N3_SELFTEST
        // Test builds: point the window at a finished session and select a take (for screenshots).
        void selftest (int tick)
        {
            auto env = [] (const char* k) { return juce::SystemStats::getEnvironmentVariable (k, {}); };
            if (env ("CL0N3_SNAP_FOLDER").isEmpty()) return;
            if (tick == 2)
            {
                proc.setText ("folder", env ("CL0N3_SNAP_FOLDER"));
                synthEd.setText (env ("CL0N3_SNAP_SYNTH"), true);
                patchEd.setText (env ("CL0N3_SNAP_PATCH"), true);
                for (auto kv : juce::StringArray::fromTokens (env ("CL0N3_SNAP_PARAMS"), ",", {}))
                    setParam (kv.upToFirstOccurrenceOf ("=", false, false).toRawUTF8(), kv.fromFirstOccurrenceOf ("=", false, false).getFloatValue());
                proc.setFlag ("mpc", true);
                proc.session().loadFolder (proc.setup());
                nameChanged();
            }
            if (tick == 6 && env ("CL0N3_SNAP_SELECT").isNotEmpty())
            {
                auto t = juce::StringArray::fromTokens (env ("CL0N3_SNAP_SELECT"), ",", {});
                selected = { t[0].getIntValue(), t[1].getIntValue(), t[2].getIntValue() };
                hasSelection = true;
                const auto all = plannedTakes (proc.setup().plan);
                for (int i = 0; i < (int) all.size(); ++i)
                    if (all[(size_t) i].note == selected.note && all[(size_t) i].velocity == selected.velocity && all[(size_t) i].rr == selected.rr) grid.selected = i;
                showSelected();
                message = {};
            }
        }
        // Test builds: the film for the homepage. A simulated synth answers; the window records itself.
        void film (int frame, int fps)
        {
            const double t = frame / (double) fps;
            auto at = [&] (double s) { return frame == (int) std::lround (s * fps); };
            if (frame == 0)
            {
                filmMode = true;
                proc.setText ("folder", juce::SystemStats::getEnvironmentVariable ("CL0N3_FILM_FOLDER", "/tmp/cl0n3-film"));
                for (auto kv : { std::pair<const char*, float> { "lowNote", 48 }, { "highNote", 72 }, { "step", 4 }, { "layers", 3 }, { "minVel", 48 },
                                 { "hold", 0.45f }, { "release", 0.45f }, { "gap", 0.05f }, { "channel", 3 }, { "loop", 1 }, { "rr", 1 } })
                    setParam (kv.first, kv.second);
                proc.setFlag ("mpc", true);
                proc.startDemo();
                refresh (true);
                midiOut.setText ("Juno-106  (USB MIDI 1)", juce::dontSendNotification);
            }
            if (at (0.5)) synthEd.setText ("Juno-106", true);
            if (at (1.0)) patchEd.setText ("Warm Pad", true);
            if (at (1.4)) midiOut.setText ("Juno-106  (USB MIDI 1)", juce::dontSendNotification);
            if (at (1.8)) startStop();
            if (t > 2.0 && ! proc.running() && ! proc.session().isBuilding() && proc.session().buildCount() > 0 && filmSelectAt < 0)
                filmSelectAt = frame + fps / 2;
            if (frame == filmSelectAt)
            {
                const TakeKey k { 60, 95, 0 };
                grid.onSelect (k);
                const auto all = plannedTakes (proc.setup().plan);
                for (int i = 0; i < (int) all.size(); ++i)
                    if (all[(size_t) i].note == 60 && all[(size_t) i].velocity == 88) { selected = { 60, 88, 0 }; grid.selected = i; showSelected(); }
            }
        }
        int filmSelectAt = -1;
       #endif

        // ---- Section zoom: the four panels, zoomed by clicking their names.
        std::vector<szoom::Section> sections() const
        {
            std::vector<szoom::Section> s;
            for (auto& [area, title] : titles())
                s.push_back ({ area.toFloat(), szoom::tabFor (swtd::upper (title), label (14.0f), (float) area.getX() + 14.0f, (float) area.getY() + 8.0f, 20.0f) });
            return s;
        }

        std::vector<std::pair<juce::Rectangle<int>, juce::String>> titles() const
        {
            return { { sourcePanel, "Source" }, { samplingPanel, "Sampling" }, { instrumentPanel, "Instrument" }, { takesPanel, "Takes" } };
        }

        void refresh (bool full = false)
        {
            auto raw = [this] (const char* id) { return proc.params.getRawParameterValue (id)->load(); };
            for (auto& [s, id, k] : bound) s->setValue ((int) std::lround (raw (id) * k));
            stepBox.setSelectedId ((int) raw ("step") + 1, juce::dontSendNotification);
            normBox.setSelectedId ((int) raw ("normalize") + 1, juce::dontSendNotification);
            for (auto& [b, id] : paramToggles) b->setToggleState (raw (id) > 0.5f, juce::dontSendNotification);
            for (auto& [b, key, def] : flagToggles) b->setToggleState (proc.flag (key, def), juce::dontSendNotification);
            progBtn.setToggleState (proc.flag ("program", false), juce::dontSendNotification);
            for (auto* s : { &bankMsb, &bankLsb, &program }) s->setEnabled (proc.flag ("program", false));

            const bool running = proc.running();
            startBtn.setButtonText (running ? "Stop" : (missingCount > 0 && missingCount < plannedCount ? "Go on" : "Start"));
            startBtn.getProperties().set ("danger", running);
            for (juce::Component* c : std::initializer_list<juce::Component*> { &lowNote, &highNote, &stepBox, &layers, &minVel, &rr, &hold, &release,
                                                                               &midiOut, &channel, &stereoBtn, &synthEd, &patchEd, &rigBtn, &progBtn, &testBtn })
                c->setEnabled (! running);
            buildBtn.setEnabled (! running && ! proc.session().isBuilding());

            const auto s = proc.setup();
            grid.setPlan (s.plan);
            keys.setNotes (plannedNotes (s.plan));

            // Folder line.
            const auto folder = s.sessionFolder();
            folderBtn.setButtonText (folder.getParentDirectory().getFullPathName() + juce::File::getSeparatorString() + folder.getFileName());

            // Status of the takes, the meter, the live take.
            const auto st = proc.session().statuses();
            pulse = (pulse + 0.09f);
            if (pulse > 1.0f) pulse -= 2.0f;
            const int recIndex = running && proc.rec().phase() != Recorder::Phase::noise ? proc.rec().currentPlanIndex() : -1;
            grid.setStatus (st, recIndex, std::abs (pulse));
            meter.push (proc.rec().inputPeak(), proc.rec().noiseDb(), proc.rec().noiseDb() > -119.0f && seenNoise);

            const int built = proc.session().buildCount();
            const int handled = proc.session().handled();
            if (handled != lastHandled)
            {
                lastHandled = handled;
                if (! hasSelection)
                {
                    auto ov = proc.session().overview();
                    auto it = st.find (ov.key);
                    wave.setOverview (ov, it != st.end() ? &it->second : nullptr);
                }
            }
            if (full && ! st.empty() && ! hasSelection) wave.setOverview ({}, nullptr);
            wave.setLive (proc.rec().phaseProgress(), running && (proc.rec().phase() == Recorder::Phase::hold || proc.rec().phase() == Recorder::Phase::release));
            if (built != lastBuilt) { lastBuilt = built; message = {}; }

            if (++slowTick % 10 == 0 || full) slowRefresh (s);
            updateStatus (s, st);
            repaint (statusArea);
            repaint (summaryArea);
        }

        void paint (juce::Graphics& g) override
        {
            g.fillAll (col::background);

            // Header
            g.setColour (col::chrome);
            g.fillRect (headerArea);
            g.setColour (col::border);
            g.fillRect (headerArea.withTop (headerArea.getBottom() - 1));
            g.setColour (col::brand);
            g.setFont (label (11.5f).withExtraKerningFactor (0.3f));
            g.drawText ("SWTD AUDIO", 22, 13, 200, 14, juce::Justification::centredLeft);
            g.setColour (col::text);
            g.setFont (bold (29.0f).withExtraKerningFactor (0.06f));
            g.drawText ("CL0N3", 20, 28, 120, 32, juce::Justification::centredLeft);
            g.setColour (col::textMuted);
            g.setFont (text (14.5f));
            g.drawText ("your hardware as a sample instrument", 124, 36, 300, 22, juce::Justification::centredLeft);
            g.setColour (col::textOff);
            g.setFont (mono (12.0f));
            g.drawText ("v" JucePlugin_VersionString, 124, 15, 80, 14, juce::Justification::centredLeft);
            drawLabel (g, "Send MIDI to", midiOut.getBounds().translated (0, -21).withHeight (18));
            if (! proc.toHost() && proc.midiPortName().isNotEmpty() && ! proc.midiPortOpen() && ! proc.running())
            {
                g.setColour (col::warn);
                g.setFont (text (12.5f));
                g.drawText ("not open", midiOut.getBounds().translated (0, -21).withHeight (18), juce::Justification::centredRight);
            }

            for (auto& [r, title] : titles())
            {
                panel (g, r);
                drawLabel (g, title, { r.getX() + 14, r.getY() + 8, 160, 20 }, juce::Justification::centredLeft, col::textMuted);
            }

            // Source
            drawLabel (g, "Synth", synthEd.getBounds().translated (0, -22).withHeight (20));
            drawLabel (g, "Patch", patchEd.getBounds().translated (0, -22).withHeight (20));
            drawLabel (g, "Input", inputLabel);
            {
                g.setFont (mono (12.5f));
                g.setColour (col::textMuted);
                juce::String s;
                if (! proc.hasAudioInput()) { s = "no signal yet"; g.setColour (col::warn); }
                else if (seenNoise && proc.rec().noiseDb() > -119.0f) s = "noise floor " + juce::String (proc.rec().noiseDb(), 1) + " dB";
                g.drawText (s, inputLabel, juce::Justification::centredRight);
            }

            // Sampling summary
            {
                const auto s = proc.setup();
                const int n = (int) plannedNotes (s.plan).size(), v = (int) plannedVelocities (s.plan).size();
                const int total = (int) plannedTakes (s.plan).size();
                auto r = summaryArea;
                g.setColour (col::text);
                g.setFont (semi (17.0f));
                juce::String line = juce::String (n) + (n == 1 ? " note" : " notes");
                if (v > 1) line << juce::String::fromUTF8 (" \xC3\x97 ") << v << " layers";
                if (s.plan.roundRobins > 1) line << juce::String::fromUTF8 (" \xC3\x97 ") << s.plan.roundRobins << " round robins";
                line << " = " << total << (total == 1 ? " take" : " takes");
                g.drawFittedText (line, r.removeFromTop (24), juce::Justification::centredLeft, 1, 0.8f);
                g.setColour (col::textMuted);
                g.setFont (text (14.5f));
                const double typical = total * (s.plan.holdSec + s.plan.releaseSec * 0.6 + s.plan.gapSec + 0.1) + 1.6;
                juce::String l2 = "about " + duration (typical) + ", at most " + duration (estimatedSeconds (s.plan));
                if (missingCount > 0 && missingCount < total) l2 << dot << (total - missingCount) << " already recorded";
                g.drawFittedText (l2, r.removeFromTop (22), juce::Justification::centredLeft, 1, 0.8f);
            }

            // Instrument
            drawLabel (g, "Formats", formatsLabel);
            drawLabel (g, "Normalize", normBox.getBounds().translated (0, -21).withHeight (18));
            drawLabel (g, "Save in", folderBtn.getBounds().translated (0, -21).withHeight (18));
            drawLabel (g, "Step", stepBox.getBounds().translated (0, -21).withHeight (18));

            // Takes legend
            {
                auto r = legendArea;
                auto item = [&] (juce::Colour fill, juce::Colour edge, const juce::String& t, bool dotMark = false)
                {
                    auto sw = r.removeFromLeft (14).withSizeKeepingCentre (12, 12).toFloat();
                    g.setColour (fill);
                    g.fillRoundedRectangle (sw, 2.0f);
                    g.setColour (edge);
                    g.drawRoundedRectangle (sw, 2.0f, 1.0f);
                    if (dotMark) { g.setColour (c::lavSoft); g.fillEllipse (juce::Rectangle<float> (4, 4).withCentre (sw.getCentre())); }
                    r.removeFromLeft (6);
                    g.setColour (col::textMuted);
                    g.setFont (text (13.0f));
                    const int w = juce::GlyphArrangement::getStringWidthInt (text (13.0f), t) + 16;
                    g.drawText (t, r.removeFromLeft (w), juce::Justification::centredLeft);
                };
                item (col::key, col::border, "to do");
                item (c::lavDim, c::lavEdge, "recorded");
                item (c::lavWell, c::lavEdge, "loop", true);
                item (col::well, col::textOff, "silent");
                item (col::dangerWell, col::danger, "clipped");
            }

            // Status
            {
                auto r = statusArea;
                g.setColour (statusColour);
                g.setFont (semi (17.0f));
                g.drawFittedText (status1, r.removeFromTop (26), juce::Justification::centredLeft, 1, 0.8f);
                g.setColour (col::textMuted);
                g.setFont (text (14.0f));
                g.drawFittedText (status2, r.removeFromTop (22), juce::Justification::centredLeft, 1, 0.8f);
                auto bar = r.removeFromTop (12).withTrimmedTop (4).toFloat();
                g.setColour (col::inset);
                g.fillRoundedRectangle (bar, 3.0f);
                if (progress > 0.0f)
                {
                    g.setColour (c::lav);
                    g.fillRoundedRectangle (bar.withWidth (juce::jmax (6.0f, bar.getWidth() * progress)), 3.0f);
                }
            }

            // Maker tag
            g.setColour (col::textOff);
            g.setFont (label (10.5f).withExtraKerningFactor (0.3f));
            g.drawText ("SWTDR34MZ", baseW - 140, baseH - 15, 124, 13, juce::Justification::centredRight);
        }

        void resized() override
        {
            headerArea = { 0, 0, baseW, 72 };
            midiOut.setBounds (540, 32, 330, 30);
            channel.setBounds (884, 12, 116, 50);
            testBtn.setBounds (1014, 32, 170, 30);

            sourcePanel = { 16, 84, 372, 376 };
            samplingPanel = { 400, 84, 404, 376 };
            instrumentPanel = { 816, 84, 368, 376 };
            takesPanel = { 16, 472, 1168, 312 };

            // Source
            {
                const int x = 32, w = 340;
                rigBtn.setBounds (x + w - 132, 118, 132, 24);
                synthEd.setBounds (x, 146, w, 32);
                patchEd.setBounds (x, 208, w, 32);
                progBtn.setBounds (x, 252, 190, 28);
                bankMsb.setBounds (x, 288, 104, 50);
                bankLsb.setBounds (x + 118, 288, 104, 50);
                program.setBounds (x + 236, 288, 104, 50);
                inputLabel = { x, 350, w, 18 };
                meter.setBounds (x, 372, w, 30);
                monitorBtn.setBounds (x, 414, 164, 30);
                stereoBtn.setBounds (x + 176, 414, 164, 30);
            }
            // Sampling
            {
                const int x = 416, w = 372, cw = 116, gapX = 12;
                lowNote.setBounds (x, 118, cw, 52);
                highNote.setBounds (x + cw + gapX, 118, cw, 52);
                stepBox.setBounds (x + 2 * (cw + gapX), 140, cw, 30);
                layers.setBounds (x, 182, cw, 52);
                minVel.setBounds (x + cw + gapX, 182, cw, 52);
                rr.setBounds (x + 2 * (cw + gapX), 182, cw, 52);
                hold.setBounds (x, 246, cw, 52);
                release.setBounds (x + cw + gapX, 246, cw, 52);
                gap.setBounds (x + 2 * (cw + gapX), 246, cw, 52);
                keys.setBounds (x, 314, w, 46);
                summaryArea = { x, 370, w, 50 };
            }
            // Instrument
            {
                const int x = 832, w = 336, half = (w - 8) / 2;
                formatsLabel = { x, 116, w, 18 };
                sfzBtn.setBounds (x, 138, half, 30);
                dsBtn.setBounds (x + half + 8, 138, half, 30);
                mpcBtn.setBounds (x, 174, half, 30);
                dtBtn.setBounds (x + half + 8, 174, half, 30);
                kmpBtn.setBounds (x, 210, half, 30);
                normBox.setBounds (x, 252, half, 30);
                tail.setBounds (x + half + 8, 230, half, 52);
                loopBtn.setBounds (x, 292, w, 30);
                folderBtn.setBounds (x, 342, w, 30);
                buildBtn.setBounds (x, 386, 212, 38);
                openBtn.setBounds (x + 220, 386, w - 220, 38);
            }
            // Takes
            legendArea = { 120, 480, 640, 20 };
            grid.setBounds (30, 506, 736, 196);
            wave.setBounds (780, 506, 390, 196);
            startBtn.setBounds (30, 716, 210, 56);
            statusArea = { 258, 712, 912, 64 };
        }

    private:
        // ---- Bindings
        struct Bound { Stepper* s; const char* id; float k; };
        std::vector<Bound> bound;
        std::vector<std::pair<juce::TextButton*, const char*>> paramToggles;
        std::vector<std::tuple<juce::TextButton*, juce::String, bool>> flagToggles;

        void setParam (const char* id, float value)
        {
            if (auto* prm = proc.params.getParameter (id))
                prm->setValueNotifyingHost (prm->convertTo0to1 (value));
        }

        void bind (Stepper& s, const char* id, float k = 1.0f)
        {
            bound.push_back ({ &s, id, k });
            s.onChange = [this, id, k] (int v) { setParam (id, (float) v / k); };
            s.onRightClick = [this, id] { hostMenu (id); };
        }
        void bindTenths (Stepper& s, const char* id) { bind (s, id, 10.0f); }

        void toggleParam (juce::TextButton& b, const char* id)
        {
            paramToggles.push_back ({ &b, id });
            b.onClick = [this, &b, id] { setParam (id, b.getToggleState() ? 0.0f : 1.0f); };
            hostMenuOnRightClick (b, id);
        }

        void toggleFlag (juce::TextButton& b, const juce::String& key, bool def)
        {
            flagToggles.push_back ({ &b, key, def });
            b.onClick = [this, key, def] { proc.setFlag (key, ! proc.flag (key, def)); };
        }

        void hostMenu (const juce::String& id)
        {
            auto* ctx = editor.getHostContext();
            auto* prm = proc.params.getParameter (id);
            if (ctx == nullptr || prm == nullptr) return;
            if (auto menu = ctx->getContextMenuForParameter (prm))
                menu->showNativeMenu (editor.getMouseXYRelative());
        }

        struct RightClick : juce::MouseListener
        {
            std::function<void()> fn;
            void mouseDown (const juce::MouseEvent& e) override { if (e.mods.isPopupMenu() && fn) fn(); }
        };
        juce::OwnedArray<RightClick> rightClicks;
        void hostMenuOnRightClick (juce::Component& c, const juce::String& id)
        {
            auto* r = rightClicks.add (new RightClick());
            r->fn = [this, id] { hostMenu (id); };
            c.addMouseListener (r, false);
        }

        // ---- MIDI destination
        void refreshDevices()
        {
            const auto devs = proc.midiOutputs();
            if (devs == devices && midiOut.getNumItems() > 0) { selectCurrentDevice(); return; }
            devices = devs;
            midiOut.clear (juce::dontSendNotification);
            if (! proc.isStandalone()) midiOut.addItem ("DAW (out of this plugin)", 1);
            for (int i = 0; i < devices.size(); ++i) midiOut.addItem (devices[i].name, i + 10);
            selectCurrentDevice();
        }

        void selectCurrentDevice()
        {
            int sel = 0;
            if (proc.toHost() && ! proc.isStandalone()) sel = 1;
            else
                for (int i = 0; i < devices.size(); ++i)
                    if (devices[i].identifier == proc.text ("midiOutId") || devices[i].name == proc.midiPortName()) { sel = i + 10; break; }
            if (sel == 0 && proc.midiPortName().isNotEmpty())
                midiOut.setText (proc.midiPortName() + " (not connected)", juce::dontSendNotification);
            else midiOut.setSelectedId (sel, juce::dontSendNotification);
        }

        void pickMidi()
        {
            const int id = midiOut.getSelectedId();
            if (id == 1) { proc.useHostMidi(); message = "The notes go out of the plugin: route its MIDI output to your synth in the DAW."; }
            else if (id >= 10 && id - 10 < devices.size())
            {
                const auto& d = devices[id - 10];
                if (proc.useMidiPort (d.identifier, d.name)) message = {};
                else message = "Could not open " + d.name + ". If your DAW uses this port, switch it off there (on Windows a port works in one app at a time).";
                if (synthEd.getText().isEmpty() || synthEd.getText() == autoSynth)
                {
                    synthEd.setText (d.name, juce::dontSendNotification);
                    proc.setText ("synth", d.name);
                    autoSynth = d.name;
                }
            }
            repaint();
        }

        // ---- BR41NROD
        void showRig()
        {
            const auto rig = proc.rig();
            juce::PopupMenu m;
            m.addSectionHeader ("BR41NROD rig");
            if (rig.empty())
                m.addItem (-1, "No BR41NROD setlist found on this computer", false);
            for (int i = 0; i < (int) rig.size(); ++i)
            {
                auto t = rig[(size_t) i].port + dot + "ch " + juce::String (rig[(size_t) i].channel);
                if (rig[(size_t) i].program >= 0) t << dot << "program " << (rig[(size_t) i].program + 1);
                m.addItem (i + 1, t);
            }
            m.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (&rigBtn), [this, rig] (int r)
            {
                if (r <= 0 || r > (int) rig.size()) return;
                const auto& d = rig[(size_t) r - 1];
                for (int i = 0; i < devices.size(); ++i)
                    if (devices[i].name == d.port)
                    {
                        midiOut.setSelectedId (i + 10, juce::dontSendNotification);
                        if (! proc.useMidiPort (devices[i].identifier, devices[i].name))
                            message = "Could not open " + d.port + ". Is BR41NROD using it? Close BR41NROD while sampling (on Windows a port works in one app at a time).";
                    }
                setParam ("channel", (float) d.channel);
                if (synthEd.getText().isEmpty() || synthEd.getText() == autoSynth)
                {
                    synthEd.setText (d.port, juce::dontSendNotification);
                    proc.setText ("synth", d.port);
                    autoSynth = d.port;
                }
                if (d.program >= 0)
                {
                    proc.setFlag ("program", true);
                    proc.setNumber ("bankMsb", d.bankMsb);
                    proc.setNumber ("bankLsb", d.bankLsb);
                    proc.setNumber ("programNumber", d.program);
                    bankMsb.setValue (d.bankMsb);
                    bankLsb.setValue (d.bankLsb);
                    program.setValue (d.program + 1);
                    programChanged();
                }
                nameChanged();
            });
        }

        void programChanged()
        {
            const auto name = proc.patchNameFromLibrarian();
            if (name.isNotEmpty() && (patchEd.getText().isEmpty() || patchEd.getText() == autoPatch))
            {
                patchEd.setText (name, juce::dontSendNotification);
                proc.setText ("patch", name);
                autoPatch = name;
                nameChanged();
            }
        }

        void nameChanged()
        {
            hasSelection = false;
            proc.session().loadFolder (proc.setup());
            slowRefresh (proc.setup());
        }

        // ---- Folder
        void chooseFolder()
        {
            auto start = proc.setup().sessionFolder().getParentDirectory();
            chooser = std::make_unique<juce::FileChooser> ("Where to save instruments", start);
            chooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectDirectories,
                                  [this] (const juce::FileChooser& fc)
                                  {
                                      auto f = fc.getResult();
                                      if (f == juce::File() || ! f.isDirectory()) return;
                                      proc.setText ("folder", f.getFullPathName());
                                      nameChanged();
                                  });
        }

        // ---- Start / stop
        void startStop()
        {
            if (proc.running()) { proc.stop(); message = "Stopped. Start again to go on where it stopped."; return; }
            juce::String info;
            const auto r = proc.start (false, info);
            if (r == Processor::StartResult::needsConfirm)
            {
                auto opts = juce::MessageBoxOptions::makeOptionsOkCancel (juce::MessageBoxIconType::QuestionIcon, "Start over?", info, "Start over", "Cancel", this);
                juce::AlertWindow::showAsync (opts, [this] (int result)
                {
                    if (result != 1) return;
                    juce::String i2;
                    proc.start (true, i2);
                    message = i2;
                });
                return;
            }
            message = info;
            hasSelection = false;
        }

        void showSelected()
        {
            const auto st = proc.session().statuses();
            auto ov = proc.session().overview (&selected);
            auto it = st.find (selected);
            if (! ov.valid && it != st.end()) ov = proc.session().loadOverview (selected, proc.setup());
            wave.setOverview (ov, it != st.end() ? &it->second : nullptr);
        }

        // Things that need a disk read: done a few times a second only.
        void slowRefresh (const Setup& s)
        {
            plannedCount = (int) plannedTakes (s.plan).size();
            missingCount = (int) proc.session().missingTakes (s).size();
            if ((proc.isStandalone() || ! proc.toHost()) && ! filmMode) refreshDevices();
        }

        void updateStatus (const Setup& s, const std::map<TakeKey, TakeStatus>& st)
        {
            juce::ignoreUnused (st);
            auto& rec = proc.rec();
            const auto ph = rec.phase();
            statusColour = col::text;
            progress = 0.0f;
            if (proc.running())
            {
                if (ph == Recorder::Phase::noise) seenNoise = false;
                const int done = rec.takesRecorded(), total = rec.takesTotal();
                progress = total > 0 ? ((float) done + juce::jlimit (0.0f, 1.0f, rec.phaseProgress())) / (float) total : 0.0f;
                const int i = rec.currentListIndex();
                juce::String what;
                if (ph == Recorder::Phase::noise) what = "Listening to the noise floor " + ell + " (keep the synth quiet)";
                else if (ph == Recorder::Phase::program) what = "Program change sent, waiting for the synth " + ell;
                else if (juce::isPositiveAndBelow (i, (int) rec.config().takes.size()))
                {
                    const auto& t = rec.config().takes[(size_t) i];
                    what = juce::String (noteName (t.note)) + "   velocity " + juce::String (t.velocity);
                    if (s.plan.roundRobins > 1) what << "   round robin " << (t.rr + 1);
                    if (ph == Recorder::Phase::gap) what << "   (waiting for silence)";
                }
                status1 = what;
                const double left = (total - done) * (s.plan.holdSec + s.plan.releaseSec * 0.6 + s.plan.gapSec + 0.1);
                status2 = "Take " + juce::String (juce::jmin (done + 1, total)) + " of " + juce::String (total) + dot + "about " + duration (left) + " left";
                if (! proc.hasAudioInput()) { status2 = "No audio is coming in. Is the synth's output on this track's input (monitoring on)?"; statusColour = col::warn; }
                if (ph != Recorder::Phase::noise) seenNoise = true;
                return;
            }

            if (proc.session().isBuilding())
            {
                status1 = proc.session().message();
                status2 = "Writing the samples and instrument files" + ell;
                progress = 1.0f;
                return;
            }

            const auto sessMsg = proc.session().message();
            if (ph == Recorder::Phase::done || ph == Recorder::Phase::aborted || sessMsg.isNotEmpty())
            {
                status1 = sessMsg.isNotEmpty() ? sessMsg : juce::String (ph == Recorder::Phase::aborted ? "Stopped." : "Done.");
                status2 = message.isNotEmpty() ? message : proc.setup().sessionFolder().getFullPathName();
                if (sessMsg.startsWith ("Built")) statusColour = c::lavSoft;
                if (sessMsg.contains ("silent") || sessMsg.contains ("Could not")) statusColour = col::warn;
                return;
            }

            if (missingCount > 0 && missingCount < plannedCount)
                status1 = juce::String (plannedCount - missingCount) + " of " + juce::String (plannedCount) + " takes recorded. GO ON records the rest.";
            else if (missingCount == 0 && plannedCount > 0)
                status1 = "Every take is recorded. BUILD INSTRUMENT writes it again with the current formats.";
            else
                status1 = "Pick the MIDI port and channel, check with TEST NOTE, then START.";
            status2 = message.isNotEmpty() ? message
                                           : (proc.isStandalone() ? juce::String ("Audio input: Options > Audio/MIDI settings. Turn on the input your synth is plugged into.")
                                                                  : juce::String ("CL0N3 records what comes into its track: put it on the track your synth is plugged into, monitoring on."));
        }

        Processor& proc;
        Editor& editor;

        juce::ComboBox midiOut, stepBox, normBox;
        Stepper channel, bankMsb, bankLsb, program, lowNote, highNote, layers, minVel, rr, hold, release, gap, tail;
        juce::TextButton testBtn { "Test note (C3)" }, rigBtn { "From BR41NROD" }, progBtn { "Program change" },
                         monitorBtn { "Monitor" }, stereoBtn { "Stereo" }, loopBtn { "Loop sustain" },
                         sfzBtn { "SFZ" }, dsBtn { "Decent Sampler" }, mpcBtn { "MPC keygroup" }, dtBtn { "Digitakt" }, kmpBtn { "Korg KMP/KSF" },
                         folderBtn, buildBtn { "Build instrument" }, openBtn { "Open folder" }, startBtn { "Start" };
        juce::TextEditor synthEd, patchEd;
        Meter meter;
        KeyStrip keys;
        TakeGrid grid;
        WaveView wave;
        std::unique_ptr<juce::FileChooser> chooser;
        juce::Array<juce::MidiDeviceInfo> devices;

        juce::Rectangle<int> headerArea, sourcePanel, samplingPanel, instrumentPanel, takesPanel;
        juce::Rectangle<int> inputLabel, summaryArea, formatsLabel, legendArea, statusArea;
        juce::String message, status1, status2, autoSynth, autoPatch;
        juce::Colour statusColour = col::text;
        float progress = 0.0f, pulse = 0.0f;
        int lastHandled = -1, lastBuilt = -1, slowTick = 0, missingCount = 0, plannedCount = 0;
        bool seenNoise = true, hasSelection = false, filmMode = false;
        TakeKey selected;
    };

    // ---------------------------------------------------------------------------------------------
    Editor::Editor (Processor& p) : AudioProcessorEditor (p), proc (p)
    {
        setLookAndFeel (&look);

        juce::PropertiesFile::Options o;
        o.applicationName = "CL0N3";
        o.folderName = "SWTD AUDIO";
        o.filenameSuffix = ".settings";
        o.osxLibrarySubFolder = "Application Support";
        settings = std::make_unique<juce::PropertiesFile> (o);

        content = std::make_unique<Content> (p, *this);
        content->setBounds (0, 0, baseW, baseH);
        addAndMakeVisible (*content);
        zoom = std::make_unique<szoom::Driver> (*this, *content, (float) baseW, (float) baseH, ui::c::lav, swtd::colours::textMuted);
        zoom->setSections (content->sections());

       #if JucePlugin_Build_Standalone
        // The standalone app mutes its input by default (feedback guard). CL0N3 needs it, and monitoring is off there.
        if (proc.isStandalone())
            if (auto* holder = juce::StandalonePluginHolder::getInstance())
                holder->getMuteInputValue().setValue (false);
       #endif

        setResizable (true, true);
        if (auto* c = getConstrainer())
        {
            c->setFixedAspectRatio ((double) baseW / baseH);
            c->setSizeLimits (baseW * 5 / 10, baseH * 5 / 10, baseW * 5 / 2, baseH * 5 / 2);
        }
        // Size: the project's, else the last one used, else as large as the screen allows.
        double scale = proc.uiScale > 0.0 ? proc.uiScale : settings->getDoubleValue ("uiScale", 0.0);
        if (scale <= 0.0)
        {
            scale = 1.0;
            if (auto* d = juce::Desktop::getInstance().getDisplays().getPrimaryDisplay())
                scale = juce::jmin (d->userArea.getWidth() * 0.9 / baseW, d->userArea.getHeight() * 0.85 / baseH);
        }
        scale = juce::jlimit (0.5, 2.5, scale);
       #if CL0N3_SELFTEST
        if (auto s = juce::SystemStats::getEnvironmentVariable ("CL0N3_UI_SCALE", {}).getDoubleValue(); s > 0.1) scale = s;
       #endif
        setSize ((int) std::lround (baseW * scale), (int) std::lround (baseH * scale));
        startTimerHz (20);
    }

    Editor::~Editor()
    {
        stopTimer();
        const double scale = (double) getWidth() / baseW;
        proc.uiScale = scale;
        settings->setValue ("uiScale", scale);   // also the size of the next new window
        settings->saveIfNeeded();
        zoom = nullptr;
        content = nullptr;
        setLookAndFeel (nullptr);
    }

    void Editor::paint (juce::Graphics& g) { g.fillAll (swtd::colours::background); }

    void Editor::resized()
    {
        if (zoom != nullptr) zoom->resized();
        else if (content != nullptr) content->setTransform (juce::AffineTransform::scale ((float) getWidth() / (float) baseW));
    }

    void Editor::timerCallback()
    {
        content->refresh();
       #if CL0N3_SELFTEST
        // Test builds: write snapshots (whole window, then every section zoomed) and quit.
        static int ticks = 0;
        const auto snap = juce::SystemStats::getEnvironmentVariable ("CL0N3_SNAP", {});
        if (snap.isEmpty() && juce::SystemStats::getEnvironmentVariable ("CL0N3_FILM", {}).isEmpty()) return;
        ++ticks;
        content->selftest (ticks);
        if (auto film = juce::SystemStats::getEnvironmentVariable ("CL0N3_FILM", {}); film.isNotEmpty())
        {
            // Frames go straight into ffmpeg; the film ends 3 s after the instrument is built.
            static FILE* pipe = nullptr;
            static int frame = 0, endAt = -1;
            constexpr int fps = 20;
            const int w = 1280, h = 854;
            if (pipe == nullptr)
                pipe = popen (("ffmpeg -y -loglevel error -f rawvideo -pix_fmt bgra -s " + juce::String (w) + "x" + juce::String (h)
                               + " -r " + juce::String (fps) + " -i - -c:v libx264 -preset veryfast -crf 26 -pix_fmt yuv420p -movflags +faststart \"" + film + "\"").toRawUTF8(), "w");
            content->film (frame, fps);
            auto img = createComponentSnapshot (getLocalBounds(), true, (float) w / (float) getWidth()).rescaled (w, h).convertedToFormat (juce::Image::ARGB);
            juce::Image::BitmapData bd (img, juce::Image::BitmapData::readOnly);
            for (int y = 0; y < h; ++y) fwrite (bd.getLinePointer (y), 4, (size_t) w, pipe);
            if (endAt < 0 && content->filmSelectAt >= 0) endAt = content->filmSelectAt + fps * 3;
            if (frame == endAt || frame > fps * 60)
            {
                juce::PNGImageFormat png;
                juce::FileOutputStream out (juce::File (film).withFileExtension (".png"));
                out.setPosition (0); out.truncate();
                png.writeImageToStream (createComponentSnapshot (getLocalBounds(), true, (float) w / (float) getWidth()).rescaled (w, h), out);
                pclose (pipe);
                if (auto* app = juce::JUCEApplicationBase::getInstance()) app->systemRequestedQuit();
            }
            ++frame;
            return;
        }
        const int nSections = (int) content->sections().size();
        auto write = [this] (const juce::File& f)
        {
            auto img = createComponentSnapshot (getLocalBounds(), true, 1.0f);
            f.deleteFile();
            juce::FileOutputStream out (f);
            juce::PNGImageFormat().writeImageToStream (img, out);
        };
        if (ticks == 12) write (juce::File (snap));
        for (int i = 0; i < nSections; ++i)
        {
            if (ticks == 14 + i * 12) zoom->zoomTo (i);
            if (ticks == 24 + i * 12) write (juce::File (snap).getSiblingFile (juce::File (snap).getFileNameWithoutExtension() + "-zoom" + juce::String (i) + ".png"));
        }
        if (ticks == 26 + nSections * 12)
            if (auto* app = juce::JUCEApplicationBase::getInstance()) app->systemRequestedQuit();
       #endif
    }
}
