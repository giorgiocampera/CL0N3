#include "Widgets.h"

namespace cl0n3::ui
{
    using namespace swtd::colours;

    // ---- Stepper ----------------------------------------------------------------------------------
    Stepper::Stepper (juce::String l, int lo_, int hi_, int d)
        : label (std::move (l)), lo (lo_), hi (hi_), def (d), value (d) {}

    void Stepper::setValue (int v, bool notify)
    {
        v = juce::jlimit (lo, hi, v);
        if (v == value) return;
        value = v;
        repaint();
        if (notify && onChange) onChange (value);
    }

    void Stepper::paint (juce::Graphics& g)
    {
        auto r = getLocalBounds();
        if (label.isNotEmpty()) drawLabel (g, label, r.removeFromTop (20));
        auto box = r.toFloat().reduced (0.5f);
        g.setColour (isEnabled() ? inset : inset.withAlpha (0.5f));
        g.fillRoundedRectangle (box, 4.0f);
        g.setColour (isMouseOver() ? borderHi.brighter (0.25f) : border);
        g.drawRoundedRectangle (box, 4.0f, 1.0f);

        auto inner = r.reduced (2);
        const int zone = zoneWidth();
        g.setFont (bold (17.0f));
        g.setColour (value > lo && isEnabled() ? textMuted : textOff);
        g.drawText (juce::String::fromUTF8 ("\xE2\x88\x92"), inner.removeFromLeft (zone), juce::Justification::centred);
        g.setColour (value < hi && isEnabled() ? textMuted : textOff);
        g.drawText ("+", inner.removeFromRight (zone), juce::Justification::centred);
        g.setColour (isEnabled() ? c::lavSoft : textOff);
        g.setFont (mono (15.0f));
        g.drawFittedText (textFromValue (value), inner, juce::Justification::centred, 1, 0.75f);
    }

    void Stepper::mouseDown (const juce::MouseEvent& e)
    {
        dragStart = value; dragged = false; downX = e.x;
        if (e.mods.isPopupMenu()) { dragged = true; if (onRightClick) onRightClick(); }
    }

    void Stepper::mouseDrag (const juce::MouseEvent& e)
    {
        if (e.mods.isPopupMenu()) return;
        const int dy = -e.getDistanceFromDragStartY();
        if (std::abs (dy) < 3 && ! dragged) return;
        dragged = true;
        const double perPixel = (hi - lo) > 200 ? 1.0 : ((hi - lo) > 40 ? 0.35 : 0.12);
        setValue (dragStart + (int) std::round (dy * perPixel), true);
    }

    void Stepper::mouseUp (const juce::MouseEvent& e)
    {
        if (dragged || e.mouseWasDraggedSinceMouseDown() || e.mods.isPopupMenu()) return;
        const int step = e.mods.isShiftDown() ? bigStep : 1;
        if (downX < zoneWidth() + 2) setValue (value - step, true);
        else if (downX > getWidth() - zoneWidth() - 2) setValue (value + step, true);
    }

    void Stepper::mouseDoubleClick (const juce::MouseEvent& e)
    {
        if (e.x >= zoneWidth() && e.x <= getWidth() - zoneWidth()) setValue (def, true);
    }

    void Stepper::mouseWheelMove (const juce::MouseEvent& e, const juce::MouseWheelDetails& w)
    {
        wheelAcc += w.deltaY * 8.0f;
        const int steps = (int) wheelAcc;
        if (steps == 0) return;
        wheelAcc -= (float) steps;
        setValue (value + steps * (e.mods.isShiftDown() ? bigStep : 1), true);
    }

    // ---- Take grid --------------------------------------------------------------------------------
    void TakeGrid::setPlan (const PlanSettings& p)
    {
        auto t = plannedTakes (p);
        auto n = plannedNotes (p);
        auto v = plannedVelocities (p);
        const int r = juce::jlimit (1, 4, p.roundRobins);
        if (n == notes && v == vels && r == rrs && t.size() == takes.size()) return;
        takes = std::move (t); notes = std::move (n); vels = std::move (v); rrs = r;
        selected = hover = -1;
        repaint();
    }

