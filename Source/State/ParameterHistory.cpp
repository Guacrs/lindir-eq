// Copyright (c) 2026 Guacrs
// SPDX-License-Identifier: GPL-3.0-or-later

#include "ParameterHistory.h"

#include "ParameterIDs.h"

#include <cmath>

namespace lindir
{

namespace
{
constexpr float sameValue = 1.0e-6f;
}

ParameterHistory::ParameterHistory(juce::AudioProcessorValueTreeState& state)
{
    for (auto* base : state.processor.getParameters())
    {
        auto* parameter = dynamic_cast<juce::RangedAudioParameter*>(base);

        if (parameter == nullptr || ! isUndoable(parameter->getParameterID()))
            continue;

        parameter->addListener(this);
        parameters.push_back(parameter);
        baseline.push_back(parameter->getValue());
    }
}

ParameterHistory::~ParameterHistory()
{
    for (auto* parameter : parameters)
        parameter->removeListener(this);
}

bool ParameterHistory::isUndoable(const juce::String& parameterID)
{
    static const char* const excluded[] = {
        ParameterIDs::bypass,
        ParameterIDs::analyzer,
        ParameterIDs::sidechainTrace,
        ParameterIDs::displayRange,
        ParameterIDs::noteSnap,
        ParameterIDs::uiScale,
        ParameterIDs::fullScreen,
        ParameterIDs::activeFrequency,
        ParameterIDs::activeGain,
        ParameterIDs::activeQ
    };

    for (const char* id : excluded)
        if (parameterID == id)
            return false;

    return true;
}

void ParameterHistory::parameterValueChanged(int, float)
{
    dirty.store(true, std::memory_order_release);
}

void ParameterHistory::parameterGestureChanged(int, bool gestureIsStarting)
{
    if (gestureIsStarting)
    {
        openGestures.fetch_add(1, std::memory_order_acq_rel);
        gestureSeen.store(true, std::memory_order_release);
        return;
    }

    // A host can end a gesture it never started. Never go below zero.
    int open = openGestures.load(std::memory_order_acquire);

    while (open > 0 && ! openGestures.compare_exchange_weak(open, open - 1, std::memory_order_acq_rel))
    {
    }
}

void ParameterHistory::takeFlags(double nowMs, bool hostPlaying)
{
    if (resetRequested.exchange(false, std::memory_order_acq_rel))
    {
        dirty.store(false, std::memory_order_release);
        gestureSeen.store(false, std::memory_order_release);
        undoSteps.clear();
        redoSteps.clear();
        rebase();
        return;
    }

    const bool gesture = gestureSeen.exchange(false, std::memory_order_acq_rel)
                      || openGestures.load(std::memory_order_acquire) > 0;

    if (! dirty.exchange(false, std::memory_order_acq_rel))
        return;

    pending = true;
    lastChangeMs = nowMs;

    if (gesture || ! hostPlaying || nowMs - lastUserMs <= userWindowMs)
        pendingUser = true;
}

void ParameterHistory::poll(double nowMs, bool hostPlaying)
{
    takeFlags(nowMs, hostPlaying);

    if (! pending)
        return;

    // A gesture holds the step open. One left open far too long (a host that
    // never sends the end) stops holding it.
    if (openGestures.load(std::memory_order_acquire) > 0 && nowMs - lastChangeMs < staleGestureMs)
        return;

    if (nowMs - lastChangeMs < settleMs)
        return;

    commit(pendingUser);
}

void ParameterHistory::commit(bool record)
{
    pending = false;
    pendingUser = false;

    Step step;

    for (size_t slot = 0; slot < parameters.size(); ++slot)
    {
        const float now = parameters[slot]->getValue();

        if (std::abs(now - baseline[slot]) <= sameValue)
            continue;

        step.push_back({ static_cast<int>(slot), baseline[slot], now });
        baseline[slot] = now;
    }

    if (! record || step.empty())
        return;

    undoSteps.push_back(std::move(step));
    redoSteps.clear();

    if (static_cast<int>(undoSteps.size()) > maxSteps)
        undoSteps.erase(undoSteps.begin());
}

void ParameterHistory::rebase()
{
    pending = false;
    pendingUser = false;

    for (size_t slot = 0; slot < parameters.size(); ++slot)
        baseline[slot] = parameters[slot]->getValue();
}

void ParameterHistory::absorbPending()
{
    takeFlags(0.0, true);
    rebase();
}

void ParameterHistory::commitNow()
{
    takeFlags(0.0, false);
    commit(true);
}

void ParameterHistory::apply(const Step& step, bool forward)
{
    for (const auto& change : step)
    {
        auto* parameter = parameters[static_cast<size_t>(change.slot)];
        const float value = forward ? change.after : change.before;
        parameter->beginChangeGesture();
        parameter->setValueNotifyingHost(value);
        parameter->endChangeGesture();
        // Choice and bool parameters snap to their steps. Keep what the
        // parameter really holds so the next diff starts from the truth.
        baseline[static_cast<size_t>(change.slot)] = parameter->getValue();
    }

    // The callbacks above raised the flags. The baseline already matches.
    dirty.store(false, std::memory_order_release);
    gestureSeen.store(false, std::memory_order_release);
}

bool ParameterHistory::undo(double nowMs)
{
    takeFlags(nowMs, false);

    if (pending)
        commit(true);

    if (undoSteps.empty())
        return false;

    Step step = std::move(undoSteps.back());
    undoSteps.pop_back();
    apply(step, false);
    redoSteps.push_back(std::move(step));
    return true;
}

bool ParameterHistory::redo(double nowMs)
{
    takeFlags(nowMs, false);

    if (pending)
    {
        // A new edit since the last undo starts a new branch.
        commit(true);
    }

    if (redoSteps.empty())
        return false;

    Step step = std::move(redoSteps.back());
    redoSteps.pop_back();
    apply(step, true);
    undoSteps.push_back(std::move(step));
    return true;
}

} // namespace lindir
