#include "Plan.h"

#include <algorithm>
#include <cctype>
#include <cmath>

namespace cl0n3
{
    static int clampi (int v, int lo, int hi) { return std::max (lo, std::min (hi, v)); }

    std::vector<int> plannedNotes (const PlanSettings& s)
    {
        const int lo = clampi (std::min (s.lowNote, s.highNote), 0, 127);
        const int hi = clampi (std::max (s.lowNote, s.highNote), 0, 127);
        const int step = clampi (s.step, 1, 24);
        std::vector<int> notes;
        for (int n = lo; n <= hi; n += step) notes.push_back (n);
        return notes;
    }

    std::vector<int> plannedVelocities (const PlanSettings& s)
    {
        const int layers = clampi (s.layers, 1, 8);
        const int lo = clampi (s.minVelocity, 1, 127);
        std::vector<int> v;
        if (layers == 1) return { 127 };
        for (int i = 0; i < layers; ++i)
        {
            const int vel = (int) std::lround (lo + (127.0 - lo) * i / (layers - 1));
            if (v.empty() || vel > v.back()) v.push_back (clampi (vel, 1, 127));
        }
        return v;
    }

    std::vector<Take> plannedTakes (const PlanSettings& s)
    {
        std::vector<Take> takes;
        const auto notes = plannedNotes (s);
        const auto vels = plannedVelocities (s);
        const int rrs = clampi (s.roundRobins, 1, 4);
        for (int n : notes)
            for (int l = 0; l < (int) vels.size(); ++l)
                for (int r = 0; r < rrs; ++r)
                    takes.push_back ({ n, vels[(size_t) l], l, r });
        return takes;
    }

    double estimatedSeconds (const PlanSettings& s)
    {
        const double perTake = std::max (0.05, s.holdSec) + std::max (0.0, s.releaseSec) + std::max (0.0, s.gapSec) + 0.05;
        return (double) plannedTakes (s).size() * perTake + 1.5;   // + noise floor and program change
    }

    std::vector<KeyZone> keyZones (const std::vector<int>& roots)
    {
        std::vector<KeyZone> z;
        for (size_t i = 0; i < roots.size(); ++i)
        {
            KeyZone k;
            k.root = roots[i];
            k.lo = i == 0 ? 0 : z.back().hi + 1;
            if (i + 1 == roots.size()) k.hi = 127;
            else
            {
                const int gap = roots[i + 1] - roots[i];
                k.hi = roots[i] + (gap - 1) / 2;   // the middle key of an even gap goes up
            }
            z.push_back (k);
        }
        return z;
    }

    std::vector<VelZone> velocityZones (const std::vector<int>& vels)
    {
        std::vector<VelZone> z;
        for (size_t i = 0; i < vels.size(); ++i)
        {
            VelZone v;
            v.velocity = vels[i];
            v.lo = i == 0 ? 1 : vels[i - 1] + 1;
            v.hi = i + 1 == vels.size() ? 127 : vels[i];
            z.push_back (v);
        }
        return z;
    }

    std::string noteName (int n)
    {
        static const char* names[] = { "C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B" };
        n = clampi (n, 0, 127);
        return std::string (names[n % 12]) + std::to_string (n / 12 - 2);
    }

    std::string noteNameForFile (int n)
    {
        auto s = noteName (n);
        std::replace (s.begin(), s.end(), '#', 's');
        return s;
    }

    std::string safeFileName (const std::string& in)
    {
        std::string out;
        for (unsigned char c : in)
        {
            if (std::isalnum (c) || c == ' ' || c == '-' || c == '_') out += (char) c;
            else if (c >= 0x80) out += (char) c;   // keep UTF-8 letters (Ä, ж …)
            else if (c == '.' || c == '/' || c == '\\' || c == ':') out += '-';
        }
        while (! out.empty() && (out.back() == ' ' || out.back() == '-')) out.pop_back();
        while (! out.empty() && (out.front() == ' ' || out.front() == '-')) out.erase (out.begin());
        if (out.size() > 60)
        {
            out.resize (60);
            while (! out.empty() && ((unsigned char) out.back() & 0xC0) == 0x80) out.pop_back();   // no half letters
            if (! out.empty() && (unsigned char) out.back() >= 0xC0) out.pop_back();
            while (! out.empty() && out.back() == ' ') out.pop_back();
        }
        return out.empty() ? std::string ("Untitled") : out;
    }
}
