// Copyright (c) 2026 Guacrs
// SPDX-License-Identifier: GPL-3.0-or-later

#include "MatchPanel.h"

#include "HelpHints.h"
#include "UiPalette.h"

namespace lindir
{

namespace
{
void styleCaption(juce::Label& label, const juce::String& text)
{
    label.setText(text, juce::dontSendNotification);
    label.setFont(juce::Font(12.0f));
    label.setColour(juce::Label::textColourId, palette::muted);
}

void styleBar(juce::Slider& slider)
{
    slider.setSliderStyle(juce::Slider::LinearHorizontal);
    slider.setTextBoxStyle(juce::Slider::TextBoxRight, false, 48, 18);
    slider.setColour(juce::Slider::trackColourId, palette::copper);
    slider.setColour(juce::Slider::backgroundColourId, palette::gridStrong);
    slider.setColour(juce::Slider::thumbColourId, palette::ivory);
    slider.setColour(juce::Slider::textBoxOutlineColourId, palette::gridStrong);
    slider.setColour(juce::Slider::textBoxTextColourId, palette::ivory);
}

double secondsFor(int frames, double sampleRate)
{
    // The analyzer runs every half frame.
    return static_cast<double>(frames) * static_cast<double>(SpectrumTap::fftSize / 2)
         / (sampleRate > 1000.0 ? sampleRate : 48000.0);
}
} // namespace

MatchPanel::MatchPanel(LindirEQAudioProcessor& processorIn)
    : processor(processorIn)
{
    auto& match = processor.getMatch();

    title.setText("EQ Match", juce::dontSendNotification);
    title.setFont(juce::Font(15.0f, juce::Font::bold));
    title.setColour(juce::Label::textColourId, palette::ivory);
    addAndMakeVisible(title);

    close.setButtonText("Close");
    close.onClick = [this] {
        processor.getMatch().setListening(false);

        if (onClose)
            onClose();
    };
    addAndMakeVisible(close);

    sourceBox.addItem("Reference: sidechain", 1);
    sourceBox.addItem("Reference: snapshot", 2);
    sourceBox.setSelectedId(match.getSource() == MatchSession::Source::snapshot ? 2 : 1, juce::dontSendNotification);
    sourceBox.onChange = [this] {
        processor.getMatch().setSource(sourceBox.getSelectedId() == 2 ? MatchSession::Source::snapshot
                                                                       : MatchSession::Source::sidechain);
        refresh();
    };
    sourceBox.setTooltip(hints::matchSource);
    addAndMakeVisible(sourceBox);

    snapshotButton.setButtonText("Snapshot");
    snapshotButton.setTooltip(hints::matchSnapshot);
    snapshotButton.onClick = [this] { showSnapshotMenu(); };
    addAndMakeVisible(snapshotButton);

    listen.setButtonText("Listen");
    listen.setClickingTogglesState(true);
    listen.setColour(juce::TextButton::buttonOnColourId, palette::copper);
    listen.setTooltip(hints::matchListen);
    listen.onClick = [this] {
        processor.getMatch().setListening(listen.getToggleState());
        refresh();
    };
    addAndMakeVisible(listen);

    clearButton.setButtonText("Clear");
    clearButton.setTooltip(hints::matchClear);
    clearButton.onClick = [this] {
        processor.getMatch().clear();
        refresh();
    };
    addAndMakeVisible(clearButton);

    status.setFont(juce::Font(11.0f));
    status.setColour(juce::Label::textColourId, palette::muted);
    addAndMakeVisible(status);

    styleCaption(amountLabel, "Amount");
    addAndMakeVisible(amountLabel);
    styleBar(amountSlider);
    amountSlider.setRange(0.0, 100.0, 1.0);
    amountSlider.setTextValueSuffix("%");
    amountSlider.setValue(match.getAmount() * 100.0, juce::dontSendNotification);
    amountSlider.setTooltip(hints::matchAmount);
    amountSlider.onValueChange = [this] {
        processor.getMatch().setAmount(static_cast<float>(amountSlider.getValue() / 100.0));
        repaint();
    };
    addAndMakeVisible(amountSlider);

    styleCaption(bandsLabel, "Bands");
    addAndMakeVisible(bandsLabel);
    styleBar(bandsSlider);
    bandsSlider.setRange(1.0, static_cast<double>(eqmatch::maximumBandCount), 1.0);
    bandsSlider.setValue(match.getBandCount(), juce::dontSendNotification);
    bandsSlider.setTooltip(hints::matchBands);
    bandsSlider.onValueChange = [this] {
        processor.getMatch().setBandCount(juce::roundToInt(bandsSlider.getValue()));
    };
    addAndMakeVisible(bandsSlider);

    applyNow.setButtonText("Apply");
    applyNow.setTooltip(hints::matchApply);
    applyNow.onClick = [this] { applyMatch(); };
    addAndMakeVisible(applyNow);

    refresh();
}

void MatchPanel::refresh()
{
    auto& match = processor.getMatch();
    const double rate = processor.getSampleRate();
    juce::String text = "This track " + juce::String(secondsFor(match.currentFrames(), rate), 1) + " s";

    if (match.getSource() == MatchSession::Source::sidechain)
        text << "  ·  Sidechain " << juce::String(secondsFor(match.sidechainFrames(), rate), 1) << " s";
    else
        text << (match.hasSnapshot() ? "  ·  Snapshot stored" : "  ·  No snapshot");

    status.setText(text, juce::dontSendNotification);
    listen.setToggleState(match.isListening(), juce::dontSendNotification);
    applyNow.setEnabled(match.hasCurrent() && match.hasReference());
    repaint();
}

void MatchPanel::showSnapshotMenu()
{
    auto& match = processor.getMatch();
    juce::PopupMenu menu;
    menu.addItem("Store sidechain as snapshot", match.sidechainFrames() > 0, false, [this] {
        if (processor.getMatch().storeSidechainAsSnapshot())
            sourceBox.setSelectedId(2);
    });
    menu.addItem("Store this track as snapshot", match.hasCurrent(), false, [this] {
        processor.getMatch().storeCurrentAsSnapshot();
        refresh();
    });
    menu.addSeparator();
    menu.addItem("Save snapshot...", match.hasSnapshot(), false, [this] { askSnapshotName(); });

    juce::PopupMenu load;
    const auto names = match.savedNames();

    for (const auto& name : names)
        load.addItem(name, [this, name] {
            if (processor.getMatch().loadSnapshot(name))
                sourceBox.setSelectedId(2);
        });

    menu.addSubMenu("Load snapshot", load, ! names.isEmpty());
    menu.showMenuAsync(juce::PopupMenu::Options().withTargetComponent(&snapshotButton));
}

void MatchPanel::askSnapshotName()
{
    auto* window = new juce::AlertWindow("Save Snapshot", "Name for this reference spectrum:", juce::MessageBoxIconType::NoIcon, this);
    window->addTextEditor("name", {});
    window->addButton("Save", 1, juce::KeyPress(juce::KeyPress::returnKey));
    window->addButton("Cancel", 0, juce::KeyPress(juce::KeyPress::escapeKey));
    juce::Component::SafePointer<MatchPanel> safe(this);
    window->enterModalState(true,
                            juce::ModalCallbackFunction::create([safe, window] (int result) {
                                if (result == 1 && safe != nullptr)
                                    safe->processor.getMatch().saveSnapshot(window->getTextEditorContents("name"));
                            }),
                            true);
}

void MatchPanel::applyMatch()
{
    const auto written = processor.getMatch().apply(processor.getSampleRate());

    if (written.empty())
    {
        juce::AlertWindow::showMessageBoxAsync(juce::MessageBoxIconType::InfoIcon,
                                               "EQ Match",
                                               "Nothing to apply: listen to both this track and the reference first, "
                                               "and keep at least one band slot free.");
        return;
    }

    processor.getMatch().setListening(false);
    refresh();

    if (onApplied)
        onApplied(written.front());
}

void MatchPanel::drawCurves(juce::Graphics& g, juce::Rectangle<float> area) const
{
    auto& match = processor.getMatch();
    const auto& hz = match.grid();
    g.setColour(palette::plot);
    g.fillRoundedRectangle(area, 4.0f);

    if (hz.size() < 2)
        return;

    const float logLow = std::log(eqmatch::lowestHz);
    const float logHigh = std::log(eqmatch::highestHz);
    auto xFor = [&] (float f) { return area.getX() + (std::log(f) - logLow) / (logHigh - logLow) * area.getWidth(); };
    const float range = 12.0f;
    auto yFor = [&] (float db) {
        const float clamped = juce::jlimit(-range, range, db);
        return area.getCentreY() - clamped / range * area.getHeight() * 0.45f;
    };

    g.setColour(palette::grid);
    g.drawHorizontalLine(juce::roundToInt(area.getCentreY()), area.getX(), area.getRight());

    // The two spectra, each centred on its own mean over the fit range.
    auto drawSpectrum = [&] (const std::vector<float>& db, juce::Colour colour) {
        if (db.size() != hz.size())
            return;

        double mean = 0.0;
        int used = 0;

        for (size_t i = 0; i < hz.size(); ++i)
            if (hz[i] >= eqmatch::lowestHz && hz[i] <= eqmatch::highestHz)
            {
                mean += db[i];
                ++used;
            }

        mean = used > 0 ? mean / used : 0.0;
        const auto smooth = eqmatch::smoothOctaves(hz, db, 1.0f / 6.0f);
        juce::Path path;
        bool started = false;

        for (size_t i = 0; i < hz.size(); ++i)
        {
            if (hz[i] < eqmatch::lowestHz || hz[i] > eqmatch::highestHz)
                continue;

            const juce::Point<float> p { xFor(hz[i]), yFor(static_cast<float>(smooth[i] - mean) * 0.5f) };

            if (! started)
                path.startNewSubPath(p);
            else
                path.lineTo(p);

            started = true;
        }

        g.setColour(colour);
        g.strokePath(path, juce::PathStrokeType(1.2f));
    };

    if (match.hasReference())
        drawSpectrum(match.referenceDb(), palette::sidechainTrace.withAlpha(0.8f));

    if (match.hasCurrent())
        drawSpectrum(match.currentDb(), palette::ivory.withAlpha(0.6f));

    const auto curve = match.target();

    if (curve.size() == hz.size())
    {
        juce::Path path;
        bool started = false;

        for (size_t i = 0; i < hz.size(); ++i)
        {
            if (hz[i] < eqmatch::lowestHz || hz[i] > eqmatch::highestHz)
                continue;

            const juce::Point<float> p { xFor(hz[i]), yFor(curve[i]) };

            if (! started)
                path.startNewSubPath(p);
            else
                path.lineTo(p);

            started = true;
        }

        g.setColour(palette::copper);
        g.strokePath(path, juce::PathStrokeType(2.0f));
    }
}

void MatchPanel::paint(juce::Graphics& g)
{
    auto bounds = getLocalBounds().toFloat();
    g.setColour(palette::card.withAlpha(0.97f));
    g.fillRoundedRectangle(bounds, 8.0f);
    g.setColour(palette::gridStrong);
    g.drawRoundedRectangle(bounds.reduced(0.5f), 8.0f, 1.0f);
    drawCurves(g, graphArea.toFloat());
}

void MatchPanel::resized()
{
    auto area = getLocalBounds().reduced(12, 8);
    auto top = area.removeFromTop(24);
    close.setBounds(top.removeFromRight(56).reduced(0, 1));
    title.setBounds(top);
    area.removeFromTop(6);

    auto sourceRow = area.removeFromTop(24);
    snapshotButton.setBounds(sourceRow.removeFromRight(84).reduced(0, 1));
    sourceRow.removeFromRight(6);
    sourceBox.setBounds(sourceRow.reduced(0, 1));
    area.removeFromTop(6);

    graphArea = area.removeFromTop(110);
    area.removeFromTop(6);

    auto listenRow = area.removeFromTop(24);
    listen.setBounds(listenRow.removeFromLeft(70).reduced(0, 1));
    listenRow.removeFromLeft(4);
    clearButton.setBounds(listenRow.removeFromLeft(56).reduced(0, 1));
    listenRow.removeFromLeft(8);
    status.setBounds(listenRow);
    area.removeFromTop(6);

    auto amountRow = area.removeFromTop(22);
    amountLabel.setBounds(amountRow.removeFromLeft(56));
    amountSlider.setBounds(amountRow);
    area.removeFromTop(2);
    auto bandsRow = area.removeFromTop(22);
    bandsLabel.setBounds(bandsRow.removeFromLeft(56));
    bandsSlider.setBounds(bandsRow);
    area.removeFromTop(8);
    applyNow.setBounds(area.removeFromTop(28));
}

} // namespace lindir