    void TakeGrid::setStatus (std::map<TakeKey, TakeStatus> s, int rec, float p)
    {
        const bool changed = s.size() != status.size() || rec != recording || rec >= 0;
        status = std::move (s);
        recording = rec;
        pulse = p;
        if (changed) repaint();
    }

    juce::Rectangle<float> TakeGrid::gridArea() const
    {
        return getLocalBounds().toFloat().withTrimmedLeft (46.0f).withTrimmedBottom (22.0f);
    }

    juce::Rectangle<float> TakeGrid::cellRect (int i) const
    {
        if (! juce::isPositiveAndBelow (i, (int) takes.size()) || notes.empty() || vels.empty()) return {};
        const auto area = gridArea();
        const int layers = (int) vels.size();
        const int noteIdx = i / (layers * rrs);
        const int layer = (i / rrs) % layers;
        const int rr = i % rrs;
        const float cw = area.getWidth() / (float) notes.size();
        const float ch = juce::jmin (46.0f, area.getHeight() / (float) layers);
        const float top = area.getY() + (area.getHeight() - ch * layers) * 0.5f;
        auto cell = juce::Rectangle<float> (area.getX() + cw * noteIdx, top + ch * (layers - 1 - layer), cw, ch).reduced (cw > 12 ? 1.5f : 0.75f, 2.0f);
        const float sub = cell.getWidth() / (float) rrs;
        return cell.withX (cell.getX() + sub * rr).withWidth (rrs > 1 ? sub - (sub > 6 ? 1.0f : 0.0f) : sub);
    }

    int TakeGrid::cellAt (juce::Point<float> p) const
    {
        for (int i = 0; i < (int) takes.size(); ++i)
            if (cellRect (i).expanded (1.0f).contains (p)) return i;
        return -1;
    }

    void TakeGrid::paint (juce::Graphics& g)
    {
        if (takes.empty()) return;
        const auto area = gridArea();
        const int layers = (int) vels.size();

        // Velocity labels.
        for (int l = 0; l < layers; ++l)
        {
            const auto r = cellRect (l * rrs);
            g.setColour (swtd::colours::label);
            g.setFont (mono (12.5f));
            g.drawText ("v" + juce::String (vels[(size_t) l]), juce::Rectangle<float> (0, r.getY(), 42, r.getHeight()), juce::Justification::centredRight);
        }
        // Note names under the columns (every C, or every column when there is room).
        const float cw = area.getWidth() / (float) notes.size();
        for (size_t k = 0; k < notes.size(); ++k)
        {
            const bool show = cw >= 30.0f || notes[k] % 12 == 0 || k == 0 || k + 1 == notes.size();
            if (! show) continue;
            g.setColour (notes[k] % 12 == 0 ? swtd::colours::textMuted : swtd::colours::label);
            g.setFont (mono (12.0f));
            auto r = juce::Rectangle<float> (area.getX() + cw * (float) k + cw * 0.5f - 22.0f, area.getBottom() + 3.0f, 44.0f, 16.0f);
            g.drawText (juce::String (noteName (notes[k])), r, juce::Justification::centred);
        }

        for (int i = 0; i < (int) takes.size(); ++i)
        {
            const auto& t = takes[(size_t) i];
            auto r = cellRect (i);
            auto it = status.find ({ t.note, t.velocity, t.rr });
            juce::Colour fill = key, edge = border;
            if (i == recording)
            {
                fill = c::lav.withAlpha (0.35f + 0.45f * pulse);
                edge = c::lav;
            }
            else if (it != status.end())
            {
                const auto& st = it->second;
                if (st.silent)       { fill = swtd::colours::well; edge = textOff; }
                else if (st.clipped) { fill = dangerWell; edge = danger.withAlpha (0.8f); }
                else
                {
                    // Brighter for louder takes.
                    const float k = juce::jlimit (0.0f, 1.0f, (st.peakDb + 48.0f) / 48.0f);
                    fill = c::lavWell.interpolatedWith (c::lavDim, 0.25f + 0.6f * k);
                    edge = c::lavEdge;
                }
            }
            g.setColour (fill);
            g.fillRoundedRectangle (r, 2.0f);
            g.setColour (i == selected ? c::lavSoft : (i == hover ? borderHi.brighter (0.4f) : edge));
            g.drawRoundedRectangle (r, 2.0f, i == selected ? 1.6f : 1.0f);
            if (it != status.end() && it->second.silent && r.getWidth() > 6)
            {
                g.setColour (textOff);
                g.drawLine (r.getX() + 3, r.getBottom() - 3, r.getRight() - 3, r.getY() + 3, 1.0f);
            }
            if (it != status.end() && it->second.looped && r.getWidth() > 9)
            {
                g.setColour (c::lavSoft.withAlpha (0.8f));
                g.fillEllipse (juce::Rectangle<float> (4.0f, 4.0f).withCentre ({ r.getRight() - 5.0f, r.getY() + 5.0f }));
            }
        }
    }

