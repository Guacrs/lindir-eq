// Copyright (c) 2026 Guacrs
// SPDX-License-Identifier: GPL-3.0-or-later

#include "PluginEditor.h"

#include "BandEdit.h"
#include "UiPalette.h"

namespace lindir
{

class PluginEditor::LookAndFeel : public juce::LookAndFeel_V4
{
public:
    LookAndFeel()
    {
        setColour(juce::ComboBox::backgroundColourId, palette::plot);
        setColour(juce::ComboBox::textColourId, palette::ivory);
        setColour(juce::ComboBox::outlineColourId, palette::gridStrong);
        setColour(juce::ComboBox::arrowColourId, palette::muted);
        setColour(juce::PopupMenu::backgroundColourId, palette::card);
        setColour(juce::PopupMenu::textColourId, palette::ivory);
        setColour(juce::PopupMenu::highlightedBackgroundColourId, palette::copper.withAlpha(0.45f));
        setColour(juce::PopupMenu::highlightedTextColourId, palette::canvas);
        setColour(juce::TextButton::buttonColourId, palette::plot);
        setColour(juce::TextButton::buttonOnColourId, palette::copper);
        setColour(juce::TextButton::textColourOffId, palette::ivory);
        setColour(juce::TextButton::textColourOnId, palette::canvas);
        setColour(juce::Label::textColourId, palette::ivory);
        setColour(juce::Slider::textBoxTextColourId, palette::ivory);
        setColour(juce::Slider::textBoxOutlineColourId, juce::Colours::transparentBlack);
        setColour(juce::Slider::textBoxBackgroundColourId, juce::Colours::transparentBlack);
        setColour(juce::ResizableWindow::backgroundColourId, palette::canvas);
    }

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
                          .reduced(6.0f);
        const float radius = juce::jmin(bounds.getWidth(), bounds.getHeight()) * 0.5f;
        const auto centre = bounds.getCentre();
        const float angle = rotaryStartAngle + sliderPos * (rotaryEndAngle - rotaryStartAngle);
        const float thickness = juce::jmax(3.0f, radius * 0.16f);
        const float arcRadius = radius - thickness;

        juce::Path track;
        track.addCentredArc(centre.x, centre.y, arcRadius, arcRadius, 0.0f, rotaryStartAngle, rotaryEndAngle, true);
        g.setColour(slider.findColour(juce::Slider::rotarySliderOutlineColourId));
        g.strokePath(track, juce::PathStrokeType(thickness, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));

        juce::Path value;
        value.addCentredArc(centre.x, centre.y, arcRadius, arcRadius, 0.0f, rotaryStartAngle, angle, true);
        g.setColour(slider.findColour(juce::Slider::rotarySliderFillColourId));
        g.strokePath(value, juce::PathStrokeType(thickness, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));

        juce::Path pointer;
        pointer.addRoundedRectangle(-1.4f, -radius * 0.58f, 2.8f, radius * 0.38f, 1.2f);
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
            colour = colour.brighter(0.08f);
        else if (shouldDrawButtonAsHighlighted)
            colour = colour.brighter(0.12f);

        g.setColour(colour);
        g.fillRoundedRectangle(button.getLocalBounds().toFloat().reduced(0.5f), 6.0f);
    }

    void drawComboBox(juce::Graphics& g, int width, int height, bool, int, int, int, int, juce::ComboBox& box) override
    {
        auto bounds = juce::Rectangle<float>(0.0f, 0.0f, static_cast<float>(width), static_cast<float>(height));
        g.setColour(box.findColour(juce::ComboBox::backgroundColourId));
        g.fillRoundedRectangle(bounds, 6.0f);
        g.setColour(box.findColour(juce::ComboBox::outlineColourId));
        g.drawRoundedRectangle(bounds.reduced(0.5f), 6.0f, 1.0f);

        juce::Path arrow;
        const float arrowX = static_cast<float>(width) - 16.0f;
        const float arrowY = static_cast<float>(height) * 0.5f;
        arrow.startNewSubPath(arrowX - 4.0f, arrowY - 2.0f);
        arrow.lineTo(arrowX, arrowY + 3.0f);
        arrow.lineTo(arrowX + 4.0f, arrowY - 2.0f);
        g.setColour(box.findColour(juce::ComboBox::arrowColourId));
        g.strokePath(arrow, juce::PathStrokeType(1.4f));
    }

