#include "Export.h"

#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <map>
#include <set>
#include <sstream>

namespace cl0n3
{
    namespace
    {
        std::string num (double v, int decimals = 3)
        {
            char buf[64];
            std::snprintf (buf, sizeof (buf), "%.*f", decimals, v);
            std::string s (buf);
            if (s.find ('.') != std::string::npos)
            {
                while (! s.empty() && s.back() == '0') s.pop_back();
                if (! s.empty() && s.back() == '.') s.pop_back();
            }
            return s;
        }

        std::string path (const InstrumentInfo& in, const std::string& file)
        {
            return in.sampleFolder.empty() ? file : in.sampleFolder + "/" + file;
        }

        int rrCount (const InstrumentInfo& in)
        {
            int c = 1;
            for (auto& s : in.samples) c = std::max (c, s.rrCount);
            return c;
        }
    }

    std::string xmlEscape (const std::string& s)
    {
        std::string o;
        for (char c : s)
        {
            switch (c)
            {
                case '&': o += "&amp;"; break;
                case '<': o += "&lt;"; break;
                case '>': o += "&gt;"; break;
                case '"': o += "&quot;"; break;
                case '\'': o += "&apos;"; break;
                default: o += c;
            }
        }
        return o;
    }

    // ------------------------------------------------------------------------------------------------
    std::string writeSfz (const InstrumentInfo& in)
    {
        std::ostringstream o;
        o << "// " << in.name << "\n";
        if (! in.synth.empty()) o << "// Sampled from: " << in.synth << (in.patch.empty() ? "" : " / " + in.patch) << "\n";
        o << "// Made with CL0N3 by SWTD AUDIO\n\n";
        o << "<control>\n";
        if (! in.sampleFolder.empty()) o << "default_path=" << in.sampleFolder << "/\n";
        o << "\n<global>\n";
        o << "ampeg_attack=" << num (in.attackSec) << "\n";
        o << "ampeg_release=" << num (std::max (0.01, in.releaseSec)) << "\n";
        o << "amp_veltrack=" << (in.velocityTracksVolume ? 100 : 0) << "\n";
        const int rrs = rrCount (in);

        // One <group> per round robin position, so seq_length/seq_position stay simple.
        for (int rr = 1; rr <= rrs; ++rr)
        {
            o << "\n<group>\n";
            if (rrs > 1) o << "seq_length=" << rrs << " seq_position=" << rr << "\n";
            for (auto& s : in.samples)
            {
                if (s.rr != rr) continue;
                o << "<region> sample=" << s.file
                  << " pitch_keycenter=" << s.root << " lokey=" << s.lo << " hikey=" << s.hi
                  << " lovel=" << s.loVel << " hivel=" << s.hiVel;
                if (s.loopEnd > s.loopStart && s.loopStart >= 0)
                    o << " loop_mode=loop_sustain loop_start=" << s.loopStart << " loop_end=" << s.loopEnd;
                else
                    o << " loop_mode=no_loop";
                o << "\n";
            }
        }
        return o.str();
    }

