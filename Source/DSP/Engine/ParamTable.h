#pragma once

#include "DSP/Engine/EngineParams.h"

#include <string>
#include <vector>

namespace zygote::distort::dsp
{
enum class ParamKind
{
    Float,
    Int,
    Bool,
    Choice
};

/** One automatable parameter: the single source of truth used by the plugin's parameter layout,
    by the mapping to EngineParams (plugin and offline renderer), by presets (stable IDs, natural
    units, choices by name) and by the generated parameter reference. */
struct ParamSpec
{
    std::string id;              // stable, never renamed
    std::string name;            // shown to the user
    std::string group;           // UI / documentation group
    ParamKind kind = ParamKind::Float;
    float min = 0.0f, max = 1.0f, def = 0.0f;
    float centre = 0.0f;         // skew centre for Float (0 = linear)
    std::string unit;            // "dB", "Hz", "%", "ms", "x", ""
    std::vector<std::string> choices;
    int index = 0;               // band or slot index for indexed setters
    void (*apply) (EngineParams&, int index, float value) = nullptr;
};

/** All parameters, in a fixed order (built once, on first use). */
const std::vector<ParamSpec>& paramTable();

/** Index of a parameter ID in paramTable(), or -1. */
int findParam (const std::string& id);

/** Builds engine parameters from one value per table entry (natural units). */
EngineParams paramsFromValues (const std::vector<float>& values);
/** The same into an existing object, without allocating (audio thread). Fields outside the table
    (routing order and lanes) are left as they are. */
void paramsFromValues (const float* values, std::size_t count, EngineParams& out) noexcept;

/** Applies one value (natural units) by ID; returns false for an unknown ID. */
bool applyParamById (EngineParams& p, const std::string& id, float value);

/** Default value of every parameter, in table order. */
std::vector<float> defaultValues();

/** Routing order / lanes encoding used in the plugin state and presets: "1,0,3,2" etc. */
std::string encodeOrder (const std::array<ModuleId, kNumModules>& order);
bool decodeOrder (const std::string& text, std::array<ModuleId, kNumModules>& order);
std::string encodeLanes (const std::array<int, kNumModules>& lanes);
bool decodeLanes (const std::string& text, std::array<int, kNumModules>& lanes);

} // namespace zygote::distort::dsp
