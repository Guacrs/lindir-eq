// Copyright (c) 2026 Guacrs
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include "UiPalette.h"

#include <juce_gui_basics/juce_gui_basics.h>

#include <cmath>
#include <functional>

namespace lindir
{

// Tall stereo output meter. The bars follow the latest block peak. The numbers
// and the tick are the held peak. A click, other than the auto-gain button,
// asks the processor to drop the hold on the next audio block.
class OutputMeter : public juce::Component,
                     public juce::SettableTooltipClient
{
public:
    OutputMeter()
    {
        autoButton.setClickingTogglesState(true);
        autoButton.setButtonText("Auto");
        autoButton.setTooltip("Auto gain. Smooth makeup before the output gain, from the EQ curve. Off keeps the previous level.");
        addAndMakeVisible(autoButton);
        setMouseCursor(juce::MouseCursor::PointingHandCursor);
        setTooltip("Output level. Click to reset the peak hold.");
    }

    juce::TextButton autoButton;

    std::function<void()> onResetHold;

    void setLevels(int channelCountIn, const float* blockPeakIn, const float* heldPeakIn, float makeupDbIn, bool autoOn) noexcept
    {
        channels = std::max(0, std::min(2, channelCountIn));
        makeupDb = makeupDbIn;
        showMakeup = autoOn;

        for (int channel = 0; channel < 2; ++channel)
        {
            const float target = blockPeakIn != nullptr ? std::max(0.0f, blockPeakIn[channel]) : 0.0f;
            const float coefficient = target > shown[channel] ? 0.65f : 0.22f;
            shown[channel] += (target - shown[channel]) * coefficient;
            held[channel] = heldPeakIn != nullptr ? std::max(0.0f, heldPeakIn[channel]) : 0.0f;
        }

        repaint();
    }

    void paint(juce::Graphics& g) override
    {
        auto bounds = getLocalBounds().toFloat().reduced(4.0f, 2.0f);
        g.setColour(palette::card);
        g.fillRoundedRectangle(bounds, 8.0f);

        auto content = getLocalBounds().reduced(8, 6);
        content.removeFromTop(28);

        if (showMakeup)
        {
            auto makeupRow = content.removeFromTop(16);
            g.setColour(palette::muted);
            g.setFont(juce::Font(11.0f));
            const float shownDb = std::abs(makeupDb) < 0.05f ? 0.0f : makeupDb;
            g.drawText(juce::String(shownDb, 1) + " dB", makeupRow, juce::Justification::centred, false);
        }
        else
        {
            content.removeFromTop(16);
        }

        auto readout = content.removeFromBottom(34);
        auto plot = content.reduced(2, 4);

        const int drawnChannels = std::max(1, channels);
        const float labelWidth = 26.0f;
        auto scaleArea = plot.removeFromLeft(juce::roundToInt(labelWidth));
        const float gap = 6.0f;
        const float barWidth = std::max(8.0f, (static_cast<float>(plot.getWidth()) - gap * static_cast<float>(drawnChannels - 1))
                                                      / static_cast<float>(drawnChannels));

        g.setFont(juce::Font(10.0f));
        const float marks[] = { 0.0f, -12.0f, -24.0f, -48.0f };

        for (const float mark : marks)
        {
            const float y = yForDb(mark, plot.toFloat());
            g.setColour(palette::grid);
            g.drawHorizontalLine(juce::roundToInt(y), static_cast<float>(plot.getX()), static_cast<float>(plot.getRight()));
            g.setColour(palette::muted);
            const juce::String label = mark >= 0.0f ? "0" : juce::String(juce::roundToInt(mark));
            g.drawText(label,
                       juce::Rectangle<int>(scaleArea.getX(), juce::roundToInt(y) - 7, scaleArea.getWidth(), 14),
                       juce::Justification::centredRight,
                       false);
        }

        for (int channel = 0; channel < drawnChannels; ++channel)
        {
            const float x = static_cast<float>(plot.getX()) + static_cast<float>(channel) * (barWidth + gap);
            auto bar = juce::Rectangle<float>(x, static_cast<float>(plot.getY()), barWidth, static_cast<float>(plot.getHeight()));
            g.setColour(palette::plot);
            g.fillRoundedRectangle(bar, 3.0f);

            const float levelDb = juce::Decibels::gainToDecibels(shown[channel], -120.0f);
            const float heldDb = juce::Decibels::gainToDecibels(held[channel], -120.0f);
            const float yLevel = yForDb(levelDb, plot.toFloat());
            const bool hot = shown[channel] >= 0.999f;
            auto fill = bar.withTop(std::min(bar.getBottom(), yLevel));
            g.setColour(hot ? palette::danger : palette::copper);
            g.fillRoundedRectangle(fill.reduced(1.5f, 0.0f), 2.0f);

            const float yHold = yForDb(heldDb, plot.toFloat());
            g.setColour(held[channel] >= 0.999f ? palette::danger : palette::ivory);
            g.fillRect(bar.getX() + 1.0f, yHold - 1.0f, bar.getWidth() - 2.0f, 2.0f);
        }

        g.setFont(juce::Font(11.0f));
        const char* names[] = { "L", "R" };

        if (channels < 2)
            names[0] = "M";

        for (int channel = 0; channel < drawnChannels; ++channel)
        {
            auto row = readout.removeFromTop(16);
            g.setColour(held[channel] >= 0.999f ? palette::danger : palette::ivory);
            g.drawText(juce::String(names[channel]) + "  " + peakText(held[channel]),
                       row,
                       juce::Justification::centred,
                       false);
        }
    }

    void resized() override
    {
        autoButton.setBounds(getLocalBounds().reduced(8, 6).removeFromTop(26));
    }

    void mouseDown(const juce::MouseEvent& event) override
    {
        if (autoButton.getBounds().contains(event.getPosition()))
            return;

        if (onResetHold != nullptr)
            onResetHold();
    }

private:
    static float yForDb(float decibels, juce::Rectangle<float> plot) noexcept
    {
        const float clamped = std::max(-48.0f, std::min(0.0f, decibels));
        const float raised = (clamped + 48.0f) / 48.0f;
        return plot.getBottom() - raised * plot.getHeight();
    }

    static juce::String peakText(float linear)
    {
        if (linear < 1.0e-5f)
            return "-inf";

        return juce::String(juce::Decibels::gainToDecibels(linear), 1);
    }

    int channels = 0;
    float shown[2] {};
    float held[2] {};
    float makeupDb = 0.0f;
    bool showMakeup = false;
};

} // namespace lindir
