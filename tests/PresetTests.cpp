// Copyright (c) 2026 Guacrs
// SPDX-License-Identifier: GPL-3.0-or-later

#include "PluginProcessor.h"
#include "UI/PluginEditor.h"

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

namespace
{

using lindir::PresetLibrary;
namespace ids = lindir::ParameterIDs;

float plain(lindir::LindirEQAudioProcessor& processor, const juce::String& id)
{
    auto* p = processor.getState().apvts.getParameter(id);
    REQUIRE(p != nullptr);
    return p->convertFrom0to1(p->getValue());
}

void setPlain(lindir::LindirEQAudioProcessor& processor, const juce::String& id, float value)
{
    auto* p = processor.getState().apvts.getParameter(id);
    REQUIRE(p != nullptr);
    p->setValueNotifyingHost(p->convertTo0to1(value));
}

struct TempFolder
{
    TempFolder()
        : folder(juce::File::getSpecialLocation(juce::File::tempDirectory)
                     .getChildFile("LindirPresetTest-" + juce::Uuid().toString()))
    {
    }

    ~TempFolder() { folder.deleteRecursively(); }

    juce::File folder;
};

const juce::String gain1 = ids::bandId(0, ids::gain);
const juce::String freq1 = ids::bandId(0, ids::frequency);
const juce::String type1 = ids::bandId(0, ids::type);

} // namespace

TEST_CASE("Default preset folder is the user Audio Unit preset folder")
{
    const auto path = PresetLibrary::defaultFolder().getFullPathName();
    CHECK(path.endsWith("Library/Audio/Presets/Guacrs/Lindir EQ"));
}

TEST_CASE("A preset saves, lists, and loads back")
{
    TempFolder temp;
    lindir::LindirEQAudioProcessor processor;
    processor.setPresetFolder(temp.folder);

    setPlain(processor, gain1, 4.5f);
    setPlain(processor, freq1, 320.0f);
    setPlain(processor, type1, static_cast<float>(lindir::EqType::lowShelf));
    REQUIRE(processor.savePreset("Warm Vocal"));
    CHECK(processor.getPresetName() == "Warm Vocal");
    CHECK(temp.folder.getChildFile("Warm Vocal.lindirpreset").existsAsFile());

    REQUIRE(processor.savePreset("air"));
    const auto names = processor.getPresets().names();
    REQUIRE(names.size() == 2);
    CHECK(names[0] == "air"); // natural, case-insensitive order
    CHECK(names[1] == "Warm Vocal");

    lindir::LindirEQAudioProcessor other;
    other.setPresetFolder(temp.folder);
    REQUIRE(other.loadPreset("Warm Vocal"));
    CHECK(plain(other, gain1) == Catch::Approx(4.5f).margin(1.0e-3));
    CHECK(plain(other, freq1) == Catch::Approx(320.0f).epsilon(1.0e-3));
    CHECK(static_cast<int>(plain(other, type1)) == static_cast<int>(lindir::EqType::lowShelf));
    CHECK(other.getPresetName() == "Warm Vocal");

    CHECK_FALSE(other.loadPreset("Missing"));
}

TEST_CASE("Loading a preset is one undo step and Default Settings resets")
{
    TempFolder temp;
    lindir::LindirEQAudioProcessor processor;
    processor.setPresetFolder(temp.folder);
    setPlain(processor, gain1, 6.0f);
    REQUIRE(processor.savePreset("Six"));

    setPlain(processor, gain1, -2.0f);
    setPlain(processor, ids::outputGain, 3.0f);
    REQUIRE(processor.loadPreset("Six"));
    CHECK(plain(processor, gain1) == Catch::Approx(6.0f).margin(1.0e-3));
    CHECK(plain(processor, ids::outputGain) == Catch::Approx(0.0f).margin(1.0e-3));

    REQUIRE(processor.getHistory().undo(1000.0));
    CHECK(plain(processor, gain1) == Catch::Approx(-2.0f).margin(1.0e-3));
    CHECK(plain(processor, ids::outputGain) == Catch::Approx(3.0f).margin(1.0e-3));

    processor.loadDefaultState();
    CHECK(plain(processor, gain1) == Catch::Approx(0.0f).margin(1.0e-3));
    CHECK(plain(processor, ids::outputGain) == Catch::Approx(0.0f).margin(1.0e-3));
    CHECK(processor.getPresetName().isEmpty());
}

TEST_CASE("Preset names are made safe for the file system")
{
    TempFolder temp;
    PresetLibrary library(temp.folder);
    lindir::LindirEQAudioProcessor processor;
    const auto snapshot = lindir::StateSnapshot::capture(processor.getState().apvts);

    CHECK_FALSE(library.save("   ", snapshot));
    CHECK_FALSE(library.save("Name", juce::ValueTree("Other")));
    REQUIRE(library.save("../Kick: low/end", snapshot));

    // The file stays inside the folder and the name inside it is unchanged.
    REQUIRE(temp.folder.findChildFiles(juce::File::findFiles, false).size() == 1);
    CHECK(library.names()[0] == "../Kick: low/end");
    CHECK(library.load("../Kick: low/end").isValid());
    CHECK(library.exists("../Kick: low/end"));
    CHECK(library.remove("../Kick: low/end"));
    CHECK(library.names().isEmpty());
}

TEST_CASE("Unreadable, foreign, and newer preset files are skipped")
{
    TempFolder temp;
    REQUIRE(temp.folder.createDirectory());
    temp.folder.getChildFile("broken.lindirpreset").replaceWithText("<LindirPreset");
    temp.folder.getChildFile("foreign.lindirpreset").replaceWithText("<Other/>");
    temp.folder.getChildFile("future.lindirpreset").replaceWithText(
        "<LindirPreset formatVersion=\"99\" name=\"future\"><Snapshot/></LindirPreset>");
    temp.folder.getChildFile("notes.txt").replaceWithText("not a preset");

    PresetLibrary library(temp.folder);
    CHECK(library.names().isEmpty());
    CHECK_FALSE(library.load("future").isValid());
}

TEST_CASE("A renamed preset file still loads by the name inside it")
{
    TempFolder temp;
    PresetLibrary library(temp.folder);
    lindir::LindirEQAudioProcessor processor;
    setPlain(processor, gain1, 2.0f);
    REQUIRE(library.save("Bright", lindir::StateSnapshot::capture(processor.getState().apvts)));
    REQUIRE(temp.folder.getChildFile("Bright.lindirpreset").moveFileTo(temp.folder.getChildFile("renamed.lindirpreset")));

    CHECK(library.names().contains("Bright"));
    CHECK(library.load("Bright").isValid());
}

TEST_CASE("The preset name is kept with the session")
{
    TempFolder temp;
    juce::MemoryBlock block;

    {
        lindir::LindirEQAudioProcessor processor;
        processor.setPresetFolder(temp.folder);
        REQUIRE(processor.savePreset("Master Bus"));
        processor.getStateInformation(block);
    }

    lindir::LindirEQAudioProcessor restored;
    restored.setStateInformation(block.getData(), static_cast<int>(block.getSize()));
    CHECK(restored.getPresetName() == "Master Bus");

    lindir::PluginEditor editor(restored);
    CHECK(editor.getWidth() > 0);
}