    // ------------------------------------------------------------------------------------------------
    std::string writeDecentSampler (const InstrumentInfo& in)
    {
        const int rrs = rrCount (in);
        std::ostringstream o;
        o << "<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n";
        o << "<!-- " << xmlEscape (in.name) << " · made with CL0N3 by SWTD AUDIO -->\n";
        o << "<DecentSampler minVersion=\"1.6.0\">\n";

        // A small panel: name, what it was sampled from, attack / release / tone / reverb.
        const char* fg = "FFE8EBEE";
        const char* track = "FFB99BFF";
        o << "  <ui width=\"812\" height=\"375\" bgColor=\"FF101214\">\n";
        o << "    <tab name=\"main\">\n";
        o << "      <label x=\"30\" y=\"36\" width=\"752\" height=\"40\" text=\"" << xmlEscape (in.name)
          << "\" textColor=\"" << fg << "\" textSize=\"30\" hAlign=\"left\"/>\n";
        std::string sub = in.synth.empty() ? std::string ("Sampled with CL0N3") : "Sampled from " + in.synth + " with CL0N3";
        o << "      <label x=\"30\" y=\"80\" width=\"752\" height=\"24\" text=\"" << xmlEscape (sub)
          << "\" textColor=\"FF9AA1A9\" textSize=\"16\" hAlign=\"left\"/>\n";
        struct Knob { const char* label; double lo, hi, value; const char* binding; };
        const double rel = std::max (0.01, in.releaseSec);
        const Knob knobs[] = {
            { "Attack",  0.0, 4.0, in.attackSec, "<binding type=\"amp\" level=\"instrument\" position=\"0\" parameter=\"ENV_ATTACK\"/>" },
            { "Release", 0.01, 8.0, std::min (8.0, rel), "<binding type=\"amp\" level=\"instrument\" position=\"0\" parameter=\"ENV_RELEASE\"/>" },
            { "Tone",    0.0, 1.0, 1.0, "<binding type=\"effect\" level=\"instrument\" position=\"0\" parameter=\"FX_FILTER_FREQUENCY\" translation=\"table\" translationTable=\"0,60;0.3,300;0.5,1200;0.7,4000;0.9,11000;1,22000\"/>" },
            { "Reverb",  0.0, 1.0, 0.0, "<binding type=\"effect\" level=\"instrument\" position=\"1\" parameter=\"FX_REVERB_WET_LEVEL\"/>" },
        };
        int x = 30;
        for (auto& k : knobs)
        {
            o << "      <labeled-knob x=\"" << x << "\" y=\"170\" width=\"120\" height=\"130\" label=\"" << k.label
              << "\" type=\"float\" minValue=\"" << num (k.lo) << "\" maxValue=\"" << num (k.hi) << "\" value=\"" << num (k.value)
              << "\" textColor=\"" << fg << "\" textSize=\"18\" trackForegroundColor=\"" << track
              << "\" trackBackgroundColor=\"FF2C3035\">\n        " << k.binding << "\n      </labeled-knob>\n";
            x += 150;
        }
        o << "    </tab>\n  </ui>\n";

        o << "  <groups attack=\"" << num (in.attackSec) << "\" decay=\"1\" sustain=\"1\" release=\"" << num (rel)
          << "\" ampVelTrack=\"" << (in.velocityTracksVolume ? 1 : 0) << "\"" << (rrs > 1 ? " seqMode=\"round_robin\"" : "") << ">\n";
        for (int rr = 1; rr <= rrs; ++rr)
        {
            o << "    <group" << (rrs > 1 ? " seqPosition=\"" + std::to_string (rr) + "\"" : std::string()) << ">\n";
            for (auto& s : in.samples)
            {
                if (s.rr != rr) continue;
                o << "      <sample path=\"" << xmlEscape (path (in, s.file)) << "\" rootNote=\"" << s.root
                  << "\" loNote=\"" << s.lo << "\" hiNote=\"" << s.hi << "\" loVel=\"" << s.loVel << "\" hiVel=\"" << s.hiVel << "\"";
                if (s.loopEnd > s.loopStart && s.loopStart >= 0)
                    o << " loopStart=\"" << s.loopStart << "\" loopEnd=\"" << s.loopEnd << "\" loopEnabled=\"true\"";
                o << "/>\n";
            }
            o << "    </group>\n";
        }
        o << "  </groups>\n";
        o << "  <effects>\n    <effect type=\"lowpass\" frequency=\"22000\" resonance=\"0.7\"/>\n"
             "    <effect type=\"reverb\" wetLevel=\"0\" roomSize=\"0.7\" damping=\"0.3\"/>\n  </effects>\n";
        o << "</DecentSampler>\n";
        return o.str();
    }

