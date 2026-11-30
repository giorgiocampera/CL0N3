#pragma once
// CL0N3's own touches on the shared SWTD AUDIO look: lavender as the product colour,
// Fira Sans for all text (readable at small sizes). Fonts live in a SharedResourcePointer,
// so they are freed with the last window (no fonts in statics: some hosts hang on unload).

#include <BinaryData.h>

#include "SwtdTheme.h"

namespace cl0n3::ui
{
    namespace c
    {
        inline const juce::Colour lav      { 0xffb99bff };
        inline const juce::Colour lavSoft  { 0xffe2d6ff };
        inline const juce::Colour lavWell  { 0xff1f1830 };
        inline const juce::Colour lavEdge  { 0xff5b4a85 };
        inline const juce::Colour lavDim   { 0xff7b68a8 };
        inline const juce::Colour grid     { 0xff2a2e33 };
        inline const juce::Colour wave     { 0xffcbb8ff };
    }

    struct Fonts
    {
        juce::Typeface::Ptr regular, semi, bold, mono;
        Fonts()
        {
            regular = juce::Typeface::createSystemTypefaceFor (BinaryData::FiraSansRegular_ttf, BinaryData::FiraSansRegular_ttfSize);
            semi    = juce::Typeface::createSystemTypefaceFor (BinaryData::FiraSansSemiBold_ttf, BinaryData::FiraSansSemiBold_ttfSize);
            bold    = juce::Typeface::createSystemTypefaceFor (BinaryData::FiraSansBold_ttf, BinaryData::FiraSansBold_ttfSize);
            mono    = juce::Typeface::createSystemTypefaceFor (BinaryData::DejaVuSansMono_ttf, BinaryData::DejaVuSansMono_ttfSize);
        }
    };

    // All text sizes go through here: one place to make everything bigger or smaller.
    inline constexpr float printScale = 1.0f;

    inline juce::Font text (float h)  { juce::SharedResourcePointer<Fonts> f; return juce::Font (juce::FontOptions (f->regular).withHeight (h * printScale)); }
    inline juce::Font semi (float h)  { juce::SharedResourcePointer<Fonts> f; return juce::Font (juce::FontOptions (f->semi).withHeight (h * printScale)); }
    inline juce::Font bold (float h)  { juce::SharedResourcePointer<Fonts> f; return juce::Font (juce::FontOptions (f->bold).withHeight (h * printScale)); }
    inline juce::Font mono (float h)  { juce::SharedResourcePointer<Fonts> f; return juce::Font (juce::FontOptions (f->mono).withHeight (h * printScale)); }
    inline juce::Font label (float h = 13.0f) { return semi (h).withExtraKerningFactor (0.11f); }

    inline void drawLabel (juce::Graphics& g, const juce::String& s, juce::Rectangle<int> r,
                           juce::Justification j = juce::Justification::centredLeft,
                           juce::Colour col = swtd::colours::label)
    {
        g.setColour (col);
        g.setFont (label());
        g.drawFittedText (swtd::upper (s), r, j, 1, 0.85f);
    }

    // Word-wrapped text, returns the height used.
    inline int drawWrapped (juce::Graphics& g, const juce::String& s, juce::Rectangle<int> r, juce::Font f, juce::Colour col)
    {
        juce::AttributedString a;
        a.setText (s);
        a.setFont (f);
        a.setColour (col);
        a.setWordWrap (juce::AttributedString::byWord);
        a.setLineSpacing (2.0f);
        juce::TextLayout layout;
        layout.createLayout (a, (float) r.getWidth());
        layout.draw (g, r.toFloat().withHeight (juce::jmax ((float) r.getHeight(), layout.getHeight())));
        return (int) std::ceil (layout.getHeight());
    }

    class Look : public swtd::LookAndFeel
    {
    public:
        Look() : swtd::LookAndFeel (c::lav)
        {
            setColour (juce::PopupMenu::highlightedBackgroundColourId, c::lavWell);
            setColour (juce::PopupMenu::highlightedTextColourId, c::lavSoft);
            setColour (juce::TextButton::buttonOnColourId, c::lavWell);
            setColour (juce::TextButton::textColourOnId, c::lavSoft);
            setColour (juce::TextEditor::backgroundColourId, swtd::colours::inset);
            setColour (juce::TextEditor::outlineColourId, swtd::colours::borderHi);
            setColour (juce::TextEditor::focusedOutlineColourId, c::lavEdge);
            setColour (juce::TextEditor::textColourId, swtd::colours::text);
            setColour (juce::TextEditor::highlightColourId, c::lavWell.brighter (0.3f));
            setColour (juce::CaretComponent::caretColourId, c::lav);
            setDefaultSansSerifTypeface (fonts->regular);
        }

        juce::Typeface::Ptr getTypefaceForFont (const juce::Font& f) override
        {
            if (f.getTypefaceName() == juce::Font::getDefaultMonospacedFontName()) return fonts->mono;
            if (f.isBold()) return fonts->semi;
            return fonts->regular;
        }

        juce::Font getComboBoxFont (juce::ComboBox&) override { return text (15.0f); }
        juce::Font getPopupMenuFont() override               { return text (15.0f); }
        juce::Font getTextButtonFont (juce::TextButton&, int h) override
        {
            return label (juce::jmin (14.0f, (float) h * 0.44f)).withExtraKerningFactor (0.12f);
        }

