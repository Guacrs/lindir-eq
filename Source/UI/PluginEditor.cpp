// Copyright (c) 2026 Guacrs
// SPDX-License-Identifier: GPL-3.0-or-later

#include "PluginEditor.h"

namespace lindir
{
namespace
{
constexpr int editorWidth = 420;
constexpr int editorHeight = 280;

const juce::Colour panelColour { 0xff14161c };
const juce::Colour cardColour { 0xff1e222b };
const juce::Colour textColour { 0xfff3efe6 };
const juce::Colour mutedTextColour { 0xffa7a093 };
const juce::Colour accentColour { 0xffd08a3e };
const juce::Colour trackColour { 0xff3a4050 };

class PlaceholderLookAndFeel : public juce::LookAndFeel_V4
{
public:
    void drawRotarySlider(juce::Graphics& g,
                          int x,
                          int y,
                          int width,
                          int height,
                          float sliderPos,
                          float rotaryStartAngle,
                          float rotaryEndAngle,
                          juce::Slider& slider) override
    {
        auto bounds = juce::Rectangle<float>(static_cast<float>(x),
                                             static_cast<float>(y),
                                             static_cast<float>(width),
                                             static_cast<float>(height))
                          .reduced(10.0f);
        const float radius = juce::jmin(bounds.getWidth(), bounds.getHeight()) * 0.5f;
        const auto centre = bounds.getCentre();
        const float angle = rotaryStartAngle + sliderPos * (rotaryEndAngle - rotaryStartAngle);
        const float thickness = juce::jmax(4.0f, radius * 0.14f);
        const float arcRadius = radius - thickness;

        juce::Path track;
        track.addCentredArc(centre.x, centre.y, arcRadius, arcRadius, 0.0f, rotaryStartAngle, rotaryEndAngle, true);
        g.setColour(slider.findColour(juce::Slider::rotarySliderOutlineColourId));
        g.strokePath(track, juce::PathStrokeType(thickness, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));

        if (sliderPos > 0.0f)
        {
            juce::Path value;
            value.addCentredArc(centre.x, centre.y, arcRadius, arcRadius, 0.0f, rotaryStartAngle, angle, true);
            g.setColour(slider.findColour(juce::Slider::rotarySliderFillColourId));
            g.strokePath(value, juce::PathStrokeType(thickness, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
        }

        juce::Path pointer;
        pointer.addRoundedRectangle(-1.6f, -radius * 0.62f, 3.2f, radius * 0.42f, 1.4f);
        g.setColour(slider.findColour(juce::Slider::thumbColourId));
        g.fillPath(pointer, juce::AffineTransform::rotation(angle).translated(centre));
    }

    void drawButtonBackground(juce::Graphics& g,
                              juce::Button& button,
                              const juce::Colour& backgroundColour,
                              bool shouldDrawButtonAsHighlighted,
                              bool shouldDrawButtonAsDown) override
    {
        auto colour = backgroundColour;

        if (shouldDrawButtonAsDown)
            colour = colour.darker(0.12f);
        else if (shouldDrawButtonAsHighlighted)
            colour = colour.brighter(0.08f);

        g.setColour(colour);
        g.fillRoundedRectangle(button.getLocalBounds().toFloat().reduced(0.5f), 7.0f);
    }
};
} // namespace

PluginEditor::PluginEditor(LindirEQAudioProcessor& processorIn)
    : AudioProcessorEditor(&processorIn),
      processor(processorIn),
      lookAndFeel(std::make_unique<PlaceholderLookAndFeel>()),
      gainAttachment(processor.getState().apvts, ParameterIDs::outputGain, gainSlider),
      bypassAttachment(processor.getState().apvts, ParameterIDs::bypass, bypassButton)
{
    setLookAndFeel(lookAndFeel.get());
    setOpaque(true);
    setResizable(false, false);

    titleLabel.setText("Lindir EQ", juce::dontSendNotification);
    titleLabel.setFont(juce::Font(22.0f, juce::Font::bold));
    titleLabel.setColour(juce::Label::textColourId, textColour);
    titleLabel.setJustificationType(juce::Justification::centredLeft);
    addAndMakeVisible(titleLabel);

    outputLabel.setText("Output", juce::dontSendNotification);
    outputLabel.setFont(juce::Font(14.0f));
    outputLabel.setColour(juce::Label::textColourId, mutedTextColour);
    outputLabel.setJustificationType(juce::Justification::centred);
    addAndMakeVisible(outputLabel);

    gainSlider.setSliderStyle(juce::Slider::RotaryHorizontalVerticalDrag);
    gainSlider.setTextBoxStyle(juce::Slider::TextBoxBelow, false, 90, 22);
    gainSlider.setNumDecimalPlacesToDisplay(1);
    gainSlider.setTextValueSuffix(" dB");
    gainSlider.setColour(juce::Slider::rotarySliderFillColourId, accentColour);
    gainSlider.setColour(juce::Slider::rotarySliderOutlineColourId, trackColour);
    gainSlider.setColour(juce::Slider::thumbColourId, textColour);
    gainSlider.setColour(juce::Slider::textBoxTextColourId, textColour);
    gainSlider.setColour(juce::Slider::textBoxOutlineColourId, juce::Colours::transparentBlack);
    gainSlider.setColour(juce::Slider::textBoxBackgroundColourId, juce::Colours::transparentBlack);
    addAndMakeVisible(gainSlider);

    bypassButton.setButtonText("Bypass");
    bypassButton.setClickingTogglesState(true);
    bypassButton.setColour(juce::TextButton::buttonColourId, juce::Colour(0xff2c313c));
    bypassButton.setColour(juce::TextButton::buttonOnColourId, accentColour);
    bypassButton.setColour(juce::TextButton::textColourOffId, textColour);
    bypassButton.setColour(juce::TextButton::textColourOnId, juce::Colour(0xff1a140c));
    addAndMakeVisible(bypassButton);

    setSize(editorWidth, editorHeight);
}

PluginEditor::~PluginEditor()
{
    setLookAndFeel(nullptr);
}

void PluginEditor::paint(juce::Graphics& g)
{
    g.fillAll(panelColour);

    auto card = getLocalBounds().reduced(16).toFloat();
    g.setColour(cardColour);
    g.fillRoundedRectangle(card, 12.0f);
}

void PluginEditor::resized()
{
    auto bounds = getLocalBounds().reduced(32);
    titleLabel.setBounds(bounds.removeFromTop(32));
    bounds.removeFromTop(4);
    outputLabel.setBounds(bounds.removeFromTop(20));

    auto footer = bounds.removeFromBottom(40);
    bypassButton.setBounds(footer.withSizeKeepingCentre(140, 34));
    gainSlider.setBounds(bounds.withSizeKeepingCentre(168, juce::jmin(188, bounds.getHeight())));
}

} // namespace lindir
