#include "DSP/Nonlinear/Shapers.h"

namespace zygote::distort::dsp
{
const char* shapeName (ShapeType type) noexcept
{
    switch (type)
    {
        case ShapeType::Tanh:          return "Tanh";
        case ShapeType::Rational:      return "Rational";
        case ShapeType::Arctan:        return "Arctan";
        case ShapeType::Cubic:         return "Cubic";
        case ShapeType::KneeClip:      return "Knee Clip";
        case ShapeType::HardClip:      return "Hard Clip";
        case ShapeType::ExpSoft:       return "Exponential";
        case ShapeType::DiodeAsym:     return "Diode Asymmetric";
        case ShapeType::AsymSoft:      return "Asymmetric Soft";
        case ShapeType::AsymKnee:      return "Asymmetric Knee";
        case ShapeType::SineFold:      return "Sine Fold";
        case ShapeType::TriangleFold:  return "Triangle Fold";
        case ShapeType::SineShaper:    return "Sine Shaper";
        case ShapeType::FullRectifier: return "Full Rectifier";
        case ShapeType::HalfRectifier: return "Half Rectifier";
        case ShapeType::Chebyshev:     return "Chebyshev";
        case ShapeType::Count:         break;
    }
    return "Tanh";
}

} // namespace zygote::distort::dsp
