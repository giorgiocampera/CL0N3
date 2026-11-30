#include "Recorder.h"

namespace cl0n3
{
    // ---- MidiSender ------------------------------------------------------------------------------
    MidiSender::MidiSender() : juce::Thread ("CL0N3 MIDI out")
    {
        startThread (juce::Thread::Priority::highest);
    }

    MidiSender::~MidiSender()
    {
        signalThreadShouldExit();
        notify();
        stopThread (2000);
        const juce::ScopedLock sl (outLock);
        out.reset();
    }

    bool MidiSender::open (const juce::String& identifier)
    {
        const juce::ScopedLock sl (outLock);
        if (identifier == id && (out != nullptr || identifier.isEmpty())) return out != nullptr || identifier.isEmpty();
        out.reset();
        id = {};
        if (identifier.isEmpty()) return true;
        out = juce::MidiOutput::openDevice (identifier);
        if (out != nullptr) id = identifier;
        return out != nullptr;
    }

    juce::String MidiSender::openId() const { const juce::ScopedLock sl (outLock); return id; }
    bool MidiSender::isOpen() const        { const juce::ScopedLock sl (outLock); return out != nullptr; }

    void MidiSender::push (const juce::MidiMessage& m)
    {
        const int size = juce::jmin (3, m.getRawDataSize());
        if (size <= 0) return;
        const auto* d = m.getRawData();
        uint32_t packed = (uint32_t) size << 24;
        for (int i = 0; i < size; ++i) packed |= (uint32_t) d[i] << (16 - 8 * i);
        const auto scope = fifo.write (1);
        if (scope.blockSize1 > 0) slots[(size_t) scope.startIndex1] = packed;
        else if (scope.blockSize2 > 0) slots[(size_t) scope.startIndex2] = packed;
        notify();
    }

    void MidiSender::sendNow (const juce::MidiMessage& m)
    {
        const juce::ScopedLock sl (outLock);
        if (out != nullptr) out->sendMessageNow (m);
    }

    void MidiSender::run()
    {
        while (! threadShouldExit())
        {
            wait (20);
            while (fifo.getNumReady() > 0)
            {
                uint32_t packed = 0;
                {
                    const auto scope = fifo.read (1);
                    if (scope.blockSize1 > 0) packed = slots[(size_t) scope.startIndex1];
                    else if (scope.blockSize2 > 0) packed = slots[(size_t) scope.startIndex2];
                }
                const int size = (int) (packed >> 24);
                juce::uint8 b[3] = { (juce::uint8) (packed >> 16), (juce::uint8) (packed >> 8), (juce::uint8) packed };
                const juce::ScopedLock sl (outLock);
                if (out != nullptr && size > 0) out->sendMessageNow (juce::MidiMessage (b, size));
            }
        }
    }

    // ---- Recorder ----------------------------------------------------------------------------------
    namespace
    {
        constexpr double preRollSec = 0.02;   // recorded before each note-on
        constexpr double noiseSec = 0.6;
        constexpr double programWaitSec = 1.0;

        float blockRms (const juce::AudioBuffer<float>& b, int chans, int n)
        {
            if (chans <= 0 || n <= 0) return 0.0f;
            double s = 0.0;
            for (int c = 0; c < chans; ++c)
            {
                const float* p = b.getReadPointer (c);
                for (int i = 0; i < n; ++i) s += (double) p[i] * p[i];
            }
            return (float) std::sqrt (s / (double) (chans * n));
        }
    }

    bool Recorder::start (const RecorderConfig& c, double sampleRate, int maxBlock)
    {
        if (isRunning() || c.takes.empty()) return false;
        cfg = c;
        sr = sampleRate > 0 ? sampleRate : 48000.0;
        maxTakeLen = (int) ((preRollSec + juce::jmax (0.05, cfg.holdSec) + juce::jmax (0.05, cfg.releaseSec) + 0.25) * sr) + maxBlock + 64;
        const int chans = cfg.stereo ? 2 : 1;
        for (int i = 0; i < numBuffers; ++i)
        {
            takeBuf[(size_t) i].setSize (chans, maxTakeLen, false, true, false);
            busy[(size_t) i].store (false);
        }
        noiseBuf.setSize (chans, (int) (noiseSec * sr) + maxBlock, false, true, false);
        FinishedTake dummy;
        while (popFinished (dummy)) {}
        doneFifo.reset();
        listPos.store (0);
        recorded.store (0);
        progress.store (0.0f);
        noiseFloor.store (cfg.knownNoiseDb);
        phaseSamples = writePos = noteOnAt = noteOffAt = quietSamples = noisePos = 0;
        writeSlot = -1;
        sounding = -1;
        stopRequest.store (false);
        phaseNow.store ((int) (cfg.measureNoise ? Phase::noise : (cfg.program ? Phase::program : Phase::gap)));
        programSent = false;
        return true;
    }

