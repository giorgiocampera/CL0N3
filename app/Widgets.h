#pragma once
// CL0N3 controls: value stepper, take grid, waveform of a take, input meter, key strip.

#include <juce_gui_basics/juce_gui_basics.h>

#include "Look.h"
#include "Session.h"

namespace cl0n3::ui
{
    // A small LCD-like value with − / + zones, drag, wheel, double-click resets. Right-click: onRightClick.
    class Stepper : public juce::Component, public juce::SettableTooltipClient
    {
    public:
        Stepper (juce::String labelText, int lo, int hi, int def);

        std::function<juce::String (int)> textFromValue = [] (int v) { return juce::String (v); };
        std::function<void (int)> onChange;
        std::function<void()> onRightClick;

        int getValue() const { return value; }
        void setValue (int v, bool notify = false);
        void setRange (int newLo, int newHi) { lo = newLo; hi = newHi; setValue (value); }
        int bigStep = 10;

        void paint (juce::Graphics&) override;
        void mouseDown (const juce::MouseEvent&) override;
        void mouseDrag (const juce::MouseEvent&) override;
        void mouseUp (const juce::MouseEvent&) override;
        void mouseDoubleClick (const juce::MouseEvent&) override;
        void mouseWheelMove (const juce::MouseEvent&, const juce::MouseWheelDetails&) override;
        void mouseEnter (const juce::MouseEvent&) override { repaint(); }
        void mouseExit (const juce::MouseEvent&) override { repaint(); }

    private:
        juce::String label;
        int lo, hi, def, value;
        int dragStart = 0, downX = 0;
        bool dragged = false;
        float wheelAcc = 0.0f;
        int zoneWidth() const { return juce::jmin (26, getWidth() / 4); }
    };

    // Every planned take as a cell: columns = notes, rows = velocity layers (round robins side by side).
    class TakeGrid : public juce::Component, public juce::SettableTooltipClient
    {
    public:
        void setPlan (const PlanSettings&);
        void setStatus (std::map<TakeKey, TakeStatus> s, int recordingIndex, float pulse);
        void paint (juce::Graphics&) override;
        void mouseDown (const juce::MouseEvent&) override;
        void mouseMove (const juce::MouseEvent&) override;
        void mouseExit (const juce::MouseEvent&) override { hover = -1; repaint(); }

        std::function<void (const TakeKey&)> onSelect;
        std::function<void (const TakeKey&)> onRetake;
        int selected = -1;

    private:
        juce::Rectangle<float> cellRect (int planIndex) const;
        int cellAt (juce::Point<float>) const;
        juce::Rectangle<float> gridArea() const;
        std::vector<Take> takes;
        std::vector<int> notes, vels;
        int rrs = 1;
        std::map<TakeKey, TakeStatus> status;
        int recording = -1, hover = -1;
        float pulse = 0.0f;
    };

    // The cleaned take: waveform, note-off, loop region.
    class WaveView : public juce::Component
    {
    public:
        void setOverview (Overview o, const TakeStatus* st) { ov = std::move (o); hasStatus = st != nullptr; if (st) status = *st; repaint(); }
        void setLive (float progress, bool on) { live = on; liveProgress = progress; repaint(); }
        void paint (juce::Graphics&) override;

    private:
        Overview ov;
        TakeStatus status;
        bool hasStatus = false, live = false;
        float liveProgress = 0.0f;
    };

    // Input level with peak hold and the noise floor marked.
    class Meter : public juce::Component
    {
    public:
        void push (float peak, float noiseDb, bool noiseKnown);
        void paint (juce::Graphics&) override;

    private:
        float level = -120.0f, hold = -120.0f, noise = -120.0f;
        int holdTicks = 0;
        bool noiseOk = false;
        static float toX (float db) { return juce::jlimit (0.0f, 1.0f, (db + 72.0f) / 72.0f); }
    };

    // The keyboard 0..127 with the sampled notes and their key ranges.
    class KeyStrip : public juce::Component
    {
    public:
        void setNotes (std::vector<int> n) { notes = std::move (n); repaint(); }
        void paint (juce::Graphics&) override;

    private:
        std::vector<int> notes;
    };
}
