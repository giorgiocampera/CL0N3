#pragma once

#include <juce_audio_processors/juce_audio_processors.h>

#include "Look.h"
#include "Processor.h"
#include "SectionZoom.h"
#include "Widgets.h"

namespace cl0n3
{
    class Editor : public juce::AudioProcessorEditor, private juce::Timer
    {
    public:
        explicit Editor (Processor&);
        ~Editor() override;

        void paint (juce::Graphics&) override;
        void resized() override;

        static constexpr int baseW = 1200, baseH = 800;

    private:
        class Content;
        void timerCallback() override;

        Processor& proc;
        ui::Look look;
        std::unique_ptr<juce::PropertiesFile> settings;
        std::unique_ptr<Content> content;
        std::unique_ptr<szoom::Driver> zoom;

        JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (Editor)
    };
}