    // ------------------------------------------------------------------------------------------------
    std::string writeMpcKeygroup (const InstrumentInfo& in)
    {
        // One keygroup per recorded note, its velocity layers (max. 4, loudest kept) as layers.
        std::map<int, std::vector<const SampleRef*>> byRoot;
        for (auto& s : in.samples)
            if (s.rr == 1) byRoot[s.root].push_back (&s);
        for (auto& [root, list] : byRoot)
        {
            std::sort (list.begin(), list.end(), [] (auto* a, auto* b) { return a->velocity < b->velocity; });
            // Thin out the middle layers, keep the softest and the loudest (velocity ranges are spread again below).
            while (list.size() > 4) list.erase (list.begin() + 1 + (std::ptrdiff_t) (list.size() - 3) / 2);
        }

        std::ostringstream o;
        o << "<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n\n";
        o << "<MPCVObject>\n";
        o << "  <Version>\n    <File_Version>2.1</File_Version>\n    <Application>MPC-V</Application>\n"
             "    <Application_Version>2.11.0.0</Application_Version>\n    <Platform>Linux</Platform>\n  </Version>\n";
        o << "  <Program type=\"Keygroup\">\n";
        o << "    <ProgramName>" << xmlEscape (in.name) << "</ProgramName>\n";
        o << "    <Volume>1.000000</Volume>\n    <Pan>0.500000</Pan>\n    <Pitch>0.000000</Pitch>\n"
             "    <TuneCoarse>0</TuneCoarse>\n    <TuneFine>0</TuneFine>\n    <Mono>False</Mono>\n"
             "    <Program_Polyphony>16</Program_Polyphony>\n";
        o << "    <KeygroupNumKeygroups>" << byRoot.size() << "</KeygroupNumKeygroups>\n";
        o << "    <KeygroupPitchBendRange>0.166667</KeygroupPitchBendRange>\n";
        o << "    <Instruments>\n";
        int number = 1;
        for (auto& [root, list] : byRoot)
        {
            const auto* first = list.front();
            o << "      <Instrument number=\"" << number++ << "\">\n";
            o << "        <LowNote>" << first->lo << "</LowNote>\n        <HighNote>" << first->hi << "</HighNote>\n";
            o << "        <IgnoreBaseNote>False</IgnoreBaseNote>\n        <ZonePlay>1</ZonePlay>\n        <TriggerMode>0</TriggerMode>\n";
            o << "        <VolumeAttack>" << num (std::min (1.0, in.attackSec / 10.0), 6) << "</VolumeAttack>\n";
            o << "        <VolumeDecay>0.000000</VolumeDecay>\n        <VolumeSustain>1.000000</VolumeSustain>\n";
            o << "        <VolumeRelease>" << num (std::min (1.0, std::max (0.0, in.releaseSec) / 10.0), 6) << "</VolumeRelease>\n";
            o << "        <Layers>\n";
            for (int l = 0; l < 4; ++l)
            {
                o << "          <Layer number=\"" << (l + 1) << "\">\n";
                if (l < (int) list.size())
                {
                    const auto* s = list[(size_t) l];
                    const int velStart = l == 0 ? 0 : list[(size_t) l - 1]->velocity + 1;
                    const int velEnd = l + 1 == (int) list.size() ? 127 : s->velocity;
                    std::string name = s->file;
                    if (name.size() > 4 && name.substr (name.size() - 4) == ".wav") name.resize (name.size() - 4);
                    const bool loop = s->loopEnd > s->loopStart && s->loopStart >= 0;
                    o << "            <Active>True</Active>\n            <Volume>1.000000</Volume>\n            <Pan>0.500000</Pan>\n"
                         "            <Pitch>0.000000</Pitch>\n            <TuneCoarse>0</TuneCoarse>\n            <TuneFine>0</TuneFine>\n";
                    o << "            <VelStart>" << velStart << "</VelStart>\n            <VelEnd>" << velEnd << "</VelEnd>\n";
                    o << "            <SampleStart>0</SampleStart>\n            <SampleEnd>" << s->length << "</SampleEnd>\n";
                    o << "            <Loop>" << (loop ? "True" : "False") << "</Loop>\n";
                    o << "            <LoopStart>" << (loop ? s->loopStart : 0) << "</LoopStart>\n";
                    o << "            <LoopEnd>" << (loop ? s->loopEnd : s->length) << "</LoopEnd>\n";
                    o << "            <LoopTune>0</LoopTune>\n            <Mute>False</Mute>\n";
                    o << "            <RootNote>" << (s->root + 1) << "</RootNote>\n";   // MPC counts from 1
                    o << "            <KeyTrack>True</KeyTrack>\n";
                    o << "            <SampleName>" << xmlEscape (name) << "</SampleName>\n            <SampleFile></SampleFile>\n";
                    o << "            <SliceIndex>128</SliceIndex>\n            <Direction>0</Direction>\n            <Offset>0</Offset>\n";
                }
                else
                {
                    o << "            <Active>False</Active>\n            <SampleName></SampleName>\n";
                }
                o << "          </Layer>\n";
            }
            o << "        </Layers>\n      </Instrument>\n";
        }
        o << "    </Instruments>\n  </Program>\n</MPCVObject>\n";
        return o.str();
    }

