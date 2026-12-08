#include "Session.h"

#include <cctype>

#include <set>

namespace cl0n3
{
    // ---- Setup / keys ------------------------------------------------------------------------------
    juce::String Setup::instrumentName() const
    {
        auto s = (synth.trim() + " " + patch.trim()).trim();
        if (s.isEmpty()) s = "CL0N3 Instrument";
        return juce::String (safeFileName (s.toStdString()));
    }

    juce::File Setup::sessionFolder() const
    {
        juce::File base = folder.isNotEmpty() && juce::File::isAbsolutePath (folder)
                              ? juce::File (folder)
                              : juce::File::getSpecialLocation (juce::File::userMusicDirectory).getChildFile ("CL0N3");
        return base.getChildFile (instrumentName());
    }

    juce::String TakeKey::fileName() const
    {
        return "take_" + juce::String (note).paddedLeft ('0', 3) + "_v" + juce::String (velocity).paddedLeft ('0', 3)
               + "_rr" + juce::String (rr + 1) + ".wav";
    }

    // ---- WAV helpers ---------------------------------------------------------------------------------
    bool writeWav (const juce::File& f, const Channels& audio, double sr, int bits, const std::unordered_map<juce::String, juce::String>& meta)
    {
        if (audio.empty()) return false;
        f.deleteFile();
        std::unique_ptr<juce::OutputStream> stream = std::make_unique<juce::FileOutputStream> (f);
        if (static_cast<juce::FileOutputStream*> (stream.get())->failedToOpen()) return false;
        juce::WavAudioFormat wav;
        auto opts = juce::AudioFormatWriterOptions{}
                        .withSampleRate (sr)
                        .withNumChannels ((int) audio.size())
                        .withBitsPerSample (bits)
                        .withMetadataValues (meta);
        if (bits == 32) opts = opts.withSampleFormat (juce::AudioFormatWriterOptions::SampleFormat::floatingPoint);
        auto writer = wav.createWriterFor (stream, opts);
        if (writer == nullptr) return false;
        std::vector<const float*> ptrs;
        for (auto& ch : audio) ptrs.push_back (ch.data());
        return writer->writeFromFloatArrays (ptrs.data(), (int) ptrs.size(), (int) audio[0].size());
    }

    bool readWav (const juce::File& f, Channels& audio, double& sr)
    {
        juce::WavAudioFormat wav;
        std::unique_ptr<juce::AudioFormatReader> reader (wav.createReaderFor (f.createInputStream().release(), true));
        if (reader == nullptr) return false;
        const int n = (int) reader->lengthInSamples;
        const int chans = (int) reader->numChannels;
        juce::AudioBuffer<float> buf (chans, n);
        reader->read (&buf, 0, n, 0, true, true);
        audio.assign ((size_t) chans, std::vector<float> ((size_t) n));
        for (int c = 0; c < chans; ++c) std::copy (buf.getReadPointer (c), buf.getReadPointer (c) + n, audio[(size_t) c].begin());
        sr = reader->sampleRate;
        return true;
    }

    // ---- Session -------------------------------------------------------------------------------------
    Session::Session (Recorder& r) : juce::Thread ("CL0N3 writer"), rec (r)
    {
        formats.registerBasicFormats();
        startThread (juce::Thread::Priority::normal);
    }

    Session::~Session()
    {
        signalThreadShouldExit();
        notify();
        stopThread (10000);
    }

    void Session::setMessage (const juce::String& m) { const juce::ScopedLock sl (lock); msg = m; }
    juce::String Session::message() const             { const juce::ScopedLock sl (lock); return msg; }
    juce::File Session::lastBuiltFolder() const       { const juce::ScopedLock sl (lock); return builtFolder; }
    std::map<TakeKey, TakeStatus> Session::statuses() const { const juce::ScopedLock sl (lock); return status; }

    Overview Session::overview (const TakeKey* which) const
    {
        const juce::ScopedLock sl (lock);
        if (which != nullptr)
        {
            auto it = overviews.find (*which);
            return it != overviews.end() ? it->second : Overview();
        }
        return lastOverview;
    }

