#pragma once
// CL0N3 · what BR41NROD (and 0MN1) already know about the setup.
//
// BR41NROD keeps its rig and setlist in "BR41NROD Setlist.json" in the shared SWTD AUDIO settings
// folder: every device with its port and MIDI channel, every song with its program changes.
// CL0N3 reads it (never writes it), so picking "Juno-106" from the rig sets the port, the channel
// and, when the current song has a program change for it, bank and program.
//
// Patch names: "SWTD Patch Names.json" in the same folder, written by librarians such as 0MN1:
// { "format": "swtd-patch-names", "version": 1,
//   "ports": { "<port name>": { "<program>" | "<msb>:<lsb>:<program>": "Patch name", ... } } }
// Program numbers as sent (0..127).

#include <juce_core/juce_core.h>

namespace cl0n3::link
{
    struct RigDevice
    {
        juce::String port, role;
        int channel = 1;
        int bankMsb = -1, bankLsb = -1, program = -1;   // from the current song, -1 = none
    };

    inline juce::File setlistFile (const juce::File& swtdFolder) { return swtdFolder.getChildFile ("BR41NROD Setlist.json"); }
    inline juce::File patchNamesFile (const juce::File& swtdFolder) { return swtdFolder.getChildFile ("SWTD Patch Names.json"); }

    inline std::vector<RigDevice> readRig (const juce::File& swtdFolder)
    {
        std::vector<RigDevice> rig;
        const auto f = setlistFile (swtdFolder);
        if (! f.existsAsFile()) return rig;
        const auto v = juce::JSON::parse (f.loadFileAsString());
        if (auto* devs = v.getProperty ("devices", {}).getArray())
            for (auto& d : *devs)
            {
                RigDevice r;
                r.port = d.getProperty ("port", {}).toString();
                r.role = d.getProperty ("role", {}).toString();
                r.channel = juce::jlimit (1, 16, (int) d.getProperty ("channel", 1));
                if (r.port.isNotEmpty() && r.role != "Sequencer") rig.push_back (r);
            }

        // Program changes of the current song.
        const int current = (int) v.getProperty ("currentSong", 0);
        if (auto* songs = v.getProperty ("songs", {}).getArray())
            if (juce::isPositiveAndBelow (current, songs->size()))
                if (auto* pcs = (*songs)[current].getProperty ("programs", {}).getArray())
                    for (auto& pc : *pcs)
                        for (auto& r : rig)
                            if (r.port == pc.getProperty ("port", {}).toString()
                                && r.channel == (int) pc.getProperty ("channel", 1))
                            {
                                r.program = (int) pc.getProperty ("program", -1);
                                r.bankMsb = (int) pc.getProperty ("bankMsb", -1);
                                r.bankLsb = (int) pc.getProperty ("bankLsb", -1);
                            }
        return rig;
    }

    // Name of a patch, empty when nobody told us.
    inline juce::String patchName (const juce::File& swtdFolder, const juce::String& port, int msb, int lsb, int program)
    {
        const auto f = patchNamesFile (swtdFolder);
        if (! f.existsAsFile() || port.isEmpty() || program < 0) return {};
        const auto v = juce::JSON::parse (f.loadFileAsString());
        const auto names = v.getProperty ("ports", {}).getProperty (port, {});
        if (! names.isObject()) return {};
        const auto full = juce::String (msb) + ":" + juce::String (lsb) + ":" + juce::String (program);
        if (names.hasProperty (full)) return names.getProperty (full, {}).toString();
        if (names.hasProperty (juce::String (program))) return names.getProperty (juce::String (program), {}).toString();
        return {};
    }
}