    void Recorder::stop()
    {
        if (isRunning()) stopRequest.store (true);
    }

    bool Recorder::isRunning() const
    {
        const auto p = phase();
        return p != Phase::idle && p != Phase::done && p != Phase::aborted;
    }

    int Recorder::currentPlanIndex() const
    {
        const int i = listPos.load();
        return juce::isPositiveAndBelow (i, (int) cfg.takeIndex.size()) ? cfg.takeIndex[(size_t) i] : -1;
    }

    bool Recorder::popFinished (FinishedTake& t)
    {
        const auto scope = doneFifo.read (1);
        if (scope.blockSize1 > 0) { t = doneSlots[(size_t) scope.startIndex1]; return true; }
        if (scope.blockSize2 > 0) { t = doneSlots[(size_t) scope.startIndex2]; return true; }
        return false;
    }

    void Recorder::send (const juce::MidiMessage& m, juce::MidiBuffer& host, int offset)
    {
        if (cfg.toHost) host.addEvent (m, juce::jmax (0, offset));
        else sender.push (m);
    }

    void Recorder::allNotesOff (juce::MidiBuffer& host, int offset)
    {
        if (sounding >= 0) send (juce::MidiMessage::noteOff (cfg.channel, sounding), host, offset);
        sounding = -1;
        send (juce::MidiMessage::allNotesOff (cfg.channel), host, offset);
    }

    bool Recorder::beginTake()
    {
        for (int i = 0; i < numBuffers; ++i)
            if (! busy[(size_t) i].load())
            {
                busy[(size_t) i].store (true);
                writeSlot = i;
                writePos = 0;
                takePeak = 0.0f;
                quietSamples = 0;
                noteOnAt = (int) (preRollSec * sr);
                noteOffAt = noteOnAt + (int) (juce::jmax (0.05, cfg.holdSec) * sr);
                takeBuf[(size_t) i].clear();
                setPhase (Phase::hold);
                return true;
            }
        setPhase (Phase::waitBuffer);
        return false;
    }

