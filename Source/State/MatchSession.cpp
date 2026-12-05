// Copyright (c) 2026 Guacrs
// SPDX-License-Identifier: GPL-3.0-or-later

#include "MatchSession.h"

#include "PresetLibrary.h"
#include "UI/GraphGeometry.h"

#include <algorithm>
#include <cmath>

namespace lindir
{

namespace
{
const juce::Identifier dbProperty { "db" };
const juce::Identifier nameProperty { "name" };
const juce::Identifier versionProperty { "formatVersion" };
const juce::Identifier fileRoot { "LindirReference" };

juce::String encode(const std::vector<float>& values)
{
    juce::StringArray parts;

    for (const float value : values)
        parts.add(juce::String(value, 2));

    return parts.joinIntoString(" ");
}

std::vector<float> decode(const juce::String& text)
{
    std::vector<float> values;
    juce::StringArray parts;
    parts.addTokens(text, " ", "");
    parts.removeEmptyStrings();

    for (const auto& part : parts)
    {
        const float value = part.getFloatValue();
        values.push_back(std::isfinite(value) ? value : -120.0f);
    }

    return values;
}

template <typename Parameter>
void write(PluginState& state, int band, const char* field, float plain)
{
    if (auto* parameter = dynamic_cast<Parameter*>(state.apvts.getParameter(ParameterIDs::bandId(band, field))))
    {
        parameter->beginChangeGesture();
        parameter->setValueNotifyingHost(parameter->convertTo0to1(plain));
        parameter->endChangeGesture();
    }
}
} // namespace

MatchSession::MatchSession(PluginState& stateIn, ParameterHistory& historyIn, juce::File referenceFolder)
    : state(stateIn),
      history(historyIn),
      references(std::move(referenceFolder))
{
}

juce::File MatchSession::defaultFolder()
{
    return PresetLibrary::defaultFolder().getChildFile("References");
}

void MatchSession::setGrid(const std::vector<float>& newHz)
{
    if (newHz == hz)
        return;

    hz = newHz;
    current.resize(static_cast<int>(hz.size()));
    sidechain.resize(static_cast<int>(hz.size()));
}

void MatchSession::addFrames(const float* currentFrame, const float* sidechainFrame)
{
    if (! listening || hz.empty())
        return;

    current.add(currentFrame);

    if (sidechainFrame != nullptr)
        sidechain.add(sidechainFrame);
}

void MatchSession::clear()
{
    current.clear();
    sidechain.clear();
}

bool MatchSession::hasSnapshot() const
{
    return snapshot().size() == hz.size() && ! hz.empty();
}

std::vector<float> MatchSession::snapshot() const
{
    const auto tree = state.apvts.state.getChildWithName(treeType);
    return tree.isValid() ? decode(tree.getProperty(dbProperty).toString()) : std::vector<float> {};
}

void MatchSession::setSnapshot(const std::vector<float>& db)
{
    auto tree = state.apvts.state.getChildWithName(treeType);

    if (! tree.isValid())
    {
        tree = juce::ValueTree(treeType);
        state.apvts.state.appendChild(tree, nullptr);
    }

    tree.setProperty(dbProperty, encode(db), nullptr);
}

bool MatchSession::storeSidechainAsSnapshot()
{
    if (sidechain.frames() <= 0)
        return false;

    setSnapshot(sidechain.decibels());
    return true;
}

bool MatchSession::storeCurrentAsSnapshot()
{
    if (current.frames() <= 0)
        return false;

    setSnapshot(current.decibels());
    return true;
}

std::vector<float> MatchSession::referenceDb() const
{
    return source == Source::snapshot ? snapshot() : sidechain.decibels();
}

bool MatchSession::hasReference() const
{
    return source == Source::snapshot ? hasSnapshot() : sidechain.frames() > 0;
}

juce::File MatchSession::fileFor(const juce::String& name) const
{
    return references.getChildFile(PresetLibrary::fileNameFor(name) + fileExtension);
}

juce::StringArray MatchSession::savedNames() const
{
    juce::StringArray names;

    for (const auto& entry : juce::RangedDirectoryIterator(references, false, "*" + fileExtension, juce::File::findFiles))
    {
        const auto xml = juce::XmlDocument::parse(entry.getFile());

        if (xml == nullptr || ! xml->hasTagName(fileRoot.toString()))
            continue;

        const auto name = xml->getStringAttribute(nameProperty.toString()).trim();
        names.addIfNotAlreadyThere(name.isNotEmpty() ? name : entry.getFile().getFileNameWithoutExtension());
    }

    names.sortNatural();
    return names;
}

bool MatchSession::saveSnapshot(const juce::String& name) const
{
    const auto values = snapshot();

    if (values.empty() || PresetLibrary::fileNameFor(name).isEmpty() || ! references.createDirectory())
        return false;

    juce::XmlElement xml(fileRoot.toString());
    xml.setAttribute(versionProperty.toString(), 1);
    xml.setAttribute(nameProperty.toString(), name.trim());
    xml.setAttribute("bins", static_cast<int>(values.size()));
    xml.setAttribute(dbProperty.toString(), encode(values));
    return xml.writeTo(fileFor(name));
}

bool MatchSession::loadSnapshot(const juce::String& name)
{
    const auto xml = juce::XmlDocument::parse(fileFor(name));

    if (xml == nullptr || ! xml->hasTagName(fileRoot.toString()) || xml->getIntAttribute(versionProperty.toString()) > 1)
        return false;

    const auto values = decode(xml->getStringAttribute(dbProperty.toString()));

    if (values.empty() || (! hz.empty() && values.size() != hz.size()))
        return false;

    setSnapshot(values);
    source = Source::snapshot;
    return true;
}

std::vector<float> MatchSession::target() const
{
    if (! hasCurrent() || ! hasReference())
        return {};

    return eqmatch::targetCurve(hz, referenceDb(), currentDb(), amount);
}

std::vector<int> MatchSession::apply(double sampleRate)
{
    std::vector<int> written;
    const auto curve = target();

    if (curve.empty())
        return written;

    const auto bands = eqmatch::fit(hz, curve, bandCount, sampleRate > 1000.0 ? sampleRate : 48000.0);

    if (bands.empty())
        return written;

    history.commitNow();

    for (const auto& band : bands)
    {
        int slot = -1;

        for (int index = 0; index < maxBands; ++index)
        {
            if (! bandIsPlaced(state.bandTarget(index))
                && std::find(written.begin(), written.end(), index) == written.end())
            {
                slot = index;
                break;
            }
        }

        if (slot < 0)
            break;

        write<juce::AudioParameterChoice>(state, slot, ParameterIDs::type, static_cast<float>(band.type));
        write<juce::AudioParameterFloat>(state, slot, ParameterIDs::frequency, band.frequencyHz);
        write<juce::AudioParameterFloat>(state, slot, ParameterIDs::gain, band.gainDb);
        write<juce::AudioParameterFloat>(state, slot, ParameterIDs::q, band.q);
        write<juce::AudioParameterChoice>(state, slot, ParameterIDs::slope, static_cast<float>(band.slopeIndex));
        write<juce::AudioParameterChoice>(state, slot, ParameterIDs::stereo, static_cast<float>(StereoPlacement::stereo));
        write<juce::AudioParameterBool>(state, slot, ParameterIDs::dynamics, 0.0f);
        write<juce::AudioParameterBool>(state, slot, ParameterIDs::spectral, 0.0f);
        write<juce::AudioParameterBool>(state, slot, ParameterIDs::enabled, 1.0f);
        written.push_back(slot);
    }

    history.commitNow();
    return written;
}

} // namespace lindir
