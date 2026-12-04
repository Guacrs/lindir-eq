// Copyright (c) 2026 Guacrs
// SPDX-License-Identifier: GPL-3.0-or-later

#include "PluginEditor.h"

namespace lindir
{
namespace
{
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
                          .reduced(8.0f);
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

void styleSlider(juce::Slider& slider, const juce::String& suffix)
{
    slider.setSliderStyle(juce::Slider::RotaryHorizontalVerticalDrag);
    slider.setTextBoxStyle(juce::Slider::TextBoxBelow, false, 96, 20);
    slider.setNumDecimalPlacesToDisplay(2);
    slider.setTextValueSuffix(suffix);
    slider.setColour(juce::Slider::rotarySliderFillColourId, accentColour);
    slider.setColour(juce::Slider::rotarySliderOutlineColourId, trackColour);
    slider.setColour(juce::Slider::thumbColourId, textColour);
    slider.setColour(juce::Slider::textBoxTextColourId, textColour);
    slider.setColour(juce::Slider::textBoxOutlineColourId, juce::Colours::transparentBlack);
    slider.setColour(juce::Slider::textBoxBackgroundColourId, juce::Colours::transparentBlack);
}

void styleLabel(juce::Label& label, const juce::String& text)
{
    label.setText(text, juce::dontSendNotification);
    label.setFont(juce::Font(13.0f));
    label.setColour(juce::Label::textColourId, mutedTextColour);
    label.setJustificationType(juce::Justification::centred);
}
} // namespace

PluginEditor::PluginEditor(LindirEQAudioProcessor& processorIn)
    : AudioProcessorEditor(&processorIn),
      processor(processorIn),
      lookAndFeel(std::make_unique<PlaceholderLookAndFeel>())
{
    setLookAndFeel(lookAndFeel.get());
    setOpaque(true);
    setResizable(false, false);

    titleLabel.setText("Lindir EQ", juce::dontSendNotification);
    titleLabel.setFont(juce::Font(22.0f, juce::Font::bold));
    titleLabel.setColour(juce::Label::textColourId, textColour);
    titleLabel.setJustificationType(juce::Justification::centredLeft);
    addAndMakeVisible(titleLabel);

    styleLabel(bandLabel, "Band");
    bandLabel.setJustificationType(juce::Justification::centredLeft);
    addAndMakeVisible(bandLabel);

    for (int index = 0; index < maxBands; ++index)
        bandBox.addItem("Band " + juce::String(index + 1), index + 1);

    bandBox.onChange = [this]
    {
        const int selected = bandBox.getSelectedItemIndex();

        if (selected >= 0)
            showBand(selected);
    };
    addAndMakeVisible(bandBox);

    enabledButton.setButtonText("Enabled");
    enabledButton.setClickingTogglesState(true);
    enabledButton.setColour(juce::TextButton::buttonColourId, juce::Colour(0xff2c313c));
    enabledButton.setColour(juce::TextButton::buttonOnColourId, accentColour);
    enabledButton.setColour(juce::TextButton::textColourOffId, textColour);
    enabledButton.setColour(juce::TextButton::textColourOnId, juce::Colour(0xff1a140c));
    addAndMakeVisible(enabledButton);

    addAndMakeVisible(typeBox);
    addAndMakeVisible(slopeBox);

    styleLabel(frequencyLabel, "Frequency");
    styleLabel(gainLabel, "Gain");
    styleLabel(qLabel, "Q");
    styleLabel(outputLabel, "Output");
    addAndMakeVisible(frequencyLabel);
    addAndMakeVisible(gainLabel);
    addAndMakeVisible(qLabel);
    addAndMakeVisible(outputLabel);

    styleSlider(frequencySlider, " Hz");
    styleSlider(bandGainSlider, " dB");
    styleSlider(qSlider, "");
    styleSlider(gainSlider, " dB");
    frequencySlider.setNumDecimalPlacesToDisplay(1);
    bandGainSlider.setNumDecimalPlacesToDisplay(1);
    gainSlider.setNumDecimalPlacesToDisplay(1);
    addAndMakeVisible(frequencySlider);
    addAndMakeVisible(bandGainSlider);
    addAndMakeVisible(qSlider);
    addAndMakeVisible(gainSlider);

    bypassButton.setButtonText("Bypass");
    bypassButton.setClickingTogglesState(true);
    bypassButton.setColour(juce::TextButton::buttonColourId, juce::Colour(0xff2c313c));
    bypassButton.setColour(juce::TextButton::buttonOnColourId, accentColour);
    bypassButton.setColour(juce::TextButton::textColourOffId, textColour);
    bypassButton.setColour(juce::TextButton::textColourOnId, juce::Colour(0xff1a140c));
    addAndMakeVisible(bypassButton);

    auto& apvts = processor.getState().apvts;
    gainAttachment = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment>(
        apvts, ParameterIDs::outputGain, gainSlider);
    bypassAttachment = std::make_unique<juce::AudioProcessorValueTreeState::ButtonAttachment>(
        apvts, ParameterIDs::bypass, bypassButton);

    bandBox.setSelectedId(1, juce::dontSendNotification);
    showBand(0);
    setSize(editorWidth, editorHeight);
}

PluginEditor::~PluginEditor()
{
    setLookAndFeel(nullptr);
}

void PluginEditor::showBand(int index)
{
    selectedBand = juce::jlimit(0, maxBands - 1, index);
    auto& apvts = processor.getState().apvts;

    enabledAttachment = std::make_unique<juce::AudioProcessorValueTreeState::ButtonAttachment>(
        apvts, ParameterIDs::bandId(selectedBand, ParameterIDs::enabled), enabledButton);
    typeAttachment = std::make_unique<juce::AudioProcessorValueTreeState::ComboBoxAttachment>(
        apvts, ParameterIDs::bandId(selectedBand, ParameterIDs::type), typeBox);
    slopeAttachment = std::make_unique<juce::AudioProcessorValueTreeState::ComboBoxAttachment>(
        apvts, ParameterIDs::bandId(selectedBand, ParameterIDs::slope), slopeBox);
    frequencyAttachment = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment>(
        apvts, ParameterIDs::bandId(selectedBand, ParameterIDs::frequency), frequencySlider);
    bandGainAttachment = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment>(
        apvts, ParameterIDs::bandId(selectedBand, ParameterIDs::gain), bandGainSlider);
    qAttachment = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment>(
        apvts, ParameterIDs::bandId(selectedBand, ParameterIDs::q), qSlider);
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
    auto bounds = getLocalBounds().reduced(28);
    titleLabel.setBounds(bounds.removeFromTop(32));
    bounds.removeFromTop(8);

    auto selectors = bounds.removeFromTop(32);
    bandBox.setBounds(selectors.removeFromLeft(130).reduced(0, 2));
    selectors.removeFromLeft(8);
    enabledButton.setBounds(selectors.removeFromLeft(110).reduced(0, 2));
    selectors.removeFromLeft(8);
    typeBox.setBounds(selectors.removeFromLeft(170).reduced(0, 2));
    selectors.removeFromLeft(8);
    slopeBox.setBounds(selectors.reduced(0, 2));

    bounds.removeFromTop(12);
    auto labels = bounds.removeFromTop(18);
    const int column = labels.getWidth() / 4;
    frequencyLabel.setBounds(labels.removeFromLeft(column));
    gainLabel.setBounds(labels.removeFromLeft(column));
    qLabel.setBounds(labels.removeFromLeft(column));
    outputLabel.setBounds(labels);

    auto footer = bounds.removeFromBottom(40);
    bypassButton.setBounds(footer.withSizeKeepingCentre(140, 34));
    bounds.removeFromBottom(8);

    auto knobs = bounds;
    frequencySlider.setBounds(knobs.removeFromLeft(column));
    bandGainSlider.setBounds(knobs.removeFromLeft(column));
    qSlider.setBounds(knobs.removeFromLeft(column));
    gainSlider.setBounds(knobs);
}

} // namespace lindir