    Overview Session::loadOverview (const TakeKey& k, const Setup& s)
    {
        Channels a;
        double fsr = 48000.0;
        std::pair<int, int> mk;
        float noise;
        {
            const juce::ScopedLock sl (lock);
            auto it = marks.find (k);
            if (it == marks.end()) return {};
            mk = it->second;
            noise = noiseDb;
        }
        if (! readWav (s.sessionFolder().getChildFile (takesFolderName()).getChildFile (k.fileName()), a, fsr)) return {};
        ProcessSettings ps;
        ps.sampleRate = fsr;
        ps.noiseFloorDb = noise;
        ps.tailDb = s.tailDb;
        ps.loop = s.loop;
        auto raw = a;
        const auto r = processTake (a, mk.first, mk.second, ps);
        auto ov = makeOverview (k, r.silent ? raw : a, r, fsr);
        const juce::ScopedLock sl (lock);
        overviews[k] = ov;
        return ov;
    }

    namespace
    {
        juce::var takesJson (const juce::File& folder)
        {
            const auto f = folder.getChildFile (Session::takesFolderName()).getChildFile ("takes.json");
            if (! f.existsAsFile()) return {};
            auto v = juce::JSON::parse (f.loadFileAsString());
            return v.getProperty ("format", {}).toString() == "swtd-cl0n3-takes" ? v : juce::var();
        }

        TakeKey keyOf (const juce::var& t)
        {
            return { (int) t.getProperty ("note", 60), (int) t.getProperty ("velocity", 127), (int) t.getProperty ("rr", 0) };
        }
    }

    Session::Existing Session::existing (const Setup& s, double sr)
    {
        Existing e;
        const auto v = takesJson (s.sessionFolder());
        if (v.isVoid()) return e;
        const auto planned = plannedTakes (s.plan);
        std::set<TakeKey> want;
        for (auto& t : planned) want.insert ({ t.note, t.velocity, t.rr });
        if (auto* list = v.getProperty ("takes", {}).getArray())
            for (auto& t : *list)
            {
                const auto k = keyOf (t);
                if (want.count (k) && s.sessionFolder().getChildFile (takesFolderName()).getChildFile (k.fileName()).existsAsFile()) ++e.count;
            }
        if (e.count == 0) return e;
        auto differs = [] (double a, double b) { return std::abs (a - b) > 1.0e-3; };
        if (differs ((double) v.getProperty ("sampleRate", sr), sr)) { e.compatible = false; e.why = "another sample rate"; }
        else if ((int) v.getProperty ("channels", 2) != (s.stereo ? 2 : 1)) { e.compatible = false; e.why = s.stereo ? "mono" : "stereo"; }
        else if (differs ((double) v.getProperty ("holdSec", s.plan.holdSec), s.plan.holdSec)) { e.compatible = false; e.why = "another hold time"; }
        else if (differs ((double) v.getProperty ("releaseSec", s.plan.releaseSec), s.plan.releaseSec)) { e.compatible = false; e.why = "another release time"; }
        return e;
    }

    std::vector<Take> Session::missingTakes (const Setup& s)
    {
        const auto v = takesJson (s.sessionFolder());
        std::set<TakeKey> have;
        if (auto* list = v.getProperty ("takes", {}).getArray())
            for (auto& t : *list)
            {
                const auto k = keyOf (t);
                if (s.sessionFolder().getChildFile (takesFolderName()).getChildFile (k.fileName()).existsAsFile()) have.insert (k);
            }
        std::vector<Take> out;
        for (auto& t : plannedTakes (s.plan))
            if (! have.count ({ t.note, t.velocity, t.rr })) out.push_back (t);
        return out;
    }

    void Session::discardTakes (const Setup& s)
    {
        const auto dir = s.sessionFolder().getChildFile (takesFolderName());
        if (dir.isDirectory() && ! dir.moveToTrash()) dir.deleteRecursively();
        const juce::ScopedLock sl (lock);
        if (folder == s.sessionFolder()) { status.clear(); marks.clear(); overviews.clear(); lastOverview = {}; }
    }