    void Recorder::process (const juce::AudioBuffer<float>& input, int nIn, int n, juce::MidiBuffer& host)
    {
        nIn = juce::jmin (nIn, input.getNumChannels());
        float pk = 0.0f;
        for (int c = 0; c < nIn; ++c) pk = juce::jmax (pk, input.getMagnitude (c, 0, n));
        if (pk > peakHold.load()) peakHold.store (pk);

        auto ph = phase();
        if (stopRequest.exchange (false))
        {
            allNotesOff (host, 0);
            if (writeSlot >= 0) { busy[(size_t) writeSlot].store (false); writeSlot = -1; }
            setPhase (Phase::aborted);
            return;
        }
        if (ph == Phase::idle || ph == Phase::done || ph == Phase::aborted) return;

        const float noise = juce::Decibels::decibelsToGain (noiseFloor.load(), -150.0f);
        const float rmsNow = blockRms (input, nIn, n);
        phaseSamples += n;

        switch (ph)
        {
            case Phase::noise:
            {
                const int chans = noiseBuf.getNumChannels();
                const int count = juce::jmin (n, noiseBuf.getNumSamples() - noisePos);
                for (int c = 0; c < chans && nIn > 0; ++c)
                    noiseBuf.copyFrom (c, noisePos, input, juce::jmin (c, nIn - 1), 0, count);
                noisePos += count;
                if (noisePos >= (int) (noiseSec * sr))
                {
                    double s = 0.0;
                    for (int c = 0; c < chans; ++c)
                    {
                        const float* p = noiseBuf.getReadPointer (c);
                        for (int i = 0; i < noisePos; ++i) s += (double) p[i] * p[i];
                    }
                    const double rms = std::sqrt (s / (double) juce::jmax (1, noisePos * chans));
                    noiseFloor.store (juce::jmax (-120.0f, juce::Decibels::gainToDecibels ((float) rms, -120.0f)));
                    setPhase (cfg.program ? Phase::program : Phase::gap);
                }
                break;
            }

            case Phase::program:
                if (! programSent)
                {
                    programSent = true;
                    if (cfg.bankMsb >= 0) send (juce::MidiMessage::controllerEvent (cfg.channel, 0, cfg.bankMsb), host, 0);
                    if (cfg.bankLsb >= 0) send (juce::MidiMessage::controllerEvent (cfg.channel, 32, cfg.bankLsb), host, 0);
                    send (juce::MidiMessage::programChange (cfg.channel, juce::jlimit (0, 127, cfg.programNumber)), host, 0);
                }
                if (phaseSamples >= (int) (programWaitSec * sr)) setPhase (Phase::gap);
                break;

            case Phase::gap:
            {
                const float quietThr = juce::jmax (noise * 2.5f, juce::Decibels::decibelsToGain (-66.0f));
                quietSamples = rmsNow < quietThr ? quietSamples + n : 0;
                const bool waited = phaseSamples >= (int) (cfg.gapSec * sr);
                const bool quiet = quietSamples >= (int) (0.05 * sr);
                if ((waited && quiet) || phaseSamples >= (int) ((cfg.gapSec + 4.0) * sr))
                {
                    if (listPos.load() >= (int) cfg.takes.size()) { setPhase (Phase::done); break; }
                    beginTake();
                }
                break;
            }

            case Phase::waitBuffer:
                beginTake();
                break;

            case Phase::hold:
            case Phase::release:
            {
                auto& buf = takeBuf[(size_t) writeSlot];
                const int before = writePos;
                const int count = juce::jmin (n, maxTakeLen - writePos);
                for (int c = 0; c < buf.getNumChannels(); ++c)
                {
                    if (nIn <= 0) continue;
                    if (buf.getNumChannels() == 1 && nIn >= 2)
                    {
                        buf.copyFrom (0, writePos, input.getReadPointer (0), count, 0.5f);
                        buf.addFrom (0, writePos, input, 1, 0, count, 0.5f);
                    }
                    else buf.copyFrom (c, writePos, input, juce::jmin (c, nIn - 1), 0, count);
                }
                writePos += count;
                takePeak = juce::jmax (takePeak, pk);
                const auto& take = cfg.takes[(size_t) listPos.load()];

                if (sounding < 0 && ph == Phase::hold && writePos > noteOnAt)
                {
                    send (juce::MidiMessage::noteOn (cfg.channel, take.note, (juce::uint8) juce::jlimit (1, 127, take.velocity)), host, noteOnAt - before);
                    sounding = take.note;
                }
                if (ph == Phase::hold && sounding >= 0 && writePos > noteOffAt)
                {
                    send (juce::MidiMessage::noteOff (cfg.channel, sounding), host, noteOffAt - before);
                    sounding = -1;
                    quietSamples = 0;
                    setPhase (Phase::release);
                    ph = Phase::release;
                }

                const int releaseLen = (int) (juce::jmax (0.05, cfg.releaseSec) * sr);
                progress.store ((float) writePos / (float) juce::jmax (1, noteOffAt + releaseLen));

                bool finish = writePos >= maxTakeLen;
                if (ph == Phase::release)
                {
                    const float tailThr = juce::jmax (noise * 2.5f, takePeak * 0.001f, juce::Decibels::decibelsToGain (-96.0f));
                    quietSamples = rmsNow < tailThr ? quietSamples + n : 0;
                    const int since = writePos - noteOffAt;
                    if (since >= releaseLen) finish = true;
                    if (since > (int) (0.05 * sr) && quietSamples >= (int) (0.25 * sr)) finish = true;
                }

                if (finish)
                {
                    if (sounding >= 0) { send (juce::MidiMessage::noteOff (cfg.channel, sounding), host, n - 1); sounding = -1; }
                    FinishedTake f;
                    f.slot = writeSlot;
                    f.length = writePos;
                    f.noteOnAt = noteOnAt;
                    f.noteOffAt = juce::jmin (noteOffAt, writePos);
                    f.listIndex = listPos.load();
                    f.planIndex = cfg.takeIndex[(size_t) f.listIndex];
                    const auto scope = doneFifo.write (1);
                    if (scope.blockSize1 > 0) doneSlots[(size_t) scope.startIndex1] = f;
                    else if (scope.blockSize2 > 0) doneSlots[(size_t) scope.startIndex2] = f;
                    else busy[(size_t) writeSlot].store (false);   // cannot happen with 16 slots and 3 buffers
                    writeSlot = -1;
                    recorded.fetch_add (1);
                    progress.store (0.0f);
                    if (listPos.fetch_add (1) + 1 >= (int) cfg.takes.size()) setPhase (Phase::done);
                    else setPhase (Phase::gap);
                }
                break;
            }

            case Phase::idle:
            case Phase::done:
            case Phase::aborted:
                break;
        }
    }
}
