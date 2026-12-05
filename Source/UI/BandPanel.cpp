// Copyright (c) 2026 Guacrs
// SPDX-License-Identifier: GPL-3.0-or-later

#include "BandPanel.h"

#include "HelpHints.h"

#include "BandEdit.h"
#include "UiPalette.h"

namespace lindir
{
namespace
{
void styleKnob(juce::Slider& slider, const juce::String& suffix, int decimals, int textWidth = 84)
{
    slider.setSliderStyle(juce::Slider::RotaryHorizontalVerticalDrag);
    slider.setTextBoxStyle(juce::Slider::TextBoxBelow, false, textWidth, 16);
    slider.setNumDecimalPlacesToDisplay(decimals);
    slider.setTextValueSuffix(suffix);
    slider.setColour(juce::Slider::rotarySliderFillColourId, palette::copper);
    slider.setColour(juce::Slider::rotarySliderOutlineColourId, palette::gridStrong);
    slider.setColour(juce::Slider::thumbColourId, palette::ivory);
    slider.setColour(juce::Slider::textBoxTextColourId, palette::ivory);
    slider.setColour(juce::Slider::textBoxOutlineColourId, juce::Colours::transparentBlack);
    slider.setColour(juce::Slider::textBoxBackgroundColourId, juce::Colours::transparentBlack);
}

void styleCaption(juce::Label& label, const juce::String& text)
{
    label.setText(text, juce::dontSendNotification);
    label.setFont(juce::Font(12.0f));
    label.setColour(juce::Label::textColourId, palette::muted);
    label.setJustificationType(juce::Justification::centred);
}
} // namespace

BandPanel::BandPanel(LindirEQAudioProcessor& processorIn)
    : processor(processorIn)
{
    setOpaque(false);

    title.setFont(juce::Font(16.0f, juce::Font::bold));
    title.setColour(juce::Label::textColourId, palette::ivory);
    title.setJustificationType(juce::Justification::centredLeft);
    addAndMakeVisible(title);

    styleCaption(frequencyLabel, "Freq");
    styleCaption(gainLabel, "Gain");
    styleCaption(qLabel, "Q");
    styleCaption(thresholdLabel, "Threshold");
    styleCaption(rangeLabel, "Range");
    styleCaption(attackLabel, "Attack");
    styleCaption(releaseLabel, "Release");
    styleCaption(triggerLabel, "Trigger");
    triggerLabel.setJustificationType(juce::Justification::centredRight);
    triggerLabel.setFont(juce::Font(12.0f));
    thresholdLabel.setFont(juce::Font(11.0f));
    rangeLabel.setFont(juce::Font(11.0f));
    attackLabel.setFont(juce::Font(11.0f));
    releaseLabel.setFont(juce::Font(11.0f));
    addAndMakeVisible(frequencyLabel);
    addAndMakeVisible(gainLabel);
    addAndMakeVisible(qLabel);
    addAndMakeVisible(thresholdLabel);
    addAndMakeVisible(rangeLabel);
    addAndMakeVisible(attackLabel);
    addAndMakeVisible(releaseLabel);
    addAndMakeVisible(triggerLabel);

    styleKnob(frequencySlider, " Hz", 0);
    styleKnob(gainSlider, " dB", 1);
    styleKnob(qSlider, "", 2);
    styleKnob(thresholdSlider, " dB", 1, 62);
    styleKnob(rangeSlider, " dB", 1, 62);
    styleKnob(attackSlider, " ms", 1, 58);
    styleKnob(releaseSlider, " ms", 0, 58);
    addAndMakeVisible(frequencySlider);
    addAndMakeVisible(gainSlider);
    addAndMakeVisible(qSlider);
    addAndMakeVisible(thresholdSlider);
    addAndMakeVisible(rangeSlider);
    addAndMakeVisible(attackSlider);
    addAndMakeVisible(releaseSlider);

    dynamicButton.setClickingTogglesState(true);
    dynamicButton.setButtonText("Dynamic");
    dynamicButton.setColour(juce::TextButton::buttonOnColourId, palette::copper);
    addAndMakeVisible(dynamicButton);
    spectralButton.setClickingTogglesState(true);
    spectralButton.setButtonText("Spectral");
    spectralButton.setColour(juce::TextButton::buttonOnColourId, palette::copper);
    addAndMakeVisible(spectralButton);
    addAndMakeVisible(typeBox);
    addAndMakeVisible(slopeBox);
    addAndMakeVisible(placementBox);
    addChildComponent(routeBox);
    addAndMakeVisible(triggerBox);
    placementBox.onChange = [this]
    {
        if (ignorePlacementChange || band < 0 || onPlacementChanged == nullptr)
            return;

        onPlacementChanged(placementBox.getSelectedItemIndex());
    };

    bypassButton.setClickingTogglesState(true);
    bypassButton.setButtonText("Bypass");
    bypassButton.onClick = [this]
    {
        if (band >= 0)
            setBandEnabled(processor.getState(), band, ! bypassButton.getToggleState());
    };
    soloButton.setClickingTogglesState(true);
    soloButton.setButtonText("Solo");
    deleteButton.setButtonText("Delete");
    deleteButton.onClick = [this]
    {
        if (band < 0)
            return;

        if (onDeleted != nullptr)
            onDeleted();
    };

    addAndMakeVisible(bypassButton);
    addAndMakeVisible(soloButton);
    addAndMakeVisible(deleteButton);
    setVisible(false);

    typeBox.setTooltip(hints::bandType);
    slopeBox.setTooltip(hints::bandSlope);
    placementBox.setTooltip(hints::bandPlacement);
    routeBox.setTooltip(hints::bandChannels);
    triggerBox.setTooltip(hints::bandTrigger);
    frequencySlider.setTooltip(hints::bandFrequency);
    gainSlider.setTooltip(hints::bandGain);
    qSlider.setTooltip(hints::bandQ);
    thresholdSlider.setTooltip(hints::bandThreshold);
    rangeSlider.setTooltip(hints::bandRange);
    attackSlider.setTooltip(hints::bandAttack);
    releaseSlider.setTooltip(hints::bandRelease);
    dynamicButton.setTooltip(hints::bandDynamic);
    spectralButton.setTooltip(hints::bandSpectral);
    bypassButton.setTooltip(hints::bandBypass);
    soloButton.setTooltip(hints::bandSolo);
    deleteButton.setTooltip(hints::bandDelete);
}

void BandPanel::clearAttachments()
{
    typeAttachment.reset();
    slopeAttachment.reset();
    placementAttachment.reset();
    triggerAttachment.reset();
    frequencyAttachment.reset();
    gainAttachment.reset();
    qAttachment.reset();
    thresholdAttachment.reset();
    rangeAttachment.reset();
    attackAttachment.reset();
    releaseAttachment.reset();
    dynamicAttachment.reset();
    spectralAttachment.reset();
    soloAttachment.reset();
    typeBox.clear();
    slopeBox.clear();
    placementBox.clear();
    routeAttachment.reset();
    routeBox.clear();
    triggerBox.clear();
}

void BandPanel::bind(int index)
{
    clearAttachments();
    ignorePlacementChange = true;
    typeBox.addItemList(eqTypeNameList(), 1);
    slopeBox.addItemList(slopeNameList(), 1);
    placementBox.addItemList(stereoPlacementNameList(), 1);

    for (int route = 0; route < channelRouteCount; ++route)
        routeBox.addItem(channelRouteNames[route], route + 1);
    juce::StringArray triggers;

    for (int choice = 0; choice < triggerChoiceCount; ++choice)
        triggers.add(triggerNames[choice]);

    triggerBox.addItemList(triggers, 1);

    auto& apvts = processor.getState().apvts;
    typeAttachment = std::make_unique<juce::AudioProcessorValueTreeState::ComboBoxAttachment>(
        apvts, ParameterIDs::bandId(index, ParameterIDs::type), typeBox);
    slopeAttachment = std::make_unique<juce::AudioProcessorValueTreeState::ComboBoxAttachment>(
        apvts, ParameterIDs::bandId(index, ParameterIDs::slope), slopeBox);
    placementAttachment = std::make_unique<juce::AudioProcessorValueTreeState::ComboBoxAttachment>(
        apvts, ParameterIDs::bandId(index, ParameterIDs::stereo), placementBox);
    routeAttachment = std::make_unique<juce::AudioProcessorValueTreeState::ComboBoxAttachment>(
        apvts, ParameterIDs::bandId(index, ParameterIDs::channels), routeBox);
    triggerAttachment = std::make_unique<juce::AudioProcessorValueTreeState::ComboBoxAttachment>(
        apvts, ParameterIDs::bandId(index, ParameterIDs::trigger), triggerBox);
    frequencyAttachment = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment>(
        apvts, ParameterIDs::bandId(index, ParameterIDs::frequency), frequencySlider);
    gainAttachment = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment>(
        apvts, ParameterIDs::bandId(index, ParameterIDs::gain), gainSlider);
    qAttachment = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment>(
        apvts, ParameterIDs::bandId(index, ParameterIDs::q), qSlider);
    thresholdAttachment = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment>(
        apvts, ParameterIDs::bandId(index, ParameterIDs::threshold), thresholdSlider);
    rangeAttachment = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment>(
        apvts, ParameterIDs::bandId(index, ParameterIDs::range), rangeSlider);
    attackAttachment = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment>(
        apvts, ParameterIDs::bandId(index, ParameterIDs::attack), attackSlider);
    releaseAttachment = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment>(
        apvts, ParameterIDs::bandId(index, ParameterIDs::release), releaseSlider);
    dynamicAttachment = std::make_unique<juce::AudioProcessorValueTreeState::ButtonAttachment>(
        apvts, ParameterIDs::bandId(index, ParameterIDs::dynamics), dynamicButton);
    spectralAttachment = std::make_unique<juce::AudioProcessorValueTreeState::ButtonAttachment>(
        apvts, ParameterIDs::bandId(index, ParameterIDs::spectral), spectralButton);
    soloAttachment = std::make_unique<juce::AudioProcessorValueTreeState::ButtonAttachment>(
        apvts, ParameterIDs::bandId(index, ParameterIDs::solo), soloButton);

    frequencySlider.textFromValueFunction = [] (double value)
    {
        const float hz = static_cast<float>(value);

        if (hz >= 1000.0f)
            return juce::String(hz / 1000.0f, hz >= 10000.0f ? 1 : 2) + " kHz";

        return juce::String(juce::roundToInt(hz)) + " Hz";
    };
    frequencySlider.valueFromTextFunction = [] (const juce::String& text)
    {
        const auto lower = text.trim().toLowerCase();
        const double number = lower.getDoubleValue();
        return lower.contains("k") ? number * 1000.0 : number;
    };
    frequencySlider.setTextValueSuffix({});

    gainSlider.textFromValueFunction = [] (double value)
    {
        const juce::String digits(value, 1);
        return (value >= 0.0 ? "+" : "") + digits + " dB";
    };
    gainSlider.valueFromTextFunction = [] (const juce::String& text)
    {
        return text.trim().getDoubleValue();
    };
    gainSlider.setTextValueSuffix({});

    qSlider.textFromValueFunction = [] (double value)
    {
        return juce::String(value, 2);
    };
    qSlider.setTextValueSuffix({});

    rangeSlider.textFromValueFunction = [] (double value)
    {
        const juce::String digits(value, 1);
        return (value >= 0.0 ? "+" : "") + digits + " dB";
    };
    rangeSlider.valueFromTextFunction = [] (const juce::String& text)
    {
        return text.trim().getDoubleValue();
    };
    rangeSlider.setTextValueSuffix({});

    auto plainNumber = [] (const juce::String& text)
    {
        return text.trim().getDoubleValue();
    };

    thresholdSlider.textFromValueFunction = [] (double value)
    {
        return juce::String(juce::roundToInt(value)) + " dB";
    };
    thresholdSlider.valueFromTextFunction = plainNumber;
    thresholdSlider.setTextValueSuffix({});

    attackSlider.textFromValueFunction = [] (double value)
    {
        const juce::String digits = value < 10.0 ? juce::String(value, 1) : juce::String(juce::roundToInt(value));
        return digits + " ms";
    };
    attackSlider.valueFromTextFunction = plainNumber;
    attackSlider.setTextValueSuffix({});

    releaseSlider.textFromValueFunction = [] (double value)
    {
        return juce::String(juce::roundToInt(value)) + " ms";
    };
    releaseSlider.valueFromTextFunction = plainNumber;
    releaseSlider.setTextValueSuffix({});

    frequencySlider.updateText();
    gainSlider.updateText();
    qSlider.updateText();
    thresholdSlider.updateText();
    rangeSlider.updateText();
    attackSlider.updateText();
    releaseSlider.updateText();
    ignorePlacementChange = false;
}

void BandPanel::setBand(int index)
{
    if (index < 0 || index >= maxBands)
    {
        band = -1;
        clearAttachments();
        setVisible(false);
        return;
    }

    const bool changed = band != index;
    band = index;
    title.setText(groupExtra > 0 ? "Band " + juce::String(index + 1) + "  +" + juce::String(groupExtra)
                                 : "Band " + juce::String(index + 1),
                  juce::dontSendNotification);

    if (changed)
        bind(index);

    setVisible(true);
    refreshFromParameters();
    repaint();
}

void BandPanel::setGroupCount(int count)
{
    groupExtra = std::max(0, count - 1);

    if (band >= 0)
        title.setText(groupExtra > 0 ? "Band " + juce::String(band + 1) + "  +" + juce::String(groupExtra)
                                     : "Band " + juce::String(band + 1),
                      juce::dontSendNotification);
}

void BandPanel::refreshFromParameters()
{
    if (band < 0)
        return;

    const BandTarget target = processor.getState().bandTarget(band);
    bypassButton.setToggleState(! target.enabled, juce::dontSendNotification);
    const bool shaped = dynamicShape(target.type);
    const bool engaged = shaped && target.dynamic.enabled;
    const float knobAlpha = engaged ? 1.0f : (shaped ? 0.62f : 0.38f);
    const float buttonAlpha = shaped ? 1.0f : 0.38f;
    const juce::Colour accent = shaped ? palette::band(band) : palette::copper;
    dynamicButton.setAlpha(buttonAlpha);
    dynamicButton.setEnabled(shaped);
    dynamicButton.setColour(juce::TextButton::buttonOnColourId, accent);
    spectralButton.setAlpha(knobAlpha);
    spectralButton.setEnabled(shaped);
    spectralButton.setColour(juce::TextButton::buttonOnColourId, accent);
    triggerBox.setAlpha(knobAlpha);
    triggerBox.setEnabled(shaped);
    triggerLabel.setAlpha(knobAlpha);
    thresholdSlider.setAlpha(knobAlpha);
    rangeSlider.setAlpha(knobAlpha);
    attackSlider.setAlpha(knobAlpha);
    releaseSlider.setAlpha(knobAlpha);
    thresholdSlider.setEnabled(shaped);
    rangeSlider.setEnabled(shaped);
    attackSlider.setEnabled(shaped);
    releaseSlider.setEnabled(shaped);
    thresholdLabel.setAlpha(knobAlpha);
    rangeLabel.setAlpha(knobAlpha);
    attackLabel.setAlpha(knobAlpha);
    releaseLabel.setAlpha(knobAlpha);

    for (auto* slider : { &thresholdSlider, &rangeSlider, &attackSlider, &releaseSlider })
        slider->setColour(juce::Slider::rotarySliderFillColourId, accent);

    repaint();
}

void BandPanel::paint(juce::Graphics& g)
{
    auto bounds = getLocalBounds().toFloat();
    g.setColour(palette::card.withAlpha(0.96f));
    g.fillRoundedRectangle(bounds, 10.0f);

    const juce::Colour accent = band >= 0 ? palette::band(band) : palette::copper;
    g.setColour(accent);
    g.fillRoundedRectangle(bounds.getX(), bounds.getY(), bounds.getWidth(), 4.0f, 1.0f);
    g.setColour(palette::gridStrong.withAlpha(0.7f));
    g.drawRoundedRectangle(bounds.reduced(0.5f), 10.0f, 1.0f);

    if (! dynamicsWell.isEmpty())
    {
        auto well = dynamicsWell.toFloat();
        g.setColour(palette::plot.withAlpha(0.72f));
        g.fillRoundedRectangle(well, 8.0f);
        g.setColour(accent.withAlpha(0.55f));
        g.drawRoundedRectangle(well.reduced(0.5f), 8.0f, 1.0f);
    }

    if (band >= 0 && processor.getState().bandTarget(band).solo)
    {
        g.setColour(palette::solo);
        g.setFont(juce::Font(11.0f, juce::Font::bold));
        g.drawText("SOLO  ·  this band only",
                   getLocalBounds().removeFromBottom(18).reduced(12, 0),
                   juce::Justification::centredLeft,
                   false);
    }
}

void BandPanel::resized()
{
    auto area = getLocalBounds().reduced(12, 8);
    title.setBounds(area.removeFromTop(22));
    area.removeFromTop(4);

    auto selectors = area.removeFromTop(24);
    typeBox.setBounds(selectors.removeFromLeft(selectors.getWidth() * 55 / 100).reduced(0, 1));
    selectors.removeFromLeft(6);
    slopeBox.setBounds(selectors.reduced(0, 1));
    area.removeFromTop(3);
    // On a surround bus the band also picks its speakers.
    auto placementRow = area.removeFromTop(24);
    const bool surround = processor.getTotalNumOutputChannels() > 2;
    routeBox.setVisible(surround);

    if (surround)
    {
        routeBox.setBounds(placementRow.removeFromRight(placementRow.getWidth() / 2).reduced(0, 1));
        placementRow.removeFromRight(6);
    }

    placementBox.setBounds(placementRow.reduced(0, 1));
    area.removeFromTop(3);

    auto captions = area.removeFromTop(14);
    auto knobs = area.removeFromTop(88);
    const int column = knobs.getWidth() / 3;
    frequencyLabel.setBounds(captions.removeFromLeft(column));
    gainLabel.setBounds(captions.removeFromLeft(column));
    qLabel.setBounds(captions);
    frequencySlider.setBounds(knobs.removeFromLeft(column));
    gainSlider.setBounds(knobs.removeFromLeft(column));
    qSlider.setBounds(knobs);

    area.removeFromTop(4);
    dynamicsWell = area.removeFromTop(118);
    auto dynamicsBlock = dynamicsWell.reduced(6, 4);
    auto dynamicRow = dynamicsBlock.removeFromTop(22);
    triggerBox.setBounds(dynamicRow.removeFromRight(104).reduced(0, 1));
    dynamicRow.removeFromRight(2);
    triggerLabel.setBounds(dynamicRow.removeFromRight(52));
    dynamicRow.removeFromRight(6);
    const int dynamicWidth = (dynamicRow.getWidth() - 4) / 2;
    dynamicButton.setBounds(dynamicRow.removeFromLeft(dynamicWidth).reduced(0, 1));
    dynamicRow.removeFromLeft(4);
    spectralButton.setBounds(dynamicRow.reduced(0, 1));
    dynamicsBlock.removeFromTop(2);

    auto dynamicCaptions = dynamicsBlock.removeFromTop(14);
    auto dynamicKnobs = dynamicsBlock.removeFromTop(72);
    const int dynamicColumn = dynamicKnobs.getWidth() / 4;
    thresholdLabel.setBounds(dynamicCaptions.removeFromLeft(dynamicColumn));
    rangeLabel.setBounds(dynamicCaptions.removeFromLeft(dynamicColumn));
    attackLabel.setBounds(dynamicCaptions.removeFromLeft(dynamicColumn));
    releaseLabel.setBounds(dynamicCaptions);
    thresholdSlider.setBounds(dynamicKnobs.removeFromLeft(dynamicColumn));
    rangeSlider.setBounds(dynamicKnobs.removeFromLeft(dynamicColumn));
    attackSlider.setBounds(dynamicKnobs.removeFromLeft(dynamicColumn));
    releaseSlider.setBounds(dynamicKnobs);

    area.removeFromTop(2);
    auto buttons = area.removeFromTop(26);
    const int buttonWidth = buttons.getWidth() / 3;
    bypassButton.setBounds(buttons.removeFromLeft(buttonWidth).reduced(2, 0));
    soloButton.setBounds(buttons.removeFromLeft(buttonWidth).reduced(2, 0));
    deleteButton.setBounds(buttons.reduced(2, 0));
}

} // namespace lindir