    bool Session::loadIndex (const juce::File& dir)
    {
        const auto v = takesJson (dir);
        status.clear();
        marks.clear();
        overviews.clear();
        lastOverview = {};
        if (v.isVoid()) return false;
        noiseDb = (float) (double) v.getProperty ("noiseDb", -90.0);
        if (auto* list = v.getProperty ("takes", {}).getArray())
            for (auto& t : *list)
            {
                const auto k = keyOf (t);
                if (! dir.getChildFile (takesFolderName()).getChildFile (k.fileName()).existsAsFile()) continue;
                TakeStatus st;
                st.silent = t.getProperty ("silent", false);
                st.clipped = t.getProperty ("clipped", false);
                st.looped = t.getProperty ("looped", false);
                st.peakDb = (float) (double) t.getProperty ("peakDb", -120.0);
                st.latencyMs = t.getProperty ("latencyMs", 0.0);
                st.loopScore = t.getProperty ("loopScore", 0.0);
                st.releaseSec = t.getProperty ("releaseSec", 0.0);
                status[k] = st;
                marks[k] = { (int) t.getProperty ("noteOn", 0), (int) t.getProperty ("noteOff", 0) };
            }
        return true;
    }

    void Session::loadFolder (const Setup& s)
    {
        const juce::ScopedLock sl (lock);
        if (folder == s.sessionFolder()) return;
        folder = s.sessionFolder();
        current = s;
        loadIndex (folder);
        builtFolder = folder.getChildFile (s.instrumentName() + ".sfz").existsAsFile()
                   || folder.getChildFile (s.instrumentName() + ".dspreset").existsAsFile() ? folder : juce::File();
    }

    void Session::saveIndex()
    {
        // Called with the lock held.
        auto* root = new juce::DynamicObject();
        root->setProperty ("format", "swtd-cl0n3-takes");
        root->setProperty ("version", 1);
        root->setProperty ("app", "CL0N3 " JucePlugin_VersionString);
        root->setProperty ("synth", current.synth);
        root->setProperty ("patch", current.patch);
        root->setProperty ("sampleRate", sampleRate);
        root->setProperty ("channels", channels);
        root->setProperty ("holdSec", current.plan.holdSec);
        root->setProperty ("releaseSec", current.plan.releaseSec);
        root->setProperty ("noiseDb", (double) noiseDb);
        juce::Array<juce::var> list;
        for (auto& [k, st] : status)
        {
            auto* o = new juce::DynamicObject();
            o->setProperty ("note", k.note);
            o->setProperty ("velocity", k.velocity);
            o->setProperty ("rr", k.rr);
            o->setProperty ("file", k.fileName());
            o->setProperty ("noteOn", marks[k].first);
            o->setProperty ("noteOff", marks[k].second);
            o->setProperty ("silent", st.silent);
            o->setProperty ("clipped", st.clipped);
            o->setProperty ("looped", st.looped);
            o->setProperty ("peakDb", std::round (st.peakDb * 10.0) / 10.0);
            o->setProperty ("latencyMs", std::round (st.latencyMs * 100.0) / 100.0);
            o->setProperty ("loopScore", std::round (st.loopScore * 1000.0) / 1000.0);
            o->setProperty ("releaseSec", std::round (st.releaseSec * 1000.0) / 1000.0);
            list.add (juce::var (o));
        }
        root->setProperty ("takes", list);
        const auto dir = folder.getChildFile (takesFolderName());
        dir.createDirectory();
        juce::TemporaryFile tmp (dir.getChildFile ("takes.json"));
        if (tmp.getFile().replaceWithText (juce::JSON::toString (juce::var (root)))) tmp.overwriteTargetFileWithTemporary();
    }