    // ------------------------------------------------------------------------------------------------
    namespace
    {
        void put32 (std::string& o, std::uint32_t v)
        {
            for (int sh = 24; sh >= 0; sh -= 8) o.push_back ((char) ((v >> sh) & 0xFF));
        }

        // ASCII text of exactly n bytes: padded with spaces, "-L" in the last two (the Kronos marks mono that way).
        std::string korgText (const std::string& s, size_t n, const char* suffix = "-L")
        {
            std::string t;
            for (char c : s) t.push_back (c >= 32 && c < 127 ? c : '_');
            const size_t keep = n - std::string (suffix).size();
            t.resize (std::min (t.size(), keep), ' ');
            t.append (keep - t.size(), ' ');
            return t + suffix;
        }

        std::string korgChunk (const char* id, const std::string& data)
        {
            std::string o (id, 4);
            put32 (o, (std::uint32_t) data.size());
            return o + data;
        }
    }

    std::string writeKsf (const KsfSample& s)
    {
        const int n = (int) s.pcm.size();
        std::vector<short> pcm = s.pcm;
        int ls = 0, le = std::max (0, n - 1);
        if (s.loopStart >= 0 && s.loopEnd > s.loopStart && s.loopEnd <= n)
        {
            ls = s.loopStart;
            le = s.loopEnd;
            const int len = le - ls;
            pcm.resize ((size_t) le);
            for (int k = 0; k < 100; ++k) pcm.push_back (s.pcm[(size_t) (ls + k % len)]);
        }

        std::string smp1 = korgText (s.name, 16);
        smp1.push_back (0);                 // default bank
        smp1.append (3, '\0');              // start
        put32 (smp1, 0);                    // 2nd start
        put32 (smp1, (std::uint32_t) ls);
        put32 (smp1, (std::uint32_t) le);

        std::string sno1;
        put32 (sno1, (std::uint32_t) s.number);

        std::string smd1;
        put32 (smd1, (std::uint32_t) s.sampleRate);
        smd1.push_back (0);                 // attributes
        smd1.push_back (0);                 // loop tune
        smd1.push_back (1);                 // channels
        smd1.push_back (16);                // bits
        put32 (smd1, (std::uint32_t) pcm.size());
        for (short v : pcm)
        {
            smd1.push_back ((char) (((unsigned short) v >> 8) & 0xFF));
            smd1.push_back ((char) ((unsigned short) v & 0xFF));
        }

        return korgChunk ("SMP1", smp1) + korgChunk ("SNO1", sno1) + korgChunk ("NAME", korgText (s.name, 24))
             + korgChunk ("SMD1", smd1);
    }

    std::string writeKmp (const std::string& name, int number, const std::vector<KmpZone>& zones)
    {
        const size_t n = std::min<size_t> (zones.size(), 128);
        std::string msp1 = korgText (name, 16);
        msp1.push_back ((char) n);
        msp1.push_back (1);                 // attributes: no 2nd start
        std::string mno1;
        put32 (mno1, (std::uint32_t) number);

        std::string rlp1;
        for (size_t i = 0; i < n; ++i)
        {
            const auto& z = zones[i];
            rlp1.push_back ((char) std::clamp (z.root, 0, 127));
            rlp1.push_back ((char) std::clamp (z.topKey, 0, 127));
            rlp1.push_back (0);             // tune
            rlp1.push_back (0);             // level
            rlp1.push_back (64);            // pan: centre
            rlp1.push_back (0);             // filter cutoff
            std::string f = z.ksfFile;
            f.resize (12, ' ');
            rlp1 += f;
        }
        return korgChunk ("MSP1", msp1) + korgChunk ("MNO1", mno1) + korgChunk ("NAME", korgText (name, 24))
             + korgChunk ("RLP1", rlp1) + korgChunk ("RLP3", std::string (6 * n, '\0')) + korgChunk ("RLP2", std::string (4 * n, '\0'));
    }
}
