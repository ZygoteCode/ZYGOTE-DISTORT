#pragma once

#include <array>
#include <vector>

namespace zygote::distort::dsp::assist
{
/** What the user likes, learned from answers "this one is better" (docs/DSP_MATHEMATICS.md 13.4).

    A sound is a point of five perceptual coordinates relative to the goal that was asked for (0 =
    what the goal suggests by itself). The liking h is a Gaussian process with a squared-
    exponential part (a favourite region) and a linear one (a direction: "always a little
    darker"). An answer has the likelihood Phi((h(better) - h(worse) - margin) / (sqrt 2 sigma)),
    margin 0 for "better" and 1 for "much better"; the posterior of the differences is found with Laplace's approximation (Newton's method,
    closed-form steps). No training and nothing to download: a few dozen numbers, solved exactly. */
class TasteModel
{
public:
    static constexpr int kDims = 5;
    using Point = std::array<double, kDims>;
    struct Answer
    {
        Point better {}, worse {};
        double strength = 1.0; // 1 better, 2 much better
    };
    static constexpr int kMaxAnswers = 120; // the oldest are forgotten first

    void add (const Answer& a);
    void clear();
    void setAnswers (std::vector<Answer> a);
    [[nodiscard]] const std::vector<Answer>& answers() const noexcept { return list; }

    /** Expected liking of a point (0 without answers; about +-1 is a clear preference). */
    [[nodiscard]] double liking (const Point& p) const;
    /** Its standard deviation: how little is known about this kind of sound. */
    [[nodiscard]] double uncertainty (const Point& p) const;
    /** Share of the answers the model itself would give (0.5 = the answers contradict each other). */
    [[nodiscard]] double consistency() const;

private:
    void fit();
    static double kernel (const Point& a, const Point& b) noexcept;

    std::vector<Answer> list;
    std::vector<double> gradient;    // of the log likelihood at the mode: liking = sum c_i gradient_i
    std::vector<double> chol, root;  // Cholesky factor of B = I + W^(1/2) K W^(1/2), W^(1/2)
    std::vector<double> mode;        // posterior mode of the differences
};

} // namespace zygote::distort::dsp::assist