    bool Session::begin (const Setup& s, double sr, juce::String& error)
    {
        const juce::ScopedLock sl (lock);
        const auto dir = s.sessionFolder();
        if (! dir.getChildFile (takesFolderName()).createDirectory())
        {
            error = "Could not create " + dir.getFullPathName();
            return false;
        }
        if (folder != dir) loadIndex (dir);
        folder = dir;
        current = s;
        sampleRate = sr;
        channels = s.stereo ? 2 : 1;
        handledCount.store (0);
        msg = {};
        saveIndex();
        return true;
    }

    void Session::requestBuild (const Setup& s)
    {
        {
            const juce::ScopedLock sl (lock);
            buildSetup = s;
        }
        building.store (true);
        buildRequested.store (true);
        notify();
    }

    void Session::run()
    {
        while (! threadShouldExit())
        {
            wait (15);
            FinishedTake f;
            while (rec.popFinished (f)) handle (f);
            if (buildRequested.exchange (false))
            {
                Setup s;
                {
                    const juce::ScopedLock sl (lock);
                    s = buildSetup;
                }
                build (s);
                building.store (false);
            }
        }
    }

    Overview Session::makeOverview (const TakeKey& k, const Channels& a, const TakeResult& r, double sr) const
    {
        Overview o;
        o.key = k;
        if (a.empty() || a[0].empty()) return o;
        constexpr int bins = 600;
        const int n = (int) a[0].size();
        o.lo.assign (bins, 0.0f);
        o.hi.assign (bins, 0.0f);
        for (int b = 0; b < bins; ++b)
        {
            const int from = (int) ((int64_t) b * n / bins), to = juce::jmax (from + 1, (int) ((int64_t) (b + 1) * n / bins));
            float lo = 0.0f, hi = 0.0f;
            for (auto& ch : a)
                for (int i = from; i < juce::jmin (to, n); ++i) { lo = juce::jmin (lo, ch[(size_t) i]); hi = juce::jmax (hi, ch[(size_t) i]); }
            o.lo[(size_t) b] = lo;
            o.hi[(size_t) b] = hi;
        }
        o.noteOff = r.noteOffAt >= 0 ? (float) r.noteOffAt / (float) n : -1.0f;
        if (r.loopEnd > r.loopStart && r.loopStart >= 0) { o.loopStart = (float) r.loopStart / (float) n; o.loopEnd = (float) r.loopEnd / (float) n; }
        o.seconds = n / sr;
        o.valid = true;
        return o;
    }

    void Session::handle (const FinishedTake& f)
    {
        const auto& buf = rec.buffer (f.slot);
        Channels raw ((size_t) buf.getNumChannels(), std::vector<float> ((size_t) f.length));
        for (int c = 0; c < buf.getNumChannels(); ++c)
            std::copy (buf.getReadPointer (c), buf.getReadPointer (c) + f.length, raw[(size_t) c].begin());
        rec.releaseBuffer (f.slot);

        const auto& take = rec.config().takes[(size_t) f.listIndex];
        const TakeKey key { take.note, take.velocity, take.rr };

        Setup s;
        juce::File dir;
        double sr;
        {
            const juce::ScopedLock sl (lock);
            s = current;
            dir = folder;
            sr = sampleRate;
            noiseDb = rec.noiseDb();
        }

        const bool written = writeWav (dir.getChildFile (takesFolderName()).getChildFile (key.fileName()), raw, sr, 32);

        ProcessSettings ps;
        ps.sampleRate = sr;
        ps.noiseFloorDb = rec.noiseDb();
        ps.tailDb = s.tailDb;
        ps.loop = s.loop;
        auto cleaned = raw;
        const auto r = processTake (cleaned, f.noteOnAt, f.noteOffAt, ps);

        TakeStatus st;
        st.silent = r.silent;
        st.clipped = r.clipped;
        st.looped = r.loopStart >= 0;
        st.peakDb = (float) gainToDb (r.peak);
        st.latencyMs = r.latencyMs;
        st.loopScore = r.loopScore;
        st.releaseSec = r.releaseSec;

        auto ov = makeOverview (key, r.silent ? raw : cleaned, r, sr);
        {
            const juce::ScopedLock sl (lock);
            if (written)
            {
                status[key] = st;
                marks[key] = { f.noteOnAt, f.noteOffAt };
                saveIndex();
            }
            else msg = "Could not write " + key.fileName() + ". Is the disk full?";
            overviews[key] = ov;
            lastOverview = std::move (ov);
        }
        handledCount.fetch_add (1);
    }

