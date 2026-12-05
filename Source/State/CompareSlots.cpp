// Copyright (c) 2026 Guacrs
// SPDX-License-Identifier: GPL-3.0-or-later

#include "CompareSlots.h"

namespace lindir
{

CompareSlots::CompareSlots(juce::AudioProcessorValueTreeState& stateIn, ParameterHistory& historyIn)
    : state(stateIn),
      history(historyIn)
{
}

juce::ValueTree CompareSlots::compareTree() const
{
    return state.state.getChildWithName(treeType);
}

CompareSlots::Slot CompareSlots::active() const
{
    const auto tree = compareTree();
    return tree.isValid() && static_cast<int>(tree.getProperty(activeProperty, 0)) == 1 ? b : a;
}

juce::ValueTree CompareSlots::storedSnapshot() const
{
    const auto tree = compareTree();
    return tree.isValid() ? tree.getChildWithName(StateSnapshot::type) : juce::ValueTree();
}

void CompareSlots::store(const juce::ValueTree& snapshot)
{
    auto tree = compareTree();

    if (! tree.isValid())
    {
        tree = juce::ValueTree(treeType);
        tree.setProperty(activeProperty, 0, nullptr);
        state.state.appendChild(tree, nullptr);
    }

    tree.removeAllChildren(nullptr);
    tree.appendChild(snapshot, nullptr);
}

void CompareSlots::switchTo(Slot slot)
{
    if (slot == active())
        return;

    auto target = storedSnapshot();
    const auto live = StateSnapshot::capture(state);

    if (! target.isValid())
        target = live.createCopy();

    store(live);
    StateSnapshot::apply(state, target);
    compareTree().setProperty(activeProperty, static_cast<int>(slot), nullptr);
    history.requestReset();
}

void CompareSlots::copyActiveToOther()
{
    store(StateSnapshot::capture(state));
}

void CompareSlots::copyOtherToActive()
{
    const auto target = storedSnapshot();

    if (! target.isValid())
        return;

    history.commitNow();
    StateSnapshot::apply(state, target.createCopy());
    history.commitNow();
}

bool CompareSlots::slotsDiffer() const
{
    const auto stored = storedSnapshot();
    return stored.isValid() && ! StateSnapshot::matches(state, stored);
}

} // namespace lindir
