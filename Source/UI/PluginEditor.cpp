// Copyright (c) 2026 Guacrs
// SPDX-License-Identifier: GPL-3.0-or-later

#include "PluginEditor.h"

#include "BandEdit.h"
#include "HelpHints.h"
#include "DSP/AutoGain.h"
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

    juce::Font getComboBoxFont(juce::ComboBox&) override
    {
        return juce::Font(12.0f);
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

class PluginEditor::Content : public juce::Component
{
public:
    explicit Content(PluginEditor& owner)
        : editor(owner)
    {
        setOpaque(true);
    }

    void paint(juce::Graphics& g) override { editor.paintContent(g); }

private:
    PluginEditor& editor;
};

namespace
{
double nowMs() noexcept
{
    return juce::Time::getMillisecondCounterHiRes();
}
} // namespace

// A curved arrow. Undo points left, redo points right.
class PluginEditor::HistoryButton : public juce::Button
{
public:
    explicit HistoryButton(bool forwardIn)
        : juce::Button(forwardIn ? "Redo" : "Undo"),
          forward(forwardIn)
    {
    }

    void paintButton(juce::Graphics& g, bool highlighted, bool down) override
    {
        auto bounds = getLocalBounds().toFloat().reduced(0.5f);
        auto fill = palette::plot;

        if (down)
            fill = fill.brighter(0.08f);
        else if (highlighted)
            fill = fill.brighter(0.12f);

        g.setColour(fill);
        g.fillRoundedRectangle(bounds, 6.0f);

        const auto centre = bounds.getCentre();
        const float r = juce::jmin(bounds.getWidth(), bounds.getHeight()) * 0.26f;
        const float d = forward ? 1.0f : -1.0f;
        const juce::Point<float> start { centre.x - d * r, centre.y + r * 0.75f };
        const juce::Point<float> end { centre.x + d * r, centre.y - r * 0.35f };

        juce::Path glyph;
        glyph.startNewSubPath(start);
        glyph.quadraticTo(centre.x - d * r, centre.y - r * 0.35f, end.x, end.y);

        const float head = r * 0.55f;
        glyph.startNewSubPath(end.x - d * head, end.y - head);
        glyph.lineTo(end);
        glyph.lineTo(end.x - d * head, end.y + head);

        g.setColour(isEnabled() ? palette::ivory : palette::muted.withAlpha(0.5f));
        g.strokePath(glyph, juce::PathStrokeType(1.7f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
    }

private:
    bool forward;
};

// Tells the history when the user touches the editor, so the edits that
// follow count as theirs and not as host automation.
class PluginEditor::ActivityListener : public juce::MouseListener
{
public:
    explicit ActivityListener(ParameterHistory& historyIn)
        : history(historyIn)
    {
    }

    void mouseDown(const juce::MouseEvent&) override { history.noteUserActivity(nowMs()); }
    void mouseDrag(const juce::MouseEvent&) override { history.noteUserActivity(nowMs()); }
    void mouseUp(const juce::MouseEvent&) override { history.noteUserActivity(nowMs()); }
    void mouseDoubleClick(const juce::MouseEvent&) override { history.noteUserActivity(nowMs()); }
    void mouseWheelMove(const juce::MouseEvent&, const juce::MouseWheelDetails&) override { history.noteUserActivity(nowMs()); }

private:
    ParameterHistory& history;
};

PluginEditor::PluginEditor(LindirEQAudioProcessor& processorIn)
    : AudioProcessorEditor(processorIn),
      processor(processorIn),
      lookAndFeel(std::make_unique<LookAndFeel>()),
      display(processorIn),
      panel(processorIn)
{
    setLookAndFeel(lookAndFeel.get());
    setWantsKeyboardFocus(true);
    content = std::make_unique<Content>(*this);
    addAndMakeVisible(*content);

    activity = std::make_unique<ActivityListener>(processor.getHistory());
    addMouseListener(activity.get(), true);

    undoButton = std::make_unique<HistoryButton>(false);
    redoButton = std::make_unique<HistoryButton>(true);
    undoButton->setTooltip(hints::undo);
    redoButton->setTooltip(hints::redo);
    undoButton->onClick = [this] { undo(); };
    redoButton->onClick = [this] { redo(); };
    content->addAndMakeVisible(*undoButton);
    content->addAndMakeVisible(*redoButton);
    refreshHistoryButtons();

    content->addAndMakeVisible(display);
    content->addAndMakeVisible(panel);
    content->addAndMakeVisible(meter);
    meter.onResetHold = [this] { processor.resetOutputPeakHold(); };
    autoGainAttachment = std::make_unique<juce::AudioProcessorValueTreeState::ButtonAttachment>(
        processor.getState().apvts, ParameterIDs::autoGain, meter.autoButton);
    display.onSelectionChanged = [this] (int index) { selectBand(index); };
    panel.onDeleted = [this] { display.deleteSelection(); };
    panel.onPlacementChanged = [this] (int placementIndex) { display.setGroupPlacement(placementIndex); };

    analyzerBox.setJustificationType(juce::Justification::centredLeft);
    juce::StringArray analyzerNames;

    for (int index = 0; index < analyzerModeCount; ++index)
        analyzerNames.add(analyzerModeNames[index]);

    analyzerBox.addItemList(analyzerNames, 1);
    analyzerBox.setTooltip(hints::analyzer);
    content->addAndMakeVisible(analyzerBox);
    analyzerAttachment = std::make_unique<juce::AudioProcessorValueTreeState::ComboBoxAttachment>(
        processor.getState().apvts, ParameterIDs::analyzer, analyzerBox);

    sidechainButton.setClickingTogglesState(true);
    sidechainButton.setButtonText("SC");
    sidechainButton.setTooltip(hints::sidechain);
    sidechainButton.setColour(juce::TextButton::buttonOnColourId, palette::sidechainTrace.withAlpha(0.85f));
    content->addAndMakeVisible(sidechainButton);
    sidechainAttachment = std::make_unique<juce::AudioProcessorValueTreeState::ButtonAttachment>(
        processor.getState().apvts, ParameterIDs::sidechainTrace, sidechainButton);

    viewButton.setButtonText("View");
    viewButton.setTooltip(hints::view);
    viewButton.onClick = [this] { showViewMenu(); };
    content->addAndMakeVisible(viewButton);

    phaseButton.setClickingTogglesState(true);
    phaseButton.setButtonText("Invert");
    phaseButton.setTooltip(hints::invert);
    content->addAndMakeVisible(phaseButton);
    phaseAttachment = std::make_unique<juce::AudioProcessorValueTreeState::ButtonAttachment>(
        processor.getState().apvts, ParameterIDs::phaseInvert, phaseButton);

    modeBox.setJustificationType(juce::Justification::centredLeft);
    modeBox.setTooltip(hints::mode);

    for (int index = 0; index < selectableProcessingModeCount; ++index)
        modeBox.addItem(processingModeNames[index], index + 1);

    content->addAndMakeVisible(modeBox);
    modeAttachment = std::make_unique<juce::AudioProcessorValueTreeState::ComboBoxAttachment>(
        processor.getState().apvts, ParameterIDs::processingMode, modeBox);

    qualityBox.setJustificationType(juce::Justification::centredLeft);
    qualityBox.setTooltip(hints::quality);

    for (int index = 0; index < linearQualityCount; ++index)
        qualityBox.addItem(linearQualityNames[index], index + 1);

    content->addAndMakeVisible(qualityBox);
    qualityBox.setVisible(processor.getState().getProcessingMode() == ProcessingMode::linearPhase);
    qualityAttachment = std::make_unique<juce::AudioProcessorValueTreeState::ComboBoxAttachment>(
        processor.getState().apvts, ParameterIDs::linearQuality, qualityBox);

    matchButton.setButtonText("Match");
    matchButton.setTooltip(hints::match);
    matchButton.setClickingTogglesState(false);
    matchButton.onClick = [this] { showMatch(! isMatchShowing()); };
    content->addAndMakeVisible(matchButton);

    for (int index = 0; index < characterCount; ++index)
        characterBox.addItem(characterNames[index], index + 1);

    tracksButton.setButtonText("Tracks");
    tracksButton.setTooltip(hints::tracks);
    tracksButton.onClick = [this] { showTracksMenu(); };
    content->addAndMakeVisible(tracksButton);

    sketchButton.setButtonText("Sketch");
    sketchButton.setClickingTogglesState(true);
    sketchButton.setTooltip(hints::sketch);
    sketchButton.onClick = [this] { display.setSketchMode(sketchButton.getToggleState()); };
    content->addAndMakeVisible(sketchButton);
    display.onSketchApplied = [this] (int firstBand) {
        selectBand(firstBand);
        afterHistoryMove();
    };

    characterBox.setJustificationType(juce::Justification::centred);
    characterBox.setTooltip(hints::character);
    content->addAndMakeVisible(characterBox);
    characterAttachment = std::make_unique<juce::AudioProcessorValueTreeState::ComboBoxAttachment>(
        processor.getState().apvts, ParameterIDs::character, characterBox);

    presetButton.setTooltip(hints::presets);
    presetButton.onClick = [this] { showPresetMenu(); };
    content->addAndMakeVisible(presetButton);
    refreshPresetButton();

    compareButton.setTooltip(hints::compare);
    compareButton.onClick = [this] { toggleCompare(); };
    compareCopyButton.onClick = [this] { copyCompare(); };
    content->addAndMakeVisible(compareButton);
    content->addAndMakeVisible(compareCopyButton);
    refreshCompareButtons();

    outputSlider.setSliderStyle(juce::Slider::RotaryHorizontalVerticalDrag);
    outputSlider.setTextBoxStyle(juce::Slider::NoTextBox, false, 0, 0);
    outputSlider.setColour(juce::Slider::rotarySliderFillColourId, palette::copper);
    outputSlider.setColour(juce::Slider::rotarySliderOutlineColourId, palette::gridStrong);
    outputSlider.setColour(juce::Slider::thumbColourId, palette::ivory);
    outputSlider.setTooltip(hints::output);
    content->addAndMakeVisible(outputSlider);

    gainScaleSlider.setSliderStyle(juce::Slider::RotaryHorizontalVerticalDrag);
    gainScaleSlider.setTextBoxStyle(juce::Slider::NoTextBox, false, 0, 0);
    gainScaleSlider.setColour(juce::Slider::rotarySliderFillColourId, palette::band(2));
    gainScaleSlider.setColour(juce::Slider::rotarySliderOutlineColourId, palette::gridStrong);
    gainScaleSlider.setColour(juce::Slider::thumbColourId, palette::ivory);
    gainScaleSlider.setTooltip(hints::gainScale);
    content->addAndMakeVisible(gainScaleSlider);
    gainScaleLabel.setText("100%", juce::dontSendNotification);
    gainScaleLabel.setFont(juce::Font(11.0f));
    gainScaleLabel.setColour(juce::Label::textColourId, palette::muted);
    gainScaleLabel.setJustificationType(juce::Justification::centred);
    content->addAndMakeVisible(gainScaleLabel);
    gainScaleAttachment = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment>(
        processor.getState().apvts, ParameterIDs::gainScale, gainScaleSlider);
    outputLabel.setText("0.0 dB", juce::dontSendNotification);
    outputLabel.setFont(juce::Font(11.0f));
    outputLabel.setColour(juce::Label::textColourId, palette::muted);
    outputLabel.setJustificationType(juce::Justification::centred);
    content->addAndMakeVisible(outputLabel);
    outputAttachment = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment>(
        processor.getState().apvts, ParameterIDs::outputGain, outputSlider);

    bypassButton.setClickingTogglesState(true);
    bypassButton.setButtonText("Bypass");
    bypassButton.setTooltip(hints::bypass);
    content->addAndMakeVisible(bypassButton);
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
    processor.getActiveBand().select(display.getSelectedBand());

    for (int index = 0; index < maxBands; ++index)
        processor.getState().apvts.addParameterListener(ParameterIDs::bandId(index, ParameterIDs::solo), this);

    processor.getState().apvts.addParameterListener(ParameterIDs::uiScale, this);
    processor.getState().apvts.addParameterListener(ParameterIDs::fullScreen, this);
    processor.getState().apvts.addParameterListener(ParameterIDs::processingMode, this);

    applyingSize = true;
    updateResizeLimits();
    applySavedSize();
    setResizable(true, true);
    applyingSize = false;
    persistSize = true;
    setHintsEnabled(hintsEnabled());

    // Edits made while the editor was closed, and the solo fix-up above, are
    // not steps.
    processor.getHistory().absorbPending();
    startTimerHz(30);
}

PluginEditor::~PluginEditor()
{
    stopTimer();
    removeMouseListener(activity.get());
    processor.getSpectrum().setCapturing(false);

    for (int index = 0; index < maxBands; ++index)
        processor.getState().apvts.removeParameterListener(ParameterIDs::bandId(index, ParameterIDs::solo), this);

    processor.getState().apvts.removeParameterListener(ParameterIDs::uiScale, this);
    processor.getState().apvts.removeParameterListener(ParameterIDs::fullScreen, this);
    processor.getState().apvts.removeParameterListener(ParameterIDs::processingMode, this);

    setLookAndFeel(nullptr);
}

float PluginEditor::currentScale() const noexcept
{
    return std::max(1.0f, processor.getState().getUiScale());
}

void PluginEditor::updateResizeLimits()
{
    const float scale = currentScale();
    setResizeLimits(juce::roundToInt(static_cast<float>(minimumWidth) * scale),
                    juce::roundToInt(static_cast<float>(minimumHeight) * scale),
                    juce::roundToInt(static_cast<float>(maximumWidth) * scale),
                    juce::roundToInt(static_cast<float>(maximumHeight) * scale));
}

void PluginEditor::setBaseSize(int width, int height)
{
    applyingSize = true;
    processor.getState().apvts.state.setProperty("editorWidth", width, nullptr);
    processor.getState().apvts.state.setProperty("editorHeight", height, nullptr);

    if (auto* parameter = dynamic_cast<juce::AudioParameterBool*>(processor.getState().apvts.getParameter(ParameterIDs::fullScreen)))
        *parameter = false;

    applyingSize = false;
    applySavedSize();
}

void PluginEditor::applySavedSize()
{
    applyingSize = true;
    updateResizeLimits();
    const auto& tree = processor.getState().apvts.state;
    const float scale = currentScale();
    const int width = processor.getState().isFullScreen()
                          ? maximumWidth
                          : juce::jlimit(minimumWidth, maximumWidth, static_cast<int>(tree.getProperty("editorWidth", editorWidth)));
    const int height = processor.getState().isFullScreen()
                           ? maximumHeight
                           : juce::jlimit(minimumHeight, maximumHeight, static_cast<int>(tree.getProperty("editorHeight", editorHeight)));
    setSize(juce::roundToInt(static_cast<float>(width) * scale), juce::roundToInt(static_cast<float>(height) * scale));
    applyingSize = false;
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
    if (display.getSelectedBand() != index)
        display.setSelectedBand(index);

    panel.setBand(index);
    panel.setGroupCount(display.groupCount());
    processor.getActiveBand().select(index);
}

void PluginEditor::parameterChanged(const juce::String& parameterID, float newValue)
{
    if (! applyingSize && (parameterID == ParameterIDs::uiScale || parameterID == ParameterIDs::fullScreen))
        applySavedSize();

    if (parameterID == ParameterIDs::processingMode)
    {
        const bool linear = processor.getState().getProcessingMode() == ProcessingMode::linearPhase;

        if (qualityBox.isVisible() != linear)
        {
            qualityBox.setVisible(linear);

            if (content != nullptr)
                layoutContent(content->getWidth(), content->getHeight());
        }
    }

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

bool PluginEditor::undo()
{
    if (! processor.getHistory().undo(nowMs()))
        return false;

    afterHistoryMove();
    return true;
}

bool PluginEditor::redo()
{
    if (! processor.getHistory().redo(nowMs()))
        return false;

    afterHistoryMove();
    return true;
}

void PluginEditor::afterHistoryMove()
{
    // A band that undo removed cannot stay selected.
    const int selected = display.getSelectedBand();

    if (selected >= 0 && ! bandIsPlaced(processor.getState().bandTarget(selected)))
        selectBand(firstPlacedBand());

    panel.refreshFromParameters();
    display.repaint();
    refreshHistoryButtons();
}

void PluginEditor::toggleCompare()
{
    processor.getCompare().toggle();
    afterHistoryMove();
    refreshCompareButtons();
}

void PluginEditor::copyCompare()
{
    processor.getCompare().copyActiveToOther();
    refreshCompareButtons();
}

void PluginEditor::refreshCompareButtons()
{
    const auto slot = processor.getCompare().active();
    const juce::String from = CompareSlots::name(slot);
    const juce::String to = CompareSlots::name(CompareSlots::other(slot));

    if (compareButton.getButtonText() != from)
    {
        compareButton.setButtonText(from);
        compareCopyButton.setButtonText(from + juce::String(juce::CharPointer_UTF8("\xe2\x86\x92")) + to);
        compareCopyButton.setTooltip("Copy " + from + " to " + to);
    }
}

void PluginEditor::refreshPresetButton()
{
    const auto name = processor.getPresetName();
    const juce::String text = name.isNotEmpty() ? name : juce::String("Presets");

    if (presetButton.getButtonText() != text)
        presetButton.setButtonText(text);
}

void PluginEditor::showPresetMenu()
{
    auto& library = processor.getPresets();
    const auto current = processor.getPresetName();
    juce::PopupMenu menu;
    const auto names = library.names();

    if (names.isEmpty())
        menu.addItem("No saved presets", false, false, [] {});

    for (const auto& name : names)
        menu.addItem(name, true, name == current, [this, name] {
            processor.loadPreset(name);
            afterHistoryMove();
            refreshPresetButton();
        });

    menu.addSeparator();

    if (current.isNotEmpty())
        menu.addItem("Save \"" + current + "\"", [this, current] {
            processor.savePreset(current);
        });

    menu.addItem("Save As...", [this] { askPresetName(); });

    if (current.isNotEmpty() && library.exists(current))
        menu.addItem("Delete \"" + current + "\"", [this, current] {
            processor.getPresets().remove(current);
            refreshPresetButton();
        });

    menu.addSeparator();
    menu.addItem("Default Settings", [this] {
        processor.loadDefaultState();
        afterHistoryMove();
        refreshPresetButton();
    });
    menu.addItem("Show Preset Folder", [this] {
        auto folder = processor.getPresets().folder();
        folder.createDirectory();
        folder.revealToUser();
    });

    menu.showMenuAsync(juce::PopupMenu::Options().withTargetComponent(&presetButton));
}

void PluginEditor::askPresetName()
{
    auto* window = new juce::AlertWindow("Save Preset", "Name for this preset:", juce::MessageBoxIconType::NoIcon, this);
    window->addTextEditor("name", processor.getPresetName());
    window->addButton("Save", 1, juce::KeyPress(juce::KeyPress::returnKey));
    window->addButton("Cancel", 0, juce::KeyPress(juce::KeyPress::escapeKey));

    juce::Component::SafePointer<PluginEditor> safe(this);
    window->enterModalState(true,
                            juce::ModalCallbackFunction::create([safe, window] (int result) {
                                if (result != 1 || safe == nullptr)
                                    return;

                                const auto name = window->getTextEditorContents("name").trim();

                                if (name.isEmpty())
                                    return;

                                if (! safe->processor.savePreset(name))
                                    juce::AlertWindow::showMessageBoxAsync(juce::MessageBoxIconType::WarningIcon,
                                                                           "Save Preset",
                                                                           "The preset could not be written to " + safe->processor.getPresets().folder().getFullPathName());

                                safe->refreshPresetButton();
                            }),
                            true);
}

namespace
{
const juce::Identifier showHintsProperty { "showHints" };
}

bool PluginEditor::hintsEnabled() const
{
    return static_cast<bool>(processor.getState().apvts.state.getProperty(showHintsProperty, true));
}

void PluginEditor::setHintsEnabled(bool enabled)
{
    processor.getState().apvts.state.setProperty(showHintsProperty, enabled, nullptr);

    if (enabled && tooltips == nullptr)
        tooltips = std::make_unique<juce::TooltipWindow>(this, 700);
    else if (! enabled)
        tooltips.reset();
}

void PluginEditor::feedMatch(bool sidechainConnected)
{
    auto& match = processor.getMatch();
    auto& spectrum = processor.getSpectrum();

    if (match.grid().empty())
    {
        std::vector<float> hz(static_cast<size_t>(SpectrumTap::displayBins));

        for (int index = 0; index < SpectrumTap::displayBins; ++index)
            hz[static_cast<size_t>(index)] = spectrum.displayHz(index);

        match.setGrid(hz);
    }

    const int analysis = spectrum.analysisCount();

    if (analysis != lastAnalysis)
    {
        lastAnalysis = analysis;
        match.addFrames(spectrum.preFrameDecibels(),
                        sidechainConnected && spectrum.sidechainFresh() ? spectrum.sidechainFrameDecibels() : nullptr);
    }

    if (isMatchShowing() && ++matchRefreshTick >= 6)
    {
        matchRefreshTick = 0;
        matchPanel->refresh();
    }
}

void PluginEditor::setOverlayShown(int instanceId, bool shown)
{
    if (shown)
        overlayIds.insert(instanceId);
    else
        overlayIds.erase(instanceId);

    refreshOverlays();
}

void PluginEditor::refreshOverlays()
{
    std::vector<InstanceRegistry::Picture> shown;
    std::set<int> alive;

    for (const auto& picture : instanceRegistry().others(processor.getInstanceId()))
    {
        alive.insert(picture.id);

        if (overlayIds.count(picture.id) > 0)
            shown.push_back(picture);
    }

    // An instance that was removed from the session drops out.
    for (auto it = overlayIds.begin(); it != overlayIds.end();)
        it = alive.count(*it) > 0 ? std::next(it) : overlayIds.erase(it);

    display.setOverlays(shown);
    tracksButton.setToggleState(! overlayIds.empty(), juce::dontSendNotification);
}

bool PluginEditor::useInstanceAsReference(int instanceId)
{
    InstanceRegistry::Picture picture;

    if (! instanceRegistry().find(instanceId, picture) || ! picture.hasSpectrum)
        return false;

    auto& match = processor.getMatch();
    match.setSnapshot(std::vector<float>(picture.spectrumDb.begin(), picture.spectrumDb.end()));
    match.setSource(MatchSession::Source::snapshot);
    showMatch(true);
    return true;
}

void PluginEditor::showTracksMenu()
{
    juce::PopupMenu menu;
    const auto others = instanceRegistry().others(processor.getInstanceId());

    if (others.empty())
        menu.addItem("No other Lindir EQ in this session", false, false, [] {});

    for (const auto& picture : others)
    {
        juce::PopupMenu item;
        const int id = picture.id;
        const bool shown = isOverlayShown(id);
        item.addItem("Show curve here", true, shown, [this, id, shown] { setOverlayShown(id, ! shown); });
        item.addItem(picture.hasSpectrum ? "Use its spectrum as match reference"
                                         : "Use its spectrum as match reference (open its analyzer first)",
                     picture.hasSpectrum, false, [this, id] { useInstanceAsReference(id); });
        menu.addSubMenu(picture.name, item, true, nullptr, shown);
    }

    if (! overlayIds.empty())
    {
        menu.addSeparator();
        menu.addItem("Hide all curves", [this] {
            overlayIds.clear();
            refreshOverlays();
        });
    }

    menu.showMenuAsync(juce::PopupMenu::Options().withTargetComponent(&tracksButton));
}

void PluginEditor::showMatch(bool show)
{
    if (show && matchPanel == nullptr)
    {
        matchPanel = std::make_unique<MatchPanel>(processor);
        matchPanel->onClose = [this] { showMatch(false); };
        matchPanel->onApplied = [this] (int firstBand) {
            selectBand(firstBand);
            afterHistoryMove();
        };
        content->addChildComponent(*matchPanel);
    }

    if (matchPanel != nullptr)
    {
        if (! show)
            processor.getMatch().setListening(false);

        matchPanel->setVisible(show);

        if (show)
        {
            layoutContent(content->getWidth(), content->getHeight());
            matchPanel->toFront(false);
            matchPanel->refresh();
        }
    }

    matchButton.setToggleState(show, juce::dontSendNotification);
}

void PluginEditor::setChoice(const char* parameterID, int index)
{
    if (auto* parameter = dynamic_cast<juce::AudioParameterChoice*>(processor.getState().apvts.getParameter(parameterID)))
    {
        parameter->beginChangeGesture();
        *parameter = index;
        parameter->endChangeGesture();
    }
}

void PluginEditor::setToggle(const char* parameterID, bool on)
{
    if (auto* parameter = dynamic_cast<juce::AudioParameterBool*>(processor.getState().apvts.getParameter(parameterID)))
    {
        parameter->beginChangeGesture();
        *parameter = on;
        parameter->endChangeGesture();
    }
}

void PluginEditor::showViewMenu()
{
    auto& apvts = processor.getState().apvts;
    juce::PopupMenu range;
    const auto rangeNames = displayRangeNames();
    const int rangeIndex = dynamic_cast<juce::AudioParameterChoice*>(apvts.getParameter(ParameterIDs::displayRange))->getIndex();

    for (int index = 0; index < rangeNames.size(); ++index)
        range.addItem(rangeNames[index] + " dB", true, index == rangeIndex, [this, index] {
            setChoice(ParameterIDs::displayRange, index);
        });

    juce::PopupMenu scale;
    const auto scaleNames = uiScaleNames();
    const int scaleIndex = dynamic_cast<juce::AudioParameterChoice*>(apvts.getParameter(ParameterIDs::uiScale))->getIndex();

    for (int index = 0; index < scaleNames.size(); ++index)
        scale.addItem(scaleNames[index] + "%", true, index == scaleIndex, [this, index] {
            setChoice(ParameterIDs::uiScale, index);
        });

    juce::PopupMenu menu;
    menu.addSectionHeader("Plot");
    menu.addSubMenu("Range", range);
    const bool snap = processor.getState().isNoteSnapEnabled();
    menu.addItem("Snap to notes", true, snap, [this, snap] { setToggle(ParameterIDs::noteSnap, ! snap); });
    menu.addSectionHeader("Window");
    menu.addSubMenu("Scale", scale);
    menu.addItem("Small", [this] { setBaseSize(smallWidth, smallHeight); });
    menu.addItem("Medium", [this] { setBaseSize(editorWidth, editorHeight); });
    menu.addItem("Large", [this] { setBaseSize(largeWidth, largeHeight); });
    const bool collisions = static_cast<bool>(processor.getState().apvts.state.getProperty(EqDisplay::collisionProperty, true));
    menu.addItem("Show collisions", true, collisions, [this, collisions] {
        processor.getState().apvts.state.setProperty(EqDisplay::collisionProperty, ! collisions, nullptr);
    });
    const bool showHints = hintsEnabled();
    menu.addItem("Help hints", true, showHints, [this, showHints] { setHintsEnabled(! showHints); });
    const bool full = processor.getState().isFullScreen();
    menu.addItem("Full screen", true, full, [this, full] { setToggle(ParameterIDs::fullScreen, ! full); });

    menu.showMenuAsync(juce::PopupMenu::Options().withTargetComponent(&viewButton));
}

void PluginEditor::refreshHistoryButtons()
{
    const auto& history = processor.getHistory();

    if (undoButton != nullptr && undoButton->isEnabled() != history.canUndo())
        undoButton->setEnabled(history.canUndo());

    if (redoButton != nullptr && redoButton->isEnabled() != history.canRedo())
        redoButton->setEnabled(history.canRedo());
}

void PluginEditor::timerCallback()
{
    processor.getHistory().poll(nowMs(), processor.isHostPlaying());
    refreshHistoryButtons();
    refreshCompareButtons();
    refreshPresetButton();

    if (! overlayIds.empty() && ++overlayTick >= 6)
    {
        overlayTick = 0;
        refreshOverlays();
    }

    const bool showAnalyzer = processor.getState().getAnalyzerMode() != AnalyzerMode::off && isShowing();
    const bool sidechainConnected = processor.isSidechainConnected();
    auto& match = processor.getMatch();
    processor.getSpectrum().setCapturing(showAnalyzer || match.isListening());
    processor.getSpectrum().consume();
    feedMatch(sidechainConnected);
    sidechainButton.setAlpha(sidechainConnected ? 1.0f : 0.45f);
    display.setSpectrum(processor.getSpectrum().preDecibels(),
                        processor.getSpectrum().postDecibels(),
                        processor.getSpectrum().sidechainDecibels(),
                        processor.getState().isSidechainTraceEnabled() && sidechainConnected,
                        processor.getState().getAnalyzerMode(),
                        processor.getSampleRate() > 1000.0 ? processor.getSampleRate() : 48000.0);
    panel.refreshFromParameters();
    const auto levels = processor.getOutputMeter();
    float makeupDb = 0.0f;

    if (processor.getState().isAutoGainEnabled())
    {
        BandTarget bands[maxBands];

        for (int index = 0; index < maxBands; ++index)
            bands[index] = processor.getState().bandTarget(index);

        const double rate = processor.getSampleRate() > 1000.0 ? processor.getSampleRate() : 48000.0;
        makeupDb = autoGainMakeupDb(bands, maxBands, rate, processor.getState().getGainScale());
    }

    meter.setLevels(levels.channels, levels.blockPeak, levels.heldPeak, makeupDb, processor.getState().isAutoGainEnabled());
    outputLabel.setText(juce::String(outputSlider.getValue(), 1) + " dB", juce::dontSendNotification);
    gainScaleLabel.setText(juce::String(juce::roundToInt(gainScaleSlider.getValue())) + "%", juce::dontSendNotification);
    display.repaint();
}

bool PluginEditor::keyPressed(const juce::KeyPress& key)
{
    processor.getHistory().noteUserActivity(nowMs());
    const auto modifiers = key.getModifiers();
    const bool z = key.getKeyCode() == 'z' || key.getKeyCode() == 'Z';

    if (z && modifiers.isCommandDown() && ! modifiers.isAltDown())
    {
        if (modifiers.isShiftDown())
            redo();
        else
            undo();

        return true;
    }

    return display.keyPressed(key);
}

void PluginEditor::paint(juce::Graphics& g)
{
    g.fillAll(palette::canvas);
}

void PluginEditor::paintContent(juce::Graphics& g)
{
    g.fillAll(palette::canvas);
    g.setColour(palette::card);
    const int barWidth = content != nullptr ? content->getWidth() : getWidth();
    g.fillRect(0, 0, barWidth, 58);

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
    const float scale = currentScale();
    int baseWidth = juce::roundToInt(static_cast<float>(getWidth()) / scale);
    int baseHeight = juce::roundToInt(static_cast<float>(getHeight()) / scale);

    if (processor.getState().isFullScreen())
    {
        baseWidth = maximumWidth;
        baseHeight = maximumHeight;
    }
    else if (persistSize && ! applyingSize && getWidth() > 0 && getHeight() > 0)
    {
        baseWidth = juce::jlimit(minimumWidth, maximumWidth, baseWidth);
        baseHeight = juce::jlimit(minimumHeight, maximumHeight, baseHeight);
        processor.getState().apvts.state.setProperty("editorWidth", baseWidth, nullptr);
        processor.getState().apvts.state.setProperty("editorHeight", baseHeight, nullptr);
    }

    if (content != nullptr)
    {
        content->setBounds(0, 0, std::max(1, baseWidth), std::max(1, baseHeight));
        content->setTransform(juce::AffineTransform::scale(scale));
    }

    layoutContent(std::max(1, baseWidth), std::max(1, baseHeight));
}

void PluginEditor::layoutContent(int width, int height)
{
    auto bounds = juce::Rectangle<int>(0, 0, width, height);
    auto bar = bounds.removeFromTop(58).reduced(8, 10);
    bar.removeFromLeft(148);

    // Right-hand group first, so it never gets squeezed off the bar.
    bypassButton.setBounds(bar.removeFromRight(62).withSizeKeepingCentre(62, 28));
    bar.removeFromRight(3);
    auto outputArea = bar.removeFromRight(48);
    outputLabel.setBounds(outputArea.removeFromBottom(14));
    outputSlider.setBounds(outputArea);
    bar.removeFromRight(3);
    auto scaleArea = bar.removeFromRight(48);
    gainScaleLabel.setBounds(scaleArea.removeFromBottom(14));
    gainScaleSlider.setBounds(scaleArea);
    bar.removeFromRight(8);

    modeBox.setBounds(bar.removeFromLeft(120).withSizeKeepingCentre(120, 28));

    if (qualityBox.isVisible())
    {
        bar.removeFromLeft(2);
        qualityBox.setBounds(bar.removeFromLeft(80).withSizeKeepingCentre(80, 28));
    }

    bar.removeFromLeft(2);
    analyzerBox.setBounds(bar.removeFromLeft(78).withSizeKeepingCentre(78, 28));
    bar.removeFromLeft(2);
    sidechainButton.setBounds(bar.removeFromLeft(32).withSizeKeepingCentre(32, 28));
    bar.removeFromLeft(2);
    viewButton.setBounds(bar.removeFromLeft(48).withSizeKeepingCentre(48, 28));
    bar.removeFromLeft(2);
    phaseButton.setBounds(bar.removeFromLeft(44).withSizeKeepingCentre(44, 28));
    bar.removeFromLeft(6);
    undoButton->setBounds(bar.removeFromLeft(28).withSizeKeepingCentre(28, 28));
    bar.removeFromLeft(2);
    redoButton->setBounds(bar.removeFromLeft(28).withSizeKeepingCentre(28, 28));
    bar.removeFromLeft(6);
    compareButton.setBounds(bar.removeFromLeft(28).withSizeKeepingCentre(28, 28));
    bar.removeFromLeft(2);
    compareCopyButton.setBounds(bar.removeFromLeft(50).withSizeKeepingCentre(50, 28));
    bar.removeFromLeft(6);
    const int presetWidth = juce::jlimit(0, 200, bar.getWidth());
    presetButton.setBounds(bar.removeFromLeft(presetWidth).withSizeKeepingCentre(presetWidth, 28));

    auto meterColumn = bounds.removeFromRight(112).reduced(4, 4);
    matchButton.setBounds(meterColumn.removeFromTop(28).reduced(4, 1));
    meterColumn.removeFromTop(4);
    characterBox.setBounds(meterColumn.removeFromTop(26).reduced(4, 0));
    meterColumn.removeFromTop(4);
    sketchButton.setBounds(meterColumn.removeFromTop(28).reduced(4, 1));
    meterColumn.removeFromTop(4);
    tracksButton.setBounds(meterColumn.removeFromTop(28).reduced(4, 1));
    meterColumn.removeFromTop(4);
    meter.setBounds(meterColumn);
    display.setBounds(bounds.reduced(6, 4));

    const auto plot = display.getPlotBounds().translated(static_cast<float>(display.getX()),
                                                         static_cast<float>(display.getY()));
    const int panelWidth = juce::jlimit(300, 360, getWidth() / 4);
    const int panelHeight = 388;
    auto panelBounds = plot.toNearestInt().removeFromTop(panelHeight + 16).removeFromRight(panelWidth + 16).reduced(10);
    panel.setBounds(panelBounds);

    if (matchPanel != nullptr)
    {
        const auto plotArea = plot.toNearestInt();
        matchPanel->setBounds(plotArea.getX() + 10, plotArea.getY() + 10, 340, 304);
    }
}

} // namespace lindir