    // ---- Building the instrument ----------------------------------------------------------------
    namespace
    {
        Channels resampleTo48k (const Channels& in, double sr)
        {
            if (std::abs (sr - 48000.0) < 0.5 || in.empty()) return in;
            const double ratio = sr / 48000.0;
            const int outLen = (int) std::floor ((double) in[0].size() / ratio);
            Channels out (in.size(), std::vector<float> ((size_t) juce::jmax (0, outLen), 0.0f));
            for (size_t c = 0; c < in.size(); ++c)
            {
                // Pad so the interpolator can read past the end.
                std::vector<float> src (in[c]);
                src.resize (src.size() + 256, 0.0f);
                juce::WindowedSincInterpolator interp;
                interp.process (ratio, src.data(), out[c].data(), outLen);
            }
            return out;
        }

        Channels toMono (const Channels& in)
        {
            if (in.size() <= 1) return in;
            Channels out (1, std::vector<float> (in[0].size(), 0.0f));
            const float k = 1.0f / (float) in.size();
            for (auto& ch : in)
                for (size_t i = 0; i < ch.size(); ++i) out[0][i] += ch[i] * k;
            return out;
        }

        void clearWavs (const juce::File& dir)
        {
            for (auto& f : dir.findChildFiles (juce::File::findFiles, false, "*.wav")) f.deleteFile();
        }
    }

