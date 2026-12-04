// Copyright (c) 2026 Guacrs
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

namespace lindir
{

// Stable APVTS ids. Bump the ParameterID version hint when a parameter's
// meaning changes so saved sessions can be migrated in PluginState.
namespace ParameterIDs
{
inline constexpr const char* outputGain = "outputGain";
inline constexpr const char* bypass = "bypass";
} // namespace ParameterIDs

inline constexpr int stateSchemaVersion = 1;

} // namespace lindir