    void drawCornerResizer(juce::Graphics& g, int width, int height, bool isMouseOver, bool) override
    {
        g.setColour(palette::muted.withAlpha(isMouseOver ? 0.9f : 0.45f));
        const float x = static_cast<float>(width);
        const float y = static_cast<float>(height);

        for (int step = 0; step < 3; ++step)
        {
            const float offset = 5.0f + static_cast<float>(step) * 4.0f;
            g.drawLine(x - offset, y - 2.0f, x - 2.0f, y - offset, 1.2f);
        }
    }
};

PluginEditor::PluginEditor(LindirEQAudioProcessor& processorIn)
    : AudioProcessorEditor(processorIn),
      processor(processorIn),
      lookAndFeel(std::make_unique<LookAndFeel>()),
      display(processorIn),
      panel(processorIn)
{
    setLookAndFeel(lookAndFeel.get());

    addAndMakeVisible(display);
    addAndMakeVisible(panel);
    display.onSelectionChanged = [this] (int index) { selectBand(index); };
    panel.onDeleted = [this] { selectBand(-1); display.repaint(); };

    analyzerBox.setJustificationType(juce::Justification::centredLeft);
    juce::StringArray analyzerNames;

    for (int index = 0; index < analyzerModeCount; ++index)
        analyzerNames.add(analyzerModeNames[index]);

    analyzerBox.addItemList(analyzerNames, 1);
    addAndMakeVisible(analyzerBox);
    analyzerAttachment = std::make_unique<juce::AudioProcessorValueTreeState::ComboBoxAttachment>(
        processor.getState().apvts, ParameterIDs::analyzer, analyzerBox);

    smallButton.setButtonText("S");
    mediumButton.setButtonText("M");
    largeButton.setButtonText("L");
    smallButton.onClick = [this] { setSize(smallWidth, smallHeight); };
    mediumButton.onClick = [this] { setSize(editorWidth, editorHeight); };
    largeButton.onClick = [this] { setSize(largeWidth, largeHeight); };
    addAndMakeVisible(smallButton);
    addAndMakeVisible(mediumButton);
    addAndMakeVisible(largeButton);

    outputSlider.setSliderStyle(juce::Slider::RotaryHorizontalVerticalDrag);
    outputSlider.setTextBoxStyle(juce::Slider::NoTextBox, false, 0, 0);
    outputSlider.setColour(juce::Slider::rotarySliderFillColourId, palette::copper);
    outputSlider.setColour(juce::Slider::rotarySliderOutlineColourId, palette::gridStrong);
    outputSlider.setColour(juce::Slider::thumbColourId, palette::ivory);
    addAndMakeVisible(outputSlider);
    outputLabel.setText("0.0 dB", juce::dontSendNotification);
    outputLabel.setFont(juce::Font(11.0f));
    outputLabel.setColour(juce::Label::textColourId, palette::muted);
    outputLabel.setJustificationType(juce::Justification::centred);
    addAndMakeVisible(outputLabel);
    outputAttachment = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment>(
        processor.getState().apvts, ParameterIDs::outputGain, outputSlider);

    bypassButton.setClickingTogglesState(true);
    bypassButton.setButtonText("Bypass");
    addAndMakeVisible(bypassButton);
    bypassAttachment = std::make_unique<juce::AudioProcessorValueTreeState::ButtonAttachment>(
        processor.getState().apvts, ParameterIDs::bypass, bypassButton);

    const int placed = firstPlacedBand();
    int soloCount = 0;
    int firstSolo = -1;

    for (int index = 0; index < maxBands; ++index)
    {
        if (! processor.getState().bandTarget(index).solo)
            continue;

        ++soloCount;

        if (firstSolo < 0)
            firstSolo = index;
    }

    if (soloCount > 1)
        setBandSolo(processor.getState(), firstSolo, true);

    display.setSelectedBand(firstSolo >= 0 ? firstSolo : placed);
    panel.setBand(display.getSelectedBand());

    for (int index = 0; index < maxBands; ++index)
        processor.getState().apvts.addParameterListener(ParameterIDs::bandId(index, ParameterIDs::solo), this);

    applySavedSize();
    setResizable(true, true);
    setResizeLimits(minimumWidth, minimumHeight, maximumWidth, maximumHeight);
    persistSize = true;
    processor.getState().apvts.state.setProperty("editorWidth", getWidth(), nullptr);
    processor.getState().apvts.state.setProperty("editorHeight", getHeight(), nullptr);
    startTimerHz(30);
}

PluginEditor::~PluginEditor()
{
    stopTimer();
    processor.getSpectrum().setCapturing(false);

    for (int index = 0; index < maxBands; ++index)
        processor.getState().apvts.removeParameterListener(ParameterIDs::bandId(index, ParameterIDs::solo), this);

    setLookAndFeel(nullptr);
}