    void Session::build (const Setup& s)
    {
        const auto dir = s.sessionFolder();
        const auto takesDir = dir.getChildFile (takesFolderName());
        const auto v = takesJson (dir);
        if (v.isVoid()) { setMessage ("Nothing recorded yet for " + s.instrumentName() + "."); return; }
        setMessage ("Building " + s.instrumentName() + juce::String::fromUTF8 (" \xE2\x80\xA6"));

        struct Item { TakeKey key; int on = 0, off = 0; TakeResult r; };
        std::vector<Item> items;
        std::set<TakeKey> planned;
        for (auto& t : plannedTakes (s.plan)) planned.insert ({ t.note, t.velocity, t.rr });
        if (auto* list = v.getProperty ("takes", {}).getArray())
            for (auto& t : *list)
            {
                Item it;
                it.key = keyOf (t);
                it.on = t.getProperty ("noteOn", 0);
                it.off = t.getProperty ("noteOff", 0);
                if (planned.count (it.key) && takesDir.getChildFile (it.key.fileName()).existsAsFile()) items.push_back (it);
            }
        if (items.empty()) { setMessage ("None of the recorded takes are in the current note range."); return; }

        ProcessSettings ps;
        ps.noiseFloorDb = (double) v.getProperty ("noiseDb", -90.0);
        ps.tailDb = s.tailDb;
        ps.loop = s.loop;

        // Pass 1: clean every take, find peaks and release times.
        double sr = 48000.0;
        float instrumentPeak = 0.0f;
        std::vector<double> releases;
        int silent = 0, clipped = 0;
        for (auto& it : items)
        {
            if (threadShouldExit()) return;
            Channels a;
            if (! readWav (takesDir.getChildFile (it.key.fileName()), a, sr)) { it.r.silent = true; continue; }
            ps.sampleRate = sr;
            it.r = processTake (a, it.on, it.off, ps);
            if (it.r.silent) { ++silent; continue; }
            if (it.r.clipped) ++clipped;
            instrumentPeak = juce::jmax (instrumentPeak, it.r.peak);
            if (it.r.releaseSec > 0.0) releases.push_back (it.r.releaseSec);
        }

        // Layout: which notes, layers and round robins are there.
        std::map<int, std::map<int, std::vector<const Item*>>> byNote;   // note -> velocity -> takes
        for (auto& it : items)
            if (! it.r.silent) byNote[it.key.note][it.key.velocity].push_back (&it);
        if (byNote.empty()) { setMessage ("Every take was silent. Check the MIDI channel, the port and the audio input."); return; }

        std::vector<int> roots;
        for (auto& [note, _] : byNote) roots.push_back (note);
        const auto zones = keyZones (roots);
        int rrMax = 1;
        for (auto& [note, vels] : byNote)
            for (auto& [vel, list] : vels) rrMax = juce::jmax (rrMax, (int) list.size());

        double release = 0.3;
        if (! releases.empty())
        {
            std::sort (releases.begin(), releases.end());
            release = juce::jlimit (0.02, 8.0, releases[releases.size() / 2]);
        }

        InstrumentInfo info;
        info.name = s.instrumentName().toStdString();
        info.synth = s.synth.toStdString();
        info.patch = s.patch.toStdString();
        info.releaseSec = release;
        info.sampleRate = (int) sr;
        info.velocityTracksVolume = s.normalize == Normalize::each || byNote.begin()->second.size() <= 1;

        const auto samplesDir = dir.getChildFile ("Samples");
        samplesDir.createDirectory();
        clearWavs (samplesDir);
        const juce::String base = s.instrumentName().replaceCharacter (' ', '_');

        // Pass 2: write the samples.
        std::map<const Item*, juce::String> fileOf;
        int written = 0, total = 0;
        for (auto& [note, vels] : byNote) for (auto& [vel, list] : vels) total += (int) list.size();
        for (size_t z = 0; z < zones.size(); ++z)
        {
            const auto& zone = zones[z];
            auto& vels = byNote[zone.root];
            std::vector<int> vlist;
            for (auto& [vel, _] : vels) vlist.push_back (vel);
            const auto vz = velocityZones (vlist);
            for (size_t l = 0; l < vz.size(); ++l)
            {
                auto list = vels[vz[l].velocity];
                std::sort (list.begin(), list.end(), [] (auto* a, auto* b) { return a->key.rr < b->key.rr; });
                for (int rr = 0; rr < (int) list.size(); ++rr)
                {
                    if (threadShouldExit()) return;
                    const Item* it = list[(size_t) rr];
                    Channels a;
                    double fsr = sr;
                    if (! readWav (takesDir.getChildFile (it->key.fileName()), a, fsr)) continue;
                    ps.sampleRate = fsr;
                    const auto r = processTake (a, it->on, it->off, ps);
                    const float g = normalizeGain (s.normalize, r.peak, instrumentPeak);
                    for (auto& ch : a) for (auto& x : ch) x *= g;
                    if (! s.stereo) a = toMono (a);

                    juce::String name = base + "_" + juce::String (noteNameForFile (zone.root)) + "_v" + juce::String (it->key.velocity);
                    if (list.size() > 1 || rrMax > 1) name << "_rr" << (rr + 1);
                    name << ".wav";
                    std::unordered_map<juce::String, juce::String> meta {
                        { "MidiUnityNote", juce::String (zone.root) },
                        { "SamplePeriod", juce::String ((int) std::lround (1.0e9 / fsr)) },
                        { "NumSampleLoops", r.loopStart >= 0 ? "1" : "0" },
                    };
                    if (r.loopStart >= 0)
                    {
                        meta["Loop0Type"] = "0";
                        meta["Loop0Start"] = juce::String (r.loopStart);
                        meta["Loop0End"] = juce::String (r.loopEnd - 1);
                    }
                    if (! writeWav (samplesDir.getChildFile (name), a, fsr, 24, meta))
                    {
                        setMessage ("Could not write " + name + ". Is the disk full?");
                        return;
                    }
                    fileOf[it] = name;
                    setMessage ("Building " + s.instrumentName() + ": " + juce::String (++written) + " of " + juce::String (total) + " samples");

                    // Round robin positions this note has fewer takes for reuse its takes in turn.
                    for (int pos = rr; pos < rrMax; pos += (int) list.size())
                    {
                        SampleRef ref;
                        ref.file = name.toStdString();
                        ref.root = zone.root; ref.lo = zone.lo; ref.hi = zone.hi;
                        ref.loVel = vz[l].lo; ref.hiVel = vz[l].hi; ref.velocity = vz[l].velocity;
                        ref.rr = pos + 1; ref.rrCount = rrMax;
                        ref.length = (int) a[0].size();
                        if (r.loopStart >= 0) { ref.loopStart = r.loopStart; ref.loopEnd = r.loopEnd - 1; }
                        info.samples.push_back (ref);
                    }
                }
            }
        }

        juce::StringArray made;
        const auto stem = s.instrumentName();
        if (s.sfz)
        {
            if (dir.getChildFile (stem + ".sfz").replaceWithText (juce::String (writeSfz (info)))) made.add ("SFZ");
        }
        else dir.getChildFile (stem + ".sfz").deleteFile();
        if (s.decent)
        {
            if (dir.getChildFile (stem + ".dspreset").replaceWithText (juce::String (writeDecentSampler (info)))) made.add ("Decent Sampler");
        }
        else dir.getChildFile (stem + ".dspreset").deleteFile();

        const auto mpcDir = dir.getChildFile ("MPC").getChildFile (stem);
        if (s.mpc)
        {
            mpcDir.createDirectory();
            clearWavs (mpcDir);
            auto mpcInfo = info;
            mpcInfo.sampleFolder = {};
            const auto xpm = writeMpcKeygroup (mpcInfo);
            std::set<std::string> used;
            for (auto& ref : mpcInfo.samples)
                if (ref.rr == 1 && xpm.find ("<SampleName>" + ref.file.substr (0, ref.file.size() - 4) + "<") != std::string::npos)
                    used.insert (ref.file);
            for (auto& f : used) samplesDir.getChildFile (juce::String (f)).copyFileTo (mpcDir.getChildFile (juce::String (f)));
            if (mpcDir.getChildFile (stem + ".xpm").replaceWithText (juce::String (xpm))) made.add ("MPC");
        }

        if (s.digitakt)
        {
            const auto dtDir = dir.getChildFile ("Digitakt").getChildFile (stem);
            dtDir.createDirectory();
            clearWavs (dtDir);
            int n = 0;
            for (auto& zone : zones)
            {
                auto& vels = byNote[zone.root];
                const Item* loud = vels.rbegin()->second.front();
                Channels a;
                double fsr = sr;
                if (! readWav (takesDir.getChildFile (loud->key.fileName()), a, fsr)) continue;
                ps.sampleRate = fsr;
                const auto r = processTake (a, loud->on, loud->off, ps);
                const float g = normalizeGain (s.normalize == Normalize::off ? Normalize::off : Normalize::each, r.peak, instrumentPeak);
                for (auto& ch : a) for (auto& x : ch) x *= g;
                if (s.digitaktMono || ! s.stereo) a = toMono (a);
                a = resampleTo48k (a, fsr);
                const auto name = stem.substring (0, 24).trim() + " " + juce::String (noteName (zone.root)).replaceCharacter ('#', 's') + ".wav";
                if (writeWav (dtDir.getChildFile (name), a, 48000.0, 16)) ++n;
            }
            if (n > 0) made.add ("Digitakt");
        }

        if (s.kmp)
        {
            // Korg multisample for Kronos / Nautilus / Triton / M3: <NAME000>.KMP and a folder <NAME000>/ with its .KSF
            // samples (mono, 16 bit). One sample per note, the loudest layer; no velocity layers in this format.
            // The name is 5 letters + 3 digits; the digits come from the instrument's name, so two instruments
            // copied to the same disk rarely overwrite each other.
            const auto kmpDir = dir.getChildFile ("Korg KMP");
            kmpDir.createDirectory();
            std::string letters;
            unsigned hash = 2166136261u;
            for (unsigned char c : stem.toStdString())
            {
                if (std::isalnum (c)) letters.push_back ((char) std::toupper (c));
                hash = (hash ^ c) * 16777619u;
            }
            letters = (letters + "XXXXX").substr (0, 5);
            const int number = (int) (hash % 1000);
            const juce::String kname = juce::String (letters) + juce::String (number).paddedLeft ('0', 3);
            const auto setDir = kmpDir.getChildFile (kname);
            setDir.createDirectory();
            for (auto& f : setDir.findChildFiles (juce::File::findFiles, false, "*.KSF")) f.deleteFile();

            std::vector<KmpZone> kz;
            for (auto& zone : zones)
            {
                if (kz.size() >= 128) break;
                auto& vels = byNote[zone.root];
                const Item* loud = vels.rbegin()->second.front();
                Channels a;
                double fsr = sr;
                if (! readWav (takesDir.getChildFile (loud->key.fileName()), a, fsr)) continue;
                ps.sampleRate = fsr;
                const auto r = processTake (a, loud->on, loud->off, ps);
                const float g = normalizeGain (s.normalize, r.peak, instrumentPeak);
                for (auto& ch : a) for (auto& x : ch) x *= g;
                a = toMono (a);
                int loopStart = r.loopStart, loopEnd = r.loopEnd;
                int rate = (int) std::lround (fsr);
                if (fsr > 48000.5)   // the Kronos works at 48 kHz; higher rates are brought down (loop points follow)
                {
                    const double f = 48000.0 / fsr;
                    a = resampleTo48k (a, fsr);
                    rate = 48000;
                    if (loopStart >= 0) { loopStart = (int) std::lround (loopStart * f); loopEnd = (int) std::lround (loopEnd * f); }
                }
                KsfSample ks;
                ks.name = (stem.substring (0, 10).trim() + " " + juce::String (zone.root).paddedLeft ('0', 3)).toStdString();
                ks.sampleRate = rate;
                ks.number = (int) kz.size();
                ks.loopStart = loopStart; ks.loopEnd = loopEnd;
                for (float x : a[0]) ks.pcm.push_back ((short) juce::jlimit (-32768, 32767, (int) std::lround (x * 32767.0f)));
                const auto bytes = writeKsf (ks);
                const juce::String fn = "MS" + juce::String (number).paddedLeft ('0', 3) + juce::String ((int) kz.size()).paddedLeft ('0', 3) + ".KSF";
                if (! setDir.getChildFile (fn).replaceWithData (bytes.data(), bytes.size()))
                {
                    setMessage ("Could not write " + fn + ". Is the disk full?");
                    return;
                }
                kz.push_back ({ zone.root, zone.hi, fn.toStdString() });
            }
            if (! kz.empty())
            {
                std::sort (kz.begin(), kz.end(), [] (const KmpZone& x, const KmpZone& y) { return x.topKey < y.topKey; });
                kz.back().topKey = 127;
                const auto bytes = writeKmp (stem.toStdString(), number, kz);
                if (kmpDir.getChildFile (kname + ".KMP").replaceWithData (bytes.data(), bytes.size())) made.add ("Korg KMP/KSF");
            }
        }

        {
            const juce::ScopedLock sl (lock);
            builtFolder = dir;
        }
        builds.fetch_add (1);

        juce::String m = "Built " + stem + ": " + juce::String ((int) zones.size()) + (zones.size() == 1 ? " note" : " notes");
        const int layersMax = [&] { int x = 1; for (auto& [n, vs] : byNote) x = juce::jmax (x, (int) vs.size()); return x; }();
        if (layersMax > 1) m << juce::String::fromUTF8 (" \xC3\x97 ") << layersMax << " layers";
        if (rrMax > 1) m << juce::String::fromUTF8 (" \xC3\x97 ") << rrMax << " round robins";
        m << juce::String::fromUTF8 (" \xC2\xB7 ") << (made.isEmpty() ? juce::String ("WAV only") : made.joinIntoString (", "));
        if (silent > 0) m << juce::String::fromUTF8 (" \xC2\xB7 ") << silent << " silent take" << (silent == 1 ? "" : "s") << " left out";
        if (clipped > 0) m << juce::String::fromUTF8 (" \xC2\xB7 ") << clipped << " clipped";
        setMessage (m);
    }
}
