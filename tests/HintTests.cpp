// Copyright (c) 2026 Guacrs
// SPDX-License-Identifier: GPL-3.0-or-later

#include "PluginProcessor.h"
#include "UI/BandEdit.h"
#include "UI/EqDisplay.h"
#include "UI/HelpHints.h"
#include "UI/PluginEditor.h"

#include <catch2/catch_test_macros.hpp>

namespace
{

void collectControls(juce::Component& parent, std::vector<juce::Component*>& out)
{
    for (auto* child : parent.getChildren())
    {
        if (dynamic_cast<juce::Button*>(child) != nullptr
            || dynamic_cast<juce::Slider*>(child) != nullptr
            || dynamic_cast<juce::ComboBox*>(child) != nullptr)
        {
            out.push_back(child);
            continue; // a control's own parts (a slider's text box) need no hint
        }

        collectControls(*child, out);
    }
}

} // namespace

TEST_CASE("Every button, knob, and menu in the editor has a hint")
{
    lindir::LindirEQAudioProcessor processor;
    lindir::applyDraft(processor.getState(), 0, lindir::draftAt(400.0f, 3.0f));
    lindir::PluginEditor editor(processor);
    editor.selectBand(0);

    std::vector<juce::Component*> controls;
    collectControls(editor, controls);
    REQUIRE(controls.size() > 20);

    for (auto* control : controls)
    {
        auto* client = dynamic_cast<juce::TooltipClient*>(control);
        INFO(control->getName() << " " << typeid(*control).name());
        REQUIRE(client != nullptr);
        CHECK(client->getTooltip().isNotEmpty());
    }
}

TEST_CASE("The plot hint follows what is under the pointer")
{
    lindir::LindirEQAudioProcessor processor;
    lindir::applyDraft(processor.getState(), 0, lindir::draftAt(100.0f, 6.0f));
    lindir::EqDisplay display(processor);
    display.setSize(1000, 600);

    // The same mapping the display uses for its plot.
    lindir::GraphMap map;
    auto area = display.getLocalBounds().toFloat().reduced(8.0f);
    map.left = area.getX() + 46.0f;
    map.right = area.getRight() - 14.0f;
    map.top = area.getY() + 14.0f;
    map.bottom = area.getBottom() - 58.0f;
    map.visibleRangeDb = static_cast<float>(processor.getState().getDisplayRangeDb());

    const juce::Point<float> node { map.xForHz(100.0f), map.yForDb(6.0f) };
    CHECK(display.hintAt(node) == juce::String(lindir::hints::plotNode));

    const juce::Point<float> empty { map.xForHz(5000.0f), map.yForDb(-0.6f * map.visibleRangeDb) };
    CHECK(display.hintAt(empty) == juce::String(lindir::hints::plotEmpty));

    CHECK(display.hintAt({ 2.0f, 2.0f }).isEmpty());
}

TEST_CASE("Help hints can be turned off and the choice is kept with the session")
{
    lindir::LindirEQAudioProcessor processor;

    {
        lindir::PluginEditor editor(processor);
        CHECK(editor.hintsEnabled());
        CHECK(editor.hasTooltipWindow());
        editor.setHintsEnabled(false);
        CHECK_FALSE(editor.hasTooltipWindow());
    }

    juce::MemoryBlock block;
    processor.getStateInformation(block);
    lindir::LindirEQAudioProcessor restored;
    restored.setStateInformation(block.getData(), static_cast<int>(block.getSize()));
    lindir::PluginEditor editor(restored);
    CHECK_FALSE(editor.hintsEnabled());
    CHECK_FALSE(editor.hasTooltipWindow());
    editor.setHintsEnabled(true);
    CHECK(editor.hasTooltipWindow());
}
