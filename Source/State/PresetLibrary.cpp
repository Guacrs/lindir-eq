// Copyright (c) 2026 Guacrs
// SPDX-License-Identifier: GPL-3.0-or-later

#include "PresetLibrary.h"

namespace lindir
{

namespace
{
const juce::Identifier nameProperty { "name" };
const juce::Identifier versionProperty { "formatVersion" };
} // namespace

PresetLibrary::PresetLibrary(juce::File folder)
    : root(std::move(folder))
{
}

juce::File PresetLibrary::defaultFolder()
{
    return juce::File::getSpecialLocation(juce::File::userHomeDirectory)
        .getChildFile("Library")
        .getChildFile("Audio")
        .getChildFile("Presets")
        .getChildFile("Guacrs")
        .getChildFile("Lindir EQ");
}

juce::String PresetLibrary::fileNameFor(const juce::String& name)
{
    auto safe = juce::File::createLegalFileName(name.trim()).replaceCharacters("/\\:", "---").trim();

    while (safe.startsWithChar('.'))
        safe = safe.substring(1);

    return safe.substring(0, 120);
}

juce::File PresetLibrary::fileFor(const juce::String& name) const
{
    return root.getChildFile(fileNameFor(name) + extension);
}

juce::ValueTree PresetLibrary::read(const juce::File& file)
{
    const auto xml = juce::XmlDocument::parse(file);

    if (xml == nullptr || ! xml->hasTagName(rootType.toString()))
        return {};

    const auto tree = juce::ValueTree::fromXml(*xml);

    if (static_cast<int>(tree.getProperty(versionProperty, 0)) > formatVersion)
        return {};

    // The XML parser forgives a truncated file. A preset must hold a snapshot.
    if (! tree.getChildWithName(StateSnapshot::type).isValid())
        return {};

    return tree;
}

juce::StringArray PresetLibrary::names() const
{
    juce::StringArray result;

    for (const auto& entry : juce::RangedDirectoryIterator(root, false, "*" + extension, juce::File::findFiles))
    {
        const auto tree = read(entry.getFile());

        if (! tree.isValid())
            continue;

        auto name = tree.getProperty(nameProperty).toString().trim();
        result.addIfNotAlreadyThere(name.isNotEmpty() ? name : entry.getFile().getFileNameWithoutExtension());
    }

    result.sortNatural();
    return result;
}

bool PresetLibrary::save(const juce::String& name, const juce::ValueTree& snapshot)
{
    const auto trimmed = name.trim();

    if (fileNameFor(trimmed).isEmpty() || ! snapshot.hasType(StateSnapshot::type))
        return false;

    if (! root.createDirectory())
        return false;

    juce::ValueTree preset(rootType);
    preset.setProperty(versionProperty, formatVersion, nullptr);
    preset.setProperty(nameProperty, trimmed, nullptr);
    preset.appendChild(snapshot.createCopy(), nullptr);

    const auto xml = preset.createXml();
    return xml != nullptr && xml->writeTo(fileFor(trimmed));
}

juce::ValueTree PresetLibrary::load(const juce::String& name) const
{
    auto tree = read(fileFor(name));

    // A file renamed in the Finder still opens under the name inside it.
    if (! tree.isValid())
    {
        for (const auto& entry : juce::RangedDirectoryIterator(root, false, "*" + extension, juce::File::findFiles))
        {
            const auto candidate = read(entry.getFile());

            if (candidate.isValid() && candidate.getProperty(nameProperty).toString().trim() == name.trim())
            {
                tree = candidate;
                break;
            }
        }
    }

    return tree.isValid() ? tree.getChildWithName(StateSnapshot::type) : juce::ValueTree();
}

bool PresetLibrary::remove(const juce::String& name)
{
    const auto file = fileFor(name);
    return file.existsAsFile() && file.deleteFile();
}

bool PresetLibrary::exists(const juce::String& name) const
{
    return fileNameFor(name).isNotEmpty() && fileFor(name).existsAsFile();
}

} // namespace lindir
