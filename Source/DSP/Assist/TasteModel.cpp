#include "DSP/Assist/TasteModel.h"

#include <algorithm>
#include <cmath>
#include <numbers>

namespace zygote::distort::dsp::assist
{
namespace
{
    constexpr double kScale = 1.6;     // length scale of the favourite region, in coordinates
    constexpr double kLinear = 0.35;   // strength of the direction
    constexpr double kNoise = 0.7;     // sigma of an answer
    constexpr double kMargin = 1.0;    // "much better": at least about this far apart

    double logCdf (double z) noexcept
    {
        if (z > -6.0)
            return std::log (0.5 * std::erfc (-z / std::numbers::sqrt2));
        return -0.5 * z * z - std::log (-z) - 0.918938533204672742; // asymptotic: phi(z) / -z
    }
    double pdf (double z) noexcept { return std::exp (-0.5 * z * z) * 0.398942280401432678; }
} // namespace

double TasteModel::kernel (const Point& a, const Point& b) noexcept
{
    double d2 = 0.0, dot = 0.0;
    for (std::size_t k = 0; k < (std::size_t) kDims; ++k)
    {
        d2 += (a[k] - b[k]) * (a[k] - b[k]);
        dot += a[k] * b[k];
    }
    return std::exp (-0.5 * d2 / (kScale * kScale)) + kLinear * kLinear * dot;
}

void TasteModel::add (const Answer& a)
{
    list.push_back (a);
    if ((int) list.size() > kMaxAnswers)
        list.erase (list.begin());
    fit();
}

void TasteModel::clear()
{
    list.clear();
    fit();
}

void TasteModel::setAnswers (std::vector<Answer> a)
{
    list = std::move (a);
    if ((int) list.size() > kMaxAnswers)
        list.erase (list.begin(), list.end() - kMaxAnswers);
    fit();
}

void TasteModel::fit()
{
    // Gaussian process on the differences d_i = h(better_i) - h(worse_i), whose covariance is
    //   K_ij = k(b_i, b_j) - k(b_i, w_j) - k(w_i, b_j) + k(w_i, w_j);
    // every answer looks at one difference only, so W is diagonal (Rasmussen and Williams, 3.1).
    const auto n = list.size();
    gradient.assign (n, 0.0);
    root.assign (n, 0.0);
    mode.assign (n, 0.0);
    chol.assign (n * n, 0.0);
    if (n == 0)
        return;
    std::vector<double> K (n * n);
    for (std::size_t i = 0; i < n; ++i)
        for (std::size_t j = 0; j < n; ++j)
            K[i * n + j] = kernel (list[i].better, list[j].better) - kernel (list[i].better, list[j].worse) - kernel (list[i].worse, list[j].better)
                           + kernel (list[i].worse, list[j].worse);
    std::vector<double> b (n), a (n), t (n);
    for (int iteration = 0; iteration < 40; ++iteration)
    {
        for (std::size_t i = 0; i < n; ++i)
        {
            const double s = 1.0 / (std::numbers::sqrt2 * kNoise), z = s * (mode[i] - kMargin * (std::clamp (list[i].strength, 1.0, 3.0) - 1.0));
            const double r = std::exp (std::log (std::max (pdf (z), 1.0e-300)) - logCdf (z));
            gradient[i] = s * r;
            root[i] = std::sqrt (std::max (1.0e-10, s * s * r * (r + z)));
        }
        for (std::size_t i = 0; i < n; ++i)
            for (std::size_t j = 0; j <= i; ++j)
            {
                double v = root[i] * K[i * n + j] * root[j] + (i == j ? 1.0 : 0.0);
                for (std::size_t k = 0; k < j; ++k)
                    v -= chol[i * n + k] * chol[j * n + k];
                chol[i * n + j] = i == j ? std::sqrt (std::max (v, 1.0e-12)) : v / chol[j * n + j];
            }
        // a = b - W^(1/2) B^-1 W^(1/2) K b,  b = W d + gradient;  new mode = K a.
        for (std::size_t i = 0; i < n; ++i)
            b[i] = root[i] * root[i] * mode[i] + gradient[i];
        for (std::size_t i = 0; i < n; ++i)
        {
            double v = 0.0;
            for (std::size_t j = 0; j < n; ++j)
                v += K[i * n + j] * b[j];
            t[i] = root[i] * v;
        }
        for (std::size_t i = 0; i < n; ++i)
        {
            for (std::size_t k = 0; k < i; ++k)
                t[i] -= chol[i * n + k] * t[k];
            t[i] /= chol[i * n + i];
        }
        for (std::size_t i = n; i-- > 0;)
        {
            for (std::size_t k = i + 1; k < n; ++k)
                t[i] -= chol[k * n + i] * t[k];
            t[i] /= chol[i * n + i];
        }
        double change = 0.0;
        for (std::size_t i = 0; i < n; ++i)
            a[i] = b[i] - root[i] * t[i];
        for (std::size_t i = 0; i < n; ++i)
        {
            double v = 0.0;
            for (std::size_t j = 0; j < n; ++j)
                v += K[i * n + j] * a[j];
            change = std::max (change, std::abs (v - mode[i]));
            mode[i] = v;
        }
        if (change < 1.0e-9)
            break;
    }
}

double TasteModel::liking (const Point& p) const
{
    double h = 0.0;
    for (std::size_t i = 0; i < list.size(); ++i)
        h += (kernel (p, list[i].better) - kernel (p, list[i].worse)) * gradient[i];
    return h;
}

double TasteModel::uncertainty (const Point& p) const
{
    const auto n = list.size();
    std::vector<double> v (n);
    double var = kernel (p, p);
    for (std::size_t i = 0; i < n; ++i)
    {
        v[i] = root[i] * (kernel (p, list[i].better) - kernel (p, list[i].worse));
        for (std::size_t k = 0; k < i; ++k)
            v[i] -= chol[i * n + k] * v[k];
        v[i] /= chol[i * n + i];
        var -= v[i] * v[i];
    }
    return std::sqrt (std::max (0.0, var));
}

double TasteModel::consistency() const
{
    if (list.empty())
        return 1.0;
    int agree = 0;
    for (double d : mode)
        agree += d > 0.0 ? 1 : 0;
    return (double) agree / (double) list.size();
}

} // namespace zygote::distort::dsp::assist