        void drawButtonBackground (juce::Graphics& g, juce::Button& b, const juce::Colour&, bool over, bool down) override
        {
            const bool solid = b.getProperties().getWithDefault ("solid", false);
            const bool danger = b.getProperties().getWithDefault ("danger", false);
            const bool on = b.getToggleState() || solid;
            auto r = b.getLocalBounds().toFloat().reduced (0.5f);
            auto fill = danger ? swtd::colours::dangerWell : (on ? c::lavWell : swtd::colours::key);
            if (! b.isEnabled()) fill = fill.withMultipliedAlpha (0.5f);
            if (down) fill = fill.darker (0.25f);
            else if (over) fill = fill.brighter (0.1f);
            g.setColour (fill);
            g.fillRoundedRectangle (r, 4.0f);
            g.setColour (danger ? swtd::colours::danger.withAlpha (0.6f) : (on ? c::lavEdge : swtd::colours::borderHi));
            g.drawRoundedRectangle (r, 4.0f, 1.0f);
            g.setColour (juce::Colours::white.withAlpha (0.05f));
            g.drawHorizontalLine ((int) r.getY() + 1, r.getX() + 4, r.getRight() - 4);
            if (b.getProperties().getWithDefault ("led", false))
                swtd::drawLed (g, { r.getX() + 13.0f, r.getCentreY() }, 7.0f, c::lav, b.getToggleState());
        }

        void drawButtonText (juce::Graphics& g, juce::TextButton& b, bool, bool) override
        {
            const bool on = b.getToggleState() || (bool) b.getProperties().getWithDefault ("solid", false);
            const bool danger = b.getProperties().getWithDefault ("danger", false);
            const float big = b.getProperties().getWithDefault ("big", 0.0f);
            g.setFont (big > 0.0f ? bold (big).withExtraKerningFactor (0.14f) : getTextButtonFont (b, b.getHeight()));
            auto col = danger ? swtd::colours::dangerSoft : (on ? c::lavSoft : swtd::colours::textMuted);
            g.setColour (col.withMultipliedAlpha (b.isEnabled() ? 1.0f : 0.45f));
            auto r = b.getLocalBounds().reduced (6, 0);
            if (b.getProperties().getWithDefault ("plainText", false))
            {
                // A path: as written, the end (the folder's own name) stays visible.
                auto s = b.getButtonText();
                g.setFont (text (14.0f));
                g.setColour (swtd::colours::text.withMultipliedAlpha (b.isEnabled() ? 1.0f : 0.45f));
                r = r.reduced (4, 0);
                const auto f = text (14.0f);
                if (juce::GlyphArrangement::getStringWidth (f, s) > (float) r.getWidth())
                {
                    while (s.length() > 4 && juce::GlyphArrangement::getStringWidth (f, juce::String::fromUTF8 ("\xE2\x80\xA6") + s) > (float) r.getWidth())
                        s = s.substring (1);
                    s = juce::String::fromUTF8 ("\xE2\x80\xA6") + s;
                }
                g.drawText (s, r, juce::Justification::centredLeft, false);
                return;
            }
            if (b.getProperties().getWithDefault ("led", false)) r.removeFromLeft (16);
            g.drawFittedText (swtd::upper (b.getButtonText()), r, juce::Justification::centred, 1, 0.8f);
        }

        void drawComboBox (juce::Graphics& g, int w, int h, bool, int, int, int, int, juce::ComboBox& box) override
        {
            auto r = juce::Rectangle<float> (0, 0, (float) w, (float) h).reduced (0.5f);
            g.setColour (swtd::colours::inset);
            g.fillRoundedRectangle (r, 4.0f);
            g.setColour (box.isMouseOver (true) ? swtd::colours::textOff : swtd::colours::borderHi);
            g.drawRoundedRectangle (r, 4.0f, 1.0f);
            juce::Path p;
            const float cx = (float) w - 14.0f, cy = (float) h * 0.5f;
            p.addTriangle (cx - 4.5f, cy - 2.0f, cx + 4.5f, cy - 2.0f, cx, cy + 3.5f);
            g.setColour (swtd::colours::textMuted);
            g.fillPath (p);
        }

        void positionComboBoxText (juce::ComboBox& box, juce::Label& l) override
        {
            l.setBounds (8, 1, box.getWidth() - 30, box.getHeight() - 2);
            l.setFont (getComboBoxFont (box));
        }

        void fillTextEditorBackground (juce::Graphics& g, int w, int h, juce::TextEditor&) override
        {
            g.setColour (swtd::colours::inset);
            g.fillRoundedRectangle (juce::Rectangle<float> ((float) w, (float) h).reduced (0.5f), 4.0f);
        }

        void drawTextEditorOutline (juce::Graphics& g, int w, int h, juce::TextEditor& t) override
        {
            g.setColour (t.hasKeyboardFocus (true) ? c::lavEdge : swtd::colours::borderHi);
            g.drawRoundedRectangle (juce::Rectangle<float> ((float) w, (float) h).reduced (0.5f), 4.0f, 1.0f);
        }

    private:
        juce::SharedResourcePointer<Fonts> fonts;
    };
}