void PluginEditor::applySavedSize()
{
    const auto& tree = processor.getState().apvts.state;
    const int width = juce::jlimit(minimumWidth,
                                   maximumWidth,
                                   static_cast<int>(tree.getProperty("editorWidth", editorWidth)));
    const int height = juce::jlimit(minimumHeight,
                                    maximumHeight,
                                    static_cast<int>(tree.getProperty("editorHeight", editorHeight)));
    setSize(width, height);
}

int PluginEditor::firstPlacedBand() const
{
    for (int index = 0; index < maxBands; ++index)
        if (bandIsPlaced(processor.getState().bandTarget(index)))
            return index;

    return -1;
}

void PluginEditor::selectBand(int index)
{
    display.setSelectedBand(index);
    panel.setBand(index);
}

void PluginEditor::parameterChanged(const juce::String& parameterID, float newValue)
{
    if (updatingSolo || newValue < 0.5f || ! parameterID.endsWith(".solo"))
        return;

    const int index = parameterID.substring(1, 3).getIntValue() - 1;

    if (index < 0 || index >= maxBands)
        return;

    updatingSolo = true;
    setBandSolo(processor.getState(), index, true);
    updatingSolo = false;
    display.repaint();
    panel.refreshFromParameters();
}

void PluginEditor::timerCallback()
{
    const bool showAnalyzer = processor.getState().getAnalyzerMode() != AnalyzerMode::off && isShowing();
    processor.getSpectrum().setCapturing(showAnalyzer);
    processor.getSpectrum().consume();
    display.setSpectrum(processor.getSpectrum().preDecibels(),
                        processor.getSpectrum().postDecibels(),
                        processor.getState().getAnalyzerMode(),
                        processor.getSampleRate() > 1000.0 ? processor.getSampleRate() : 48000.0);
    panel.refreshFromParameters();
    outputLabel.setText(juce::String(outputSlider.getValue(), 1) + " dB", juce::dontSendNotification);
    display.repaint();
}

void PluginEditor::paint(juce::Graphics& g)
{
    g.fillAll(palette::canvas);
    g.setColour(palette::card);
    g.fillRect(0, 0, getWidth(), 58);

    g.setColour(palette::ivory);
    g.setFont(juce::Font(20.0f, juce::Font::bold));
    g.drawText("Lindir EQ", 58, 0, 150, 58, juce::Justification::centredLeft, false);

    juce::Path mark;
    mark.startNewSubPath(16.0f, 34.0f);
    mark.cubicTo(26.0f, 34.0f, 28.0f, 20.0f, 38.0f, 24.0f);
    mark.cubicTo(46.0f, 27.0f, 48.0f, 38.0f, 54.0f, 32.0f);
    g.setColour(palette::copper);
    g.strokePath(mark, juce::PathStrokeType(2.2f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
}

void PluginEditor::resized()
{
    if (persistSize && getWidth() > 0 && getHeight() > 0)
    {
        processor.getState().apvts.state.setProperty("editorWidth", getWidth(), nullptr);
        processor.getState().apvts.state.setProperty("editorHeight", getHeight(), nullptr);
    }

    auto bounds = getLocalBounds();
    auto bar = bounds.removeFromTop(58).reduced(8, 10);
    bar.removeFromLeft(176);

    analyzerBox.setBounds(bar.removeFromLeft(148).withSizeKeepingCentre(148, 28));
    bar.removeFromLeft(12);
    smallButton.setBounds(bar.removeFromLeft(32).withSizeKeepingCentre(32, 28));
    bar.removeFromLeft(4);
    mediumButton.setBounds(bar.removeFromLeft(32).withSizeKeepingCentre(32, 28));
    bar.removeFromLeft(4);
    largeButton.setBounds(bar.removeFromLeft(32).withSizeKeepingCentre(32, 28));

    bypassButton.setBounds(bar.removeFromRight(88).withSizeKeepingCentre(88, 28));
    bar.removeFromRight(8);
    auto outputArea = bar.removeFromRight(72);
    outputLabel.setBounds(outputArea.removeFromBottom(14));
    outputSlider.setBounds(outputArea);

    display.setBounds(bounds.reduced(6, 4));

    const auto plot = display.getPlotBounds().translated(static_cast<float>(display.getX()),
                                                         static_cast<float>(display.getY()));
    const int panelWidth = juce::jlimit(260, 320, getWidth() / 4);
    const int panelHeight = 236;
    auto panelBounds = plot.toNearestInt().removeFromTop(panelHeight + 16).removeFromRight(panelWidth + 16).reduced(10);
    panel.setBounds(panelBounds);
}

} // namespace lindir
