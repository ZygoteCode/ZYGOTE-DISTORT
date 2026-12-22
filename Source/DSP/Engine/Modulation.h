#pragma once

#include "DSP/Engine/ParamTable.h"

#include <array>
#include <string>
#include <vector>

namespace zygote::distort::dsp
{
/** Modulation sources of the matrix (docs/DSP_MATHEMATICS.md 8). Bipolar: LFOs, sequencer, note;
    unipolar: envelope, velocity, gate. */
enum class ModSource : int
{
    None = 0, Lfo1, Lfo2, Envelope, Sequencer, Velocity, Gate, Note, Count
};
const char* modSourceName (ModSource) noexcept;

/** Tempo divisions for the synchronised LFOs and the sequencer step (D dotted, T triplet). */
inline constexpr int kSyncDivisions = 16;
const char* syncDivisionName (int division) noexcept;
/** Length of one cycle (or step) in quarter notes. */
double syncDivisionBeats (int division) noexcept;

/** Destinations of the matrix: the continuous parameters that change no structure (no crossover
    frequency, no wow/flutter switch, no loop delay, no modulation setting). The list is frozen in
    this order (presets and sessions store the ID): new destinations are only ever appended. */
const std::vector<std::string>& modDestinationIds();
/** paramTable() index of each destination (same order as modDestinationIds()). */
const std::vector<int>& modDestinationTableIndex();

/** Normalised position of a natural value with the parameter's skew (as the plugin's knobs). */
double toNormalised (const ParamSpec& p, double value) noexcept;
double fromNormalised (const ParamSpec& p, double normalised) noexcept;

/** Parameters the A/B/C morph leaves alone (session controls, the morph itself, modulation). */
bool isMorphExcluded (const ParamSpec& p) noexcept;

} // namespace zygote::distort::dsp
