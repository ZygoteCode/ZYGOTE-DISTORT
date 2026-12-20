#pragma once

namespace zygote::distort::dsp
{
/** Version of the DSP library (kept equal to the project version in CMakeLists.txt). */
const char* dspVersion() noexcept;
const char* architectureName() noexcept;

} // namespace zygote::distort::dsp
