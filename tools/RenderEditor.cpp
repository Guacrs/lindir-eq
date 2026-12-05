// Copyright (c) 2026 Guacrs
// SPDX-License-Identifier: GPL-3.0-or-later

#include "PluginProcessor.h"
#include "UI/BandEdit.h"
#include "UI/PluginEditor.h"

#include <juce_gui_basics/juce_gui_basics.h>

#include <cmath>
#include <iostream>

namespace
{

int fail(const char* message)
{
    std::cerr << "LindirScreenshot: " << message << '\n';
    return 1;
}

lindir::BandDraft band(lindir::EqType type, float hz, float db, float q, int slope)
{
    lindir::BandDraft draft;
    draft.type = type;
    draft.frequencyHz = hz;
    draft.gainDb = db;
    draft.q = q;
    draft.slopeDb = slope;
    draft.enabled = true;
    return draft;
}

} // namespace

int main(int argc, char* argv[])
{
    juce::ScopedJuceInitialiser_GUI initialiser;

    if (argc < 2)
        return fail("usage: LindirScreenshot output.png");

    lindir::LindirEQAudioProcessor processor;
    auto& state = processor.getState();
    lindir::applyDraft(state, 0, band(lindir::EqType::lowCut, 80.0f, 0.0f, lindir::butterworthQ, 12));
    lindir::applyDraft(state, 1, band(lindir::EqType::lowShelf, 180.0f, 2.5f, lindir::butterworthQ, 12));
    lindir::applyDraft(state, 2, band(lindir::EqType::bell, 400.0f, -2.5f, 1.2f, 12));
    lindir::applyDraft(state, 3, band(lindir::EqType::bell, 2200.0f, 3.5f, 1.4f, 12));
    lindir::applyDraft(state, 4, band(lindir::EqType::highShelf, 8000.0f, 2.5f, lindir::butterworthQ, 12));
    lindir::setBandPlacement(state, 2, lindir::StereoPlacement::left);
    lindir::setBandPlacement(state, 3, lindir::StereoPlacement::mid);
    lindir::setBandPlacement(state, 4, lindir::StereoPlacement::side);
    lindir::setBandDynamics(state, 2, true, -18.0f, 9.0f, 12.0f, 140.0f);

    {
        juce::AudioProcessor::BusesLayout layout;
        layout.inputBuses.add(juce::AudioChannelSet::stereo());
        layout.inputBuses.add(juce::AudioChannelSet::disabled());
        layout.outputBuses.add(juce::AudioChannelSet::stereo());

        if (! processor.setBusesLayout(layout))
            return fail("could not set the stereo layout");

        constexpr double sampleRate = 48000.0;
        constexpr int blockSize = 512;
        processor.setRateAndBufferSizeDetails(sampleRate, blockSize);
        processor.prepareToPlay(sampleRate, blockSize);
        juce::AudioBuffer<float> tone(2, blockSize * 8);
        juce::MidiBuffer midi;

        for (int sample = 0; sample < tone.getNumSamples(); ++sample)
        {
            const double time = static_cast<double>(sample) / sampleRate;
            const float left = 0.22f * static_cast<float>(std::sin(2.0 * 3.14159265358979323846 * 196.0 * time))
                             + 0.08f * static_cast<float>(std::sin(2.0 * 3.14159265358979323846 * 740.0 * time));
            tone.setSample(0, sample, left);
            tone.setSample(1, sample, left * 0.72f);
        }

        processor.processBlock(tone, midi);
    }

    const std::unique_ptr<juce::AudioProcessorEditor> editor(processor.createEditor());

    if (editor == nullptr)
        return fail("editor was not created");

    editor->setSize(lindir::PluginEditor::editorWidth, lindir::PluginEditor::editorHeight);

    if (auto* view = dynamic_cast<lindir::PluginEditor*>(editor.get()))
        view->selectBand(2);

    // Paint once so the GPL splash starts its timer, then let that splash fade
    // before grabbing the picture a host user sees a moment later.
    {
        juce::Image warmup(juce::Image::ARGB, editor->getWidth(), editor->getHeight(), true);
        juce::Graphics warmupGraphics(warmup);
        editor->paintEntireComponent(warmupGraphics, true);
    }

    juce::Timer::callAfterDelay(4600, []
    {
        if (auto* messages = juce::MessageManager::getInstanceWithoutCreating())
            messages->stopDispatchLoop();
    });
    juce::MessageManager::getInstance()->runDispatchLoop();

    const auto image = editor->createComponentSnapshot(editor->getLocalBounds(), true, 2.0f);

    if (! image.isValid() || image.getWidth() < lindir::PluginEditor::editorWidth)
        return fail("snapshot was empty");

    juce::File output(juce::String::fromUTF8(argv[1]));

    if (output.getParentDirectory().getFullPathName().isNotEmpty())
        output.getParentDirectory().createDirectory();

    output.deleteFile();
    juce::FileOutputStream stream(output);

    if (! stream.openedOk())
        return fail("could not open the output file");

    juce::PNGImageFormat png;

    if (! png.writeImageToStream(image, stream))
        return fail("could not write the PNG");

    stream.flush();
    std::cout << "Wrote " << output.getFullPathName() << " (" << image.getWidth() << "x" << image.getHeight() << ")\n";
    return 0;
}