    void TakeGrid::mouseMove (const juce::MouseEvent& e)
    {
        const int h = cellAt (e.position);
        if (h == hover) return;
        hover = h;
        juce::String tip;
        if (h >= 0)
        {
            const auto& t = takes[(size_t) h];
            tip = juce::String (noteName (t.note)) + juce::String::fromUTF8 (" \xC2\xB7 velocity ") + juce::String (t.velocity);
            if (rrs > 1) tip << juce::String::fromUTF8 (" \xC2\xB7 round robin ") << (t.rr + 1);
            auto it = status.find ({ t.note, t.velocity, t.rr });
            if (it == status.end()) tip << "  (not recorded yet)";
            else if (it->second.silent) tip << "  silent: the synth didn't answer";
            else
            {
                tip << "  " << juce::String (it->second.peakDb, 1) << " dB peak, " << juce::String (it->second.latencyMs, 1) << " ms latency";
                if (it->second.clipped) tip << ", CLIPPED";
                if (it->second.looped) tip << ", loop " << juce::String ((int) std::round (it->second.loopScore * 100.0)) << " %";
            }
            tip << ". Right-click: record again.";
        }
        setTooltip (tip);
        repaint();
    }

    void TakeGrid::mouseDown (const juce::MouseEvent& e)
    {
        const int i = cellAt (e.position);
        if (i < 0) return;
        const auto& t = takes[(size_t) i];
        const TakeKey k { t.note, t.velocity, t.rr };
        if (e.mods.isPopupMenu())
        {
            juce::PopupMenu m;
            m.addItem (1, "Record " + juce::String (noteName (t.note)) + " v" + juce::String (t.velocity) + " again");
            m.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (this).withMousePosition(),
                             [this, k] (int r) { if (r == 1 && onRetake) onRetake (k); });
            return;
        }
        selected = i;
        repaint();
        if (onSelect) onSelect (k);
    }

    // ---- Wave view --------------------------------------------------------------------------------
    void WaveView::paint (juce::Graphics& g)
    {
        auto r = getLocalBounds().toFloat();
        g.setColour (inset);
        g.fillRoundedRectangle (r, 5.0f);
        g.setColour (border);
        g.drawRoundedRectangle (r.reduced (0.5f), 5.0f, 1.0f);

        auto head = r.removeFromTop (30.0f).reduced (12.0f, 0.0f);
        auto wave = r.reduced (10.0f, 8.0f);
        auto marks = wave.removeFromTop (18.0f);       // loop label row
        auto offRow = wave.removeFromBottom (18.0f);   // note-off label row
        if (ov.valid)
        {
            g.setColour (c::grid);
            g.drawHorizontalLine ((int) wave.getCentreY(), wave.getX(), wave.getRight());
        }

        if (! ov.valid)
        {
            g.setColour (textOff);
            g.setFont (text (15.0f));
            g.drawText (live ? juce::String ("Recording") + juce::String::fromUTF8 (" \xE2\x80\xA6") : juce::String ("The last take appears here."),
                        wave, juce::Justification::centred);
        }
        else
        {
            const float w = wave.getWidth();
            const int bins = (int) ov.hi.size();
            if (ov.loopEnd > ov.loopStart && ov.loopStart >= 0.0f)
            {
                auto lr = juce::Rectangle<float> (wave.getX() + ov.loopStart * w, marks.getY(), (ov.loopEnd - ov.loopStart) * w, wave.getBottom() - marks.getY());
                g.setColour (c::lav.withAlpha (0.1f));
                g.fillRect (lr);
                g.setColour (c::lav.withAlpha (0.55f));
                g.drawVerticalLine ((int) lr.getX(), lr.getY(), lr.getBottom());
                g.drawVerticalLine ((int) lr.getRight(), lr.getY(), lr.getBottom());
                drawLabel (g, "Loop", lr.withHeight (marks.getHeight()).withTrimmedLeft (6.0f).toNearestInt(), juce::Justification::centredLeft, c::lav);
            }
            float peak = 0.0f;
            for (int b = 0; b < bins; ++b) peak = juce::jmax (peak, -ov.lo[(size_t) b], ov.hi[(size_t) b]);
            const float scale = peak > 1.0e-6f ? 0.92f / peak : 1.0f;   // shown normalised
            juce::Path p;
            for (int b = 0; b < bins; ++b)
            {
                const float x = wave.getX() + w * (float) b / (float) bins;
                const float y1 = wave.getCentreY() - ov.hi[(size_t) b] * scale * wave.getHeight() * 0.5f;
                const float y2 = wave.getCentreY() - ov.lo[(size_t) b] * scale * wave.getHeight() * 0.5f;
                p.addRectangle (x, y1, juce::jmax (1.0f, w / (float) bins), juce::jmax (1.0f, y2 - y1));
            }
            g.setColour (hasStatus && status.clipped ? dangerSoft : c::wave);
            g.fillPath (p);
            if (ov.noteOff >= 0.0f)
            {
                const float x = wave.getX() + ov.noteOff * w;
                g.setColour (textMuted.withAlpha (0.8f));
                const float dash[] = { 4.0f, 3.0f };
                g.drawDashedLine ({ x, wave.getY(), x, offRow.getBottom() }, dash, 2, 1.0f);
                drawLabel (g, "Note off", juce::Rectangle<float> (x + 5.0f, offRow.getY(), 90.0f, offRow.getHeight()).toNearestInt(), juce::Justification::centredLeft, textMuted);
            }

            juce::String h = juce::String (noteName (ov.key.note)) + "   v" + juce::String (ov.key.velocity);
            g.setColour (swtd::colours::text);
            g.setFont (bold (17.0f));
            g.drawText (h, head, juce::Justification::centredLeft);
            juce::String facts = juce::String (ov.seconds, 2) + " s";
            if (hasStatus)
            {
                if (status.silent) facts = "silent";
                else
                {
                    facts << juce::String::fromUTF8 ("  \xC2\xB7  ") << juce::String (status.peakDb, 1) << " dB";
                    facts << juce::String::fromUTF8 ("  \xC2\xB7  ") << juce::String (status.latencyMs, 1) << " ms";
                    if (status.clipped) facts << juce::String::fromUTF8 ("  \xC2\xB7  CLIPPED");
                }
            }
            g.setColour (hasStatus && status.clipped ? dangerSoft : textMuted);
            g.setFont (mono (13.0f));
            g.drawText (facts, head, juce::Justification::centredRight);
        }

        if (live)
        {
            auto bar = getLocalBounds().toFloat().removeFromBottom (3.0f).reduced (6.0f, 0.0f);
            g.setColour (c::lav.withAlpha (0.25f));
            g.fillRect (bar);
            g.setColour (c::lav);
            g.fillRect (bar.withWidth (bar.getWidth() * juce::jlimit (0.0f, 1.0f, liveProgress)));
        }
    }

    // ---- Meter ------------------------------------------------------------------------------------
    void Meter::push (float peak, float noiseDb, bool known)
    {
        const float db = juce::Decibels::gainToDecibels (peak, -120.0f);
        level = db > level ? db : juce::jmax (db, level - 2.5f);
        if (db >= hold) { hold = db; holdTicks = 30; }
        else if (--holdTicks <= 0) hold = juce::jmax (-120.0f, hold - 1.5f);
        noise = noiseDb;
        noiseOk = known;
        repaint();
    }

    void Meter::paint (juce::Graphics& g)
    {
        auto r = getLocalBounds().toFloat();
        auto bar = r.removeFromTop (14.0f);
        g.setColour (inset);
        g.fillRoundedRectangle (bar, 3.0f);
        auto fill = bar.reduced (2.0f);
        const float w = fill.getWidth();
        const float x = toX (level) * w;
        juce::ColourGradient cg (good.withAlpha (0.85f), fill.getX(), 0, danger, fill.getRight(), 0, false);
        cg.addColour (toX (-12.0f), good.withAlpha (0.85f));
        cg.addColour (toX (-6.0f), warn);
        g.setGradientFill (cg);
        g.fillRect (fill.withWidth (x));
        g.setColour (hold > -1.0f ? danger : textMuted);
        g.fillRect (fill.getX() + toX (hold) * w - 1.0f, fill.getY(), 2.0f, fill.getHeight());
        if (noiseOk)
        {
            g.setColour (c::lav);
            g.fillRect (fill.getX() + toX (noise) * w - 1.0f, bar.getY(), 2.0f, bar.getHeight());
        }
        g.setColour (border);
        g.drawRoundedRectangle (bar.reduced (0.5f), 3.0f, 1.0f);

        g.setFont (mono (11.5f));
        for (float db : { -60.0f, -48.0f, -36.0f, -24.0f, -12.0f, -6.0f, 0.0f })
        {
            const float tx = fill.getX() + toX (db) * w;
            g.setColour (textOff);
            g.drawText (juce::String ((int) db), juce::Rectangle<float> (tx - 16.0f, r.getY() + 2.0f, 32.0f, 14.0f), juce::Justification::centred);
        }
    }

    // ---- Key strip --------------------------------------------------------------------------------
    void KeyStrip::paint (juce::Graphics& g)
    {
        auto r = getLocalBounds().toFloat();
        const float kw = r.getWidth() / 128.0f;
        auto keys = r.withTrimmedBottom (16.0f);
        const auto zones = keyZones (notes);
        for (size_t z = 0; z < zones.size(); ++z)
        {
            auto zr = juce::Rectangle<float> (keys.getX() + kw * zones[z].lo, keys.getY(), kw * (zones[z].hi - zones[z].lo + 1), keys.getHeight());
            g.setColour (z % 2 == 0 ? c::lavWell : c::lavWell.brighter (0.25f));
            g.fillRect (zr);
        }
        for (int k = 0; k < 128; ++k)
        {
            const int pc = k % 12;
            const bool black = pc == 1 || pc == 3 || pc == 6 || pc == 8 || pc == 10;
            if (black)
            {
                g.setColour (juce::Colours::black.withAlpha (0.45f));
                g.fillRect (keys.getX() + kw * k, keys.getY(), kw, keys.getHeight() * 0.55f);
            }
            if (pc == 0)
            {
                g.setColour (c::grid);
                g.fillRect (keys.getX() + kw * k, keys.getY(), 1.0f, keys.getHeight());
            }
        }
        for (int n : notes)
        {
            g.setColour (c::lav);
            g.fillRect (keys.getX() + kw * n, keys.getY(), juce::jmax (1.5f, kw), keys.getHeight());
        }
        g.setColour (border);
        g.drawRect (keys, 1.0f);
        g.setFont (mono (11.5f));
        for (int k = 12; k < 128; k += 24)
        {
            g.setColour (textOff);
            g.drawText (juce::String (noteName (k)), juce::Rectangle<float> (keys.getX() + kw * k - 20.0f, keys.getBottom() + 1.0f, 40.0f, 14.0f), juce::Justification::centred);
        }
    }
}
