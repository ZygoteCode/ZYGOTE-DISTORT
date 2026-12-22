#include "DSP/Engine/EngineParams.h"

namespace zygote::distort::dsp
{
const char* moduleName (ModuleId m) noexcept
{
    switch (m)
    {
        case ModuleId::Distortion: return "Distortion";
        case ModuleId::Driver:     return "Driver";
        case ModuleId::Exciter:    return "Exciter";
        case ModuleId::Saturator:  return "Saturator";
        case ModuleId::Count:      break;
    }
    return "Distortion";
}

const char* distortionTypeName (DistortionType t) noexcept
{
    static constexpr const char* names[] = { "Soft Clip", "Hard Clip", "Symmetric Clip", "Asymmetric Clip", "Tube-Inspired",
                                             "Diode-Inspired", "Transistor-Inspired", "Foldback", "Wavefold", "Rectifier",
                                             "Full-Wave Rectification", "Half-Wave Rectification", "Polynomial", "Chebyshev",
                                             "Sine Shaper", "Quantization", "Bit Reduction", "Sample Rate Reduction",
                                             "Ring Modulation", "Frequency Modulation", "Feedback", "Multi-Stage", "Dynamic",
                                             "Spectral", "FFT Spectral", "Diode Clipper (WDF)", "Op-Amp Clipper (WDF)",
                                             "Transistor Fuzz" };
    const int i = (int) t;
    return (i >= 0 && i < (int) DistortionType::Count) ? names[i] : names[0];
}

const char* driverModeName (DriverMode m) noexcept
{
    static constexpr const char* names[] = { "Clean", "Warm", "Tube", "Solid State", "Transformer", "Push", "Crunch", "Heavy", "Extreme",
                                             "Triode (WDF)", "Power Amp (Sag)" };
    const int i = (int) m;
    return (i >= 0 && i < (int) DriverMode::Count) ? names[i] : names[0];
}

const char* exciterModeName (ExciterMode m) noexcept
{
    static constexpr const char* names[] = { "Air", "Presence", "Body", "Detail", "Vocal Clarity", "Transient", "Low-End Harmonics", "Mastering" };
    const int i = (int) m;
    return (i >= 0 && i < (int) ExciterMode::Count) ? names[i] : names[0];
}

const char* saturatorTypeName (SaturatorType t) noexcept
{
    static constexpr const char* names[] = { "Tube", "Tape", "Transformer", "Console", "Diode", "Transistor", "Soft",
                                             "Asymmetric", "Dynamic", "Frequency-Dependent", "Multi-Stage", "Harmonic", "Parallel",
                                             "Tape Hysteresis", "Transformer Hysteresis" };
    const int i = (int) t;
    return (i >= 0 && i < (int) SaturatorType::Count) ? names[i] : names[0];
}

} // namespace zygote::distort::dsp
