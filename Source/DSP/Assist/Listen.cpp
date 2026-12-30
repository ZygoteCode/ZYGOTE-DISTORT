#include "DSP/Assist/Listen.h"

#include "DSP/Core/Denormals.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <initializer_list>
#include <thread>

namespace zygote::distort::dsp::assist
{
const char* goalName (Goal g) noexcept
{
    switch (g)
    {
        case Goal::Warmth:    return "Warmth";
        case Goal::Grit:      return "Grit";
        case Goal::Density:   return "Density";
        case Goal::Presence:  return "Presence";
        case Goal::Destroy:   return "Destroy";
        case Goal::Reference: return "Reference";
        case Goal::Count:     break;
    }
    return "";
}

namespace
{
    //==============================================================================================
    // Goals: the point aimed at (audible generated level, share above 2.5 kHz, share below 500 Hz,
    // added roughness, crest factor taken away) and how much each coordinate matters.
    struct GoalSpec
    {
        std::array<double, TasteModel::kDims> target, weight;
    };
    const GoalSpec& specOf (Goal g) noexcept
    {
        //                               amount    top     bottom   rough  density       weights
        static const GoalSpec specs[] = {
            { { -21.0, -14.0,  -4.0, 0.00, 1.0 }, { 1.0, 0.7, 0.6, 1.0, 0.4 } }, // Warmth
            { { -11.0,  -7.0,  -7.0, 0.04, 2.5 }, { 1.0, 0.5, 0.5, 0.4, 0.4 } }, // Grit
            { { -15.0, -10.0,  -6.0, 0.01, 4.0 }, { 0.7, 0.5, 0.4, 0.8, 1.2 } }, // Density
            { { -20.0,  -2.0, -22.0, 0.01, 0.3 }, { 1.0, 1.0, 0.6, 0.8, 0.4 } }, // Presence
            { {  -3.0,  -8.0,  -4.0, 0.12, 5.5 }, { 1.0, 0.3, 0.3, 0.4, 0.4 } }, // Destroy
            { { -14.0,  -8.0,  -7.0, 0.03, 2.5 }, { 0.0, 0.0, 0.0, 0.0, 0.0 } }, // Reference: compared directly
        };
        return specs[std::clamp ((int) g, 0, (int) Goal::Count - 1)];
    }
    /** One unit of each coordinate: a clearly audible step. */
    constexpr std::array<double, TasteModel::kDims> kUnit { 6.0, 5.0, 6.0, 0.06, 2.0 };
    /** Tilt of the harmonic EQ (dB) that moves "top" by about one unit (measured on voice, guitar). */
    constexpr double kTiltPerUnit = 6.5;

    //==============================================================================================
    // Recipes: starting points from every engine. The amount control is set on the user's signal.
    struct Value
    {
        const char* id;
        float number;
        const char* choice; // choice parameters by name, else nullptr
    };
    Value num (const char* id, float v) { return { id, v, nullptr }; }
    Value pick (const char* id, const char* name) { return { id, 0.0f, name }; }

    enum GoalBits : unsigned
    {
        W = 1u, G = 2u, D = 4u, P = 8u, X = 16u
    };
    struct Recipe
    {
        const char* name;
        const char* text;     // what it is, for the card
        const char* control;  // parameter that sets the amount
        float low, high, start;
        unsigned goals;
        ShapeType curve;      // memoryless main curve for the first guess (Count: none)
        std::vector<Value> values;
    };

    const std::vector<Recipe>& recipes()
    {
        const auto none = ShapeType::Count;
        static const std::vector<Recipe> list {
            // ---- Warmth
            { "Tube Warmth", "Saturator, Tube", "satDrive", -6, 36, 8, W | D, ShapeType::AsymSoft,
              { num ("satOn", 1), pick ("satType", "Tube"), num ("satBias", 0.15f), num ("satSoftness", 0.4f), num ("lowPreserve", 45), num ("hEqTilt", -2) } },
            { "Soft Tape", "Saturator, Tape", "satDrive", -6, 36, 8, W | D, ShapeType::Tanh,
              { num ("satOn", 1), pick ("satType", "Tape"), num ("satSoftness", 0.4f) } },
            { "Tape Machine", "Saturator, Tape Hysteresis", "satDrive", -6, 36, 8, W | D, none,
              { num ("satOn", 1), pick ("satType", "Tape Hysteresis"), num ("satSoftness", 0.35f) } },
            { "Console Glue", "Saturator, Console", "satDrive", -6, 40, 12, W | D, ShapeType::Arctan,
              { num ("satOn", 1), pick ("satType", "Console"), num ("satDensity", 0.15f) } },
            { "Iron Core", "Saturator, Transformer Hysteresis", "satDrive", -6, 40, 10, W, none,
              { num ("satOn", 1), pick ("satType", "Transformer Hysteresis"), num ("satSoftness", 0.3f) } },
            { "Transformer", "Saturator, Transformer", "satDrive", -6, 40, 12, W, none, { num ("satOn", 1), pick ("satType", "Transformer") } },
            { "Triode Stage", "Driver, Triode", "drvDrive", -12, 36, 6, W | G, none,
              { num ("drvOn", 1), pick ("drvMode", "Triode (WDF)"), num ("drvStages", 1), num ("drvStageGain", 0), num ("drvLoad", 0.2f) } },
            { "Power Tubes", "Driver, Power Amp with sag", "drvDrive", -12, 40, 6, W | D | G, none,
              { num ("drvOn", 1), pick ("drvMode", "Power Amp (Sag)"), num ("drvStageGain", 0), num ("drvSag", 0.35f), num ("drvFeedback", 0.4f), num ("drvLoad", 0.3f) } },
            { "Body Exciter", "Exciter, Body", "excAmount", 0.02f, 1, 0.4f, W, none,
              { num ("excOn", 1), pick ("excMode", "Body"), num ("excSaturation", 0.6f), num ("excSoftness", 0.7f) } },
            // ---- Grit
            { "Crunch", "Driver, Crunch", "drvDrive", -12, 40, 8, G | D, none,
              { num ("drvOn", 1), pick ("drvMode", "Crunch"), num ("drvStages", 2), num ("drvStageGain", 3), num ("drvLoad", 0.3f) } },
            { "Pushed Stages", "Driver, Push", "drvDrive", -12, 40, 8, G, none,
              { num ("drvOn", 1), pick ("drvMode", "Push"), num ("drvStages", 3), num ("drvStageGain", 3), num ("drvLoad", 0.25f) } },
            { "Op-Amp Drive", "Distortion, Op-Amp Clipper", "distDrive", -12, 40, 6, G, none,
              { num ("distOn", 1), pick ("distType", "Op-Amp Clipper (WDF)"), num ("distShape", 0.35f) } },
            { "Diode Clipper", "Distortion, Diode Clipper", "distDrive", -12, 44, 10, G, none,
              { num ("distOn", 1), pick ("distType", "Diode Clipper (WDF)"), num ("distShape", 0.6f), num ("distSymmetry", 0.3f) } },
            { "Transistor Edge", "Saturator, Transistor", "satDrive", -6, 40, 12, G | D, ShapeType::AsymKnee,
              { num ("satOn", 1), pick ("satType", "Transistor"), num ("satBias", 0.1f), num ("satDensity", 0.3f), num ("satSoftness", 0.3f) } },
            { "Diode Bite", "Saturator, Diode", "satDrive", -6, 40, 10, G, ShapeType::DiodeAsym,
              { num ("satOn", 1), pick ("satType", "Diode"), num ("satDensity", 0.4f) } },
            { "Cascade", "Distortion, Multi-Stage", "distDrive", -6, 44, 14, G | D, none,
              { num ("distOn", 1), pick ("distType", "Multi-Stage"), num ("distShape", 0.6f) } },
            { "Parallel Dirt", "Distortion, Soft Clip, blended", "distMix", 0.05f, 1, 0.4f, G | D, none,
              { num ("distOn", 1), pick ("distType", "Soft Clip"), num ("distDrive", 26), num ("distKnee", 0.4f), num ("distLowKeep", 120) } },
            // ---- Density
            { "Dense Soft Clip", "Distortion, Soft Clip", "distDrive", -6, 40, 12, D | G, ShapeType::KneeClip,
              { num ("distOn", 1), pick ("distType", "Soft Clip"), num ("distKnee", 0.85f) } },
            { "Dynamic Density", "Saturator, Dynamic", "satDrive", -6, 40, 12, D, ShapeType::Tanh,
              { num ("satOn", 1), pick ("satType", "Dynamic"), num ("satDensity", 0.35f) } },
            { "Stacked Stages", "Saturator, Multi-Stage", "satDrive", -6, 44, 14, D, none,
              { num ("satOn", 1), pick ("satType", "Multi-Stage"), num ("satDensity", 0.7f) } },
            { "Squeezed Driver", "Driver, Warm with compression", "drvDrive", -12, 40, 8, D | W, none,
              { num ("drvOn", 1), pick ("drvMode", "Warm"), num ("drvStages", 2), num ("drvStageGain", 2), num ("drvCompression", 0.6f), num ("drvSag", 0.25f), num ("drvLoad", 0.2f) } },
            { "Parallel Thickener", "Saturator, Parallel", "satDrive", -12, 36, 6, D | W, none,
              { num ("satOn", 1), pick ("satType", "Parallel"), num ("satSoftness", 0.4f), num ("lowPreserve", 60) } },
            // ---- Presence
            { "Presence Exciter", "Exciter, Presence", "excAmount", 0.02f, 1, 0.3f, P, none, { num ("excOn", 1), pick ("excMode", "Presence") } },
            { "Detail Exciter", "Exciter, Detail", "excAmount", 0.02f, 1, 0.35f, P, none, { num ("excOn", 1), pick ("excMode", "Detail") } },
            { "Clarity Exciter", "Exciter, Vocal Clarity", "excAmount", 0.02f, 1, 0.3f, P, none, { num ("excOn", 1), pick ("excMode", "Vocal Clarity") } },
            { "Air Exciter", "Exciter, Air", "excAmount", 0.02f, 1, 0.4f, P, none, { num ("excOn", 1), pick ("excMode", "Air") } },
            { "Upper Saturation", "Saturator, Soft, harmonics above 1.8 kHz", "satDrive", -6, 40, 14, P, none,
              { num ("satOn", 1), pick ("satType", "Soft"), num ("satTilt", 6), num ("hEqLowCut", 1800) } },
            { "Bright Tube", "Saturator, Tube with emphasis", "satDrive", -6, 40, 10, P | G, none,
              { num ("satOn", 1), pick ("satType", "Tube"), num ("satTilt", 8), num ("hEqLowCut", 900), num ("hEqTilt", 2) } },
            // ---- Destroy
            { "Fuzz", "Distortion, Transistor Fuzz", "distDrive", -12, 48, 18, X | G, none, { num ("distOn", 1), pick ("distType", "Transistor Fuzz") } },
            { "Foldback", "Distortion, Foldback", "distDrive", -6, 40, 12, X, none, { num ("distOn", 1), pick ("distType", "Foldback"), num ("distShape", 0.4f) } },
            { "Wavefolder", "Distortion, Wavefold", "distDrive", -6, 40, 10, X, none, { num ("distOn", 1), pick ("distType", "Wavefold"), num ("distShape", 0.4f) } },
            { "Hard Clip", "Distortion, Hard Clip", "distDrive", 0, 48, 20, X | G, ShapeType::HardClip, { num ("distOn", 1), pick ("distType", "Hard Clip") } },
            { "Extreme Driver", "Driver, Extreme, four stages", "drvDrive", -12, 48, 14, X, none,
              { num ("drvOn", 1), pick ("drvMode", "Extreme"), num ("drvStages", 4), num ("drvStageGain", 6) } },
            { "Rectifier", "Distortion, Rectifier", "distDrive", -12, 48, 12, X, none, { num ("distOn", 1), pick ("distType", "Rectifier"), num ("distShape", 0.5f) } },
            { "Crushed Bits", "Distortion, Bit Reduction", "distDrive", -24, 24, 0, X, none, { num ("distOn", 1), pick ("distType", "Bit Reduction"), num ("distBits", 4) } },
            { "Feedback Tone", "Distortion, Feedback", "distDrive", -6, 48, 18, X, none, { num ("distOn", 1), pick ("distType", "Feedback"), num ("distFeedback", 0.6f) } },
        };
        return list;
    }

    /** Parameters a proposal sets: engines, routing, bands, ZHIA drives, harmonic EQ. Everything
        else (input gain, EQs, cabinet, stereo mode, quality, Clean Chords, modulation) is the
        user's. */
    bool belongsToProposal (const ParamSpec& p)
    {
        if (p.group == "Distortion" || p.group == "Driver" || p.group == "Exciter" || p.group == "Saturator" || p.group == "Bands" || p.group == "Harmonic EQ"
            || p.group == "Routing")
            return true;
        for (const char* id : { "outputGain", "mix", "globalDrive", "autoGain", "driveComp", "dynamicsAmount", "transientMode", "harmonics", "lowPreserve",
                                "budgetOn", "adapt", "adaptTrim", "morphOn" })
            if (p.id == id)
                return true;
        return false;
    }

    /** The learned taste counts as much as it is certain. */
    double tasteScore (const TasteModel& taste, const TasteModel::Point& p) { return 2.0 * taste.liking (p) / (1.0 + taste.uncertainty (p)); }

    std::string describe (const Recipe& r, const Setting& s)
    {
        char text[160];
        const float v = s.get (r.control);
        const int k = findParam (r.control);
        const bool decibels = k >= 0 && paramTable()[(std::size_t) k].unit == "dB";
        if (decibels)
            std::snprintf (text, sizeof text, "%s, drive %+.1f dB", r.text, (double) v);
        else
            std::snprintf (text, sizeof text, "%s, %s %.0f %%", r.text, std::string (r.control) == "distMix" ? "mix" : "amount", 100.0 * (double) v);
        return text;
    }

    /** Where the learned taste moves the goal: amount and top, the two coordinates every recipe can be
        set to (its drive, the tilt of the harmonics). Best point of "agreement with the goal plus
        liking" on a grid; {0, 0} as long as nothing has been learned. */
    struct Wish
    {
        double amount = 0.0, top = 0.0;
    };
    Wish wishOf (const ListenJob& job)
    {
        Wish best;
        if (job.goal == Goal::Reference || job.around >= 0 || job.taste.answers().empty())
            return best;
        const auto& weight = specOf (job.goal).weight;
        double top = -1.0e300;
        for (int i = -8; i <= 8; ++i)
            for (int j = -6; j <= 6; ++j)
            {
                const double a = 0.25 * i, t = 0.25 * j;
                const TasteModel::Point p { a, t, 0.0, 0.0, 0.0 };
                const double value = tasteScore (job.taste, p) - weight[0] * a * a - weight[1] * t * t;
                if (value > top + 1.0e-9)
                {
                    top = value;
                    best = { a, t };
                }
            }
        return best;
    }

    /** Agreement of a measure with the goal: 0 at the goal's point, negative away from it. */
    double goalScore (const Measure& m, const ListenJob& job)
    {
        if (job.goal == Goal::Reference)
        {
            // Tonal balance (five neighbouring bands together, 80 Hz - 12 kHz) and crest factor. Single
            // bands or the roughness would compare the notes and the performance of two recordings:
            // a sung line and a spoken one differ more in those than any distortion makes them.
            auto smooth = [] (const Measure& x, int b) {
                double sum = 0.0;
                int n = 0;
                for (int k = std::max (0, b - 2); k <= std::min (BarkBands::kBands - 1, b + 2); ++k, ++n)
                    sum += x.spectrumDb[(std::size_t) k];
                return sum / std::max (1, n);
            };
            double sum = 0.0;
            int n = 0;
            for (int b = 0; b < BarkBands::kBands; ++b)
                if (const double f = BarkBands::centreHz (b); f > 80.0 && f < 12000.0)
                {
                    const double d = std::clamp (smooth (m, b) - smooth (job.reference, b), -12.0, 12.0);
                    sum += d * d;
                    ++n;
                }
            const double shape = std::sqrt (sum / std::max (1, n)) / 4.0, crest = std::clamp ((m.outCrestDb - job.reference.outCrestDb) / 2.0, -3.0, 3.0);
            return -(shape * shape + 0.7 * crest * crest);
        }
        const auto& spec = specOf (job.goal);
        const auto z = coordinates (m, job.goal);
        double score = 0.0;
        for (std::size_t k = 0; k < z.size(); ++k)
            score -= spec.weight[k] * std::min (z[k] * z[k], 9.0);
        return score;
    }
} // namespace

TasteModel::Point coordinates (const Measure& m, Goal goal) noexcept
{
    const auto& t = specOf (goal).target;
    const std::array<double, TasteModel::kDims> v { std::max (m.audibleDb, -60.0), m.highDb, m.lowDb, m.roughness, m.crestDb };
    TasteModel::Point p {};
    for (std::size_t k = 0; k < p.size(); ++k)
        p[k] = std::clamp ((v[k] - t[k]) / kUnit[k], -5.0, 5.0);
    return p;
}

int recipeCount() noexcept { return (int) recipes().size(); }
const char* recipeName (int r) noexcept { return r >= 0 && r < recipeCount() ? recipes()[(std::size_t) r].name : ""; }

void applyRecipe (int index, Setting& s)
{
    if (index < 0 || index >= recipeCount())
        return;
    const auto& table = paramTable();
    const auto defaults = defaultValues();
    if (s.values.size() != table.size())
        s.values = defaults;
    for (std::size_t k = 0; k < table.size(); ++k)
        if (belongsToProposal (table[k]))
            s.values[k] = defaults[k];
    s.set ("satOn", 0.0f); // the plug-in's default setting enables the saturator
    s.order = Setting {}.order;
    s.lanes = Setting {}.lanes;
    const auto& r = recipes()[(std::size_t) index];
    for (const auto& v : r.values)
        if (v.choice != nullptr)
            s.setChoice (v.id, v.choice);
        else
            s.set (v.id, v.number);
    s.set (r.control, r.start);
}

//==================================================================================================
void AmplitudeHistogram::build (const Excerpt& x, const Range& range, double inputGain)
{
    weight.fill (0.0);
    total = 0.0;
    for (int k = 0; k < 2 * kBins; ++k)
    {
        const double a = dbToAmplitude (-80.0 + 0.5 * ((double) (k % kBins) + 0.5));
        amplitude[(std::size_t) k] = k < kBins ? a : -a;
    }
    for (int c = 0; c < std::clamp (x.channels, 1, 2); ++c)
        for (int i = range.start; i < range.start + range.length; ++i)
        {
            const double v = inputGain * x.data[(std::size_t) c][(std::size_t) i], a = std::abs (v);
            total += 1.0;
            if (a < 1.0e-4)
                continue;
            const int bin = std::clamp ((int) (2.0 * (amplitudeToDb (a) + 80.0)), 0, kBins - 1);
            weight[(std::size_t) (v > 0.0 ? bin : kBins + bin)] += 1.0;
        }
}

double AmplitudeHistogram::generatedDb (ShapeType type, const ShapeParams& p, double drive, double bias) const
{
    const double f0 = shapeValue (type, bias, p), slope = shapeSlope (type, bias, p);
    double mean = 0.0;
    std::array<double, 2 * kBins> residual {};
    for (std::size_t k = 0; k < residual.size(); ++k)
        if (weight[k] > 0.0)
        {
            const double v = drive * amplitude[k];
            residual[k] = shapeValue (type, bias + v, p) - f0 - slope * v;
            mean += weight[k] * residual[k];
        }
    mean /= std::max (total, 1.0);
    double gen = 0.0, lin = 0.0;
    for (std::size_t k = 0; k < residual.size(); ++k)
    {
        gen += weight[k] * (residual[k] - mean) * (residual[k] - mean); // the engine removes DC
        const double v = slope * drive * amplitude[k];
        lin += weight[k] * v * v;
    }
    return 10.0 * std::log10 (std::max (gen, 1.0e-20) / std::max (lin, 1.0e-20));
}

//==================================================================================================
Measure referenceProfile (const Excerpt& x)
{
    // The recording through an empty engine: output = input, every figure of the output is its own.
    Probe probe;
    Setting s;
    s.values = defaultValues();
    s.set ("satOn", 0.0f);
    const auto r = loudestStretch (x, 10.0);
    return probe.run (s, x, r.start, r.length, true);
}

std::vector<Proposal> listen (const ListenJob& job, int threads, const std::function<void (float)>& progress, const std::atomic<bool>* cancel)
{
    auto stop = [cancel] { return cancel != nullptr && cancel->load (std::memory_order_relaxed); };
    auto tell = [&] (double p) {
        if (progress)
            progress ((float) p);
    };
    std::vector<Proposal> pool;
    if (job.excerpt.size() < (int) (0.5 * job.excerpt.sampleRate))
        return pool;
    const auto& spec = specOf (job.goal);
    const auto quick = loudestStretch (job.excerpt, 1.6);
    AmplitudeHistogram histogram;
    histogram.build (job.excerpt, quick, dbToAmplitude (job.current.get ("inputGain")));

    // Which recipes: those of the goal, every one for a reference; to refine, the chosen one at
    // several amounts and its relatives (the recipes that share a goal and an engine with it).
    struct Trial
    {
        int recipe;
        double amount; // audible level aimed at, dB
        std::vector<Value> extra;
        int group = -1; // reference: which of the four amounts
    };
    std::vector<Trial> trials;
    const Wish wish = wishOf (job);
    const double wanted = spec.target[0] + kUnit[0] * wish.amount;
    const unsigned bit = 1u << (unsigned) job.goal;
    for (int r = 0; r < recipeCount(); ++r)
    {
        const auto& recipe = recipes()[(std::size_t) r];
        if (job.around >= 0)
        {
            const double centre = wanted + kUnit[0] * job.aroundPoint[0];
            const auto& base = recipes()[(std::size_t) job.around];
            if (r == job.around)
            {
                for (double d : { -3.0, 0.0, 3.0 })
                    trials.push_back ({ r, centre + d, {} });
                trials.push_back ({ r, centre, { num ("hEqTilt", -4.0f) } });
                trials.push_back ({ r, centre, { num ("hEqTilt", 4.0f) } });
                trials.push_back ({ r, centre, { num ("lowPreserve", 150.0f) } });
            }
            else if ((recipe.goals & base.goals) != 0)
                trials.push_back ({ r, centre, {} });
        }
        else if (job.goal == Goal::Reference)
        {
            // How much a finished recording is distorted cannot be read from it: its crest factor and
            // its spectrum depend more on the voice or the instrument than on the distortion. So the
            // proposals are four amounts, light to heavy, each the closest one in tone and density.
            // Folding, rectifying and bit crushing belong to the Destroy goal.
            static constexpr double amounts[4] = { -26.0, -18.0, -11.0, -5.0 };
            if (recipe.goals != X)
                for (const int k : { r % 4, (r + 2) % 4 })
                    trials.push_back ({ r, amounts[k], {}, k });
        }
        else if ((recipe.goals & bit) != 0)
        {
            // The amount is what people differ about most: the recipes take turns around the
            // goal's own (as much, a little less, a little more).
            static constexpr double turns[3] = { 0.0, -3.5, 3.0 };
            trials.push_back ({ r, wanted + turns[trials.size() % 3], {} });
        }
    }

    // 1. Every trial at its amount: histogram first, then two or three renders of the loudest 1.6 s.
    std::vector<Proposal> tried (trials.size());
    std::atomic<std::size_t> next { 0 }, finished { 0 };
    auto tryOne = [&] (Probe& probe, std::size_t t) {
        const auto& trial = trials[t];
        const auto& recipe = recipes()[(std::size_t) trial.recipe];
        Proposal p;
        p.setting = job.current;
        applyRecipe (trial.recipe, p.setting);
        for (const auto& v : trial.extra)
            p.setting.set (v.id, v.number);
        if (wish.top != 0.0) // the learned taste, brighter or darker
            p.setting.set ("hEqTilt", p.setting.get ("hEqTilt") + (float) (kTiltPerUnit * wish.top));
        const bool linear = recipe.high <= 1.0f; // an amount or a mix, not decibels: searched in dB
        const double lo = linear ? amplitudeToDb (recipe.low) : recipe.low, hi = linear ? 0.0 : recipe.high;
        double start = linear ? amplitudeToDb (recipe.start) : recipe.start;
        if (recipe.curve != ShapeType::Count && ! histogram.empty())
        {
            // The audible level lies a little below the generated one (masking): 4 dB as a start.
            ShapeParams sp;
            sp.asym = 0.6;
            sp.knee = 0.5;
            start = solveLevel ([&] (double db) { return histogram.generatedDb (recipe.curve, sp, dbToAmplitude (db), 0.0); }, lo, hi, start, trial.amount + 4.0,
                                0.2, 14)
                        .value;
        }
        Measure best;
        auto level = [&] (double v) {
            p.setting.set (recipe.control, (float) (linear ? dbToAmplitude (v) : v));
            const auto m = probe.run (p.setting, job.excerpt, quick.start, quick.length, true, cancel);
            if (! m.ok)
                return std::nan ("");
            best = m;
            return std::max (m.audibleDb, -60.0);
        };
        // The audible level climbs steeply out of the masking threshold: steps of 9 dB at most.
        const auto sol = solveLevel (level, lo, hi, start, trial.amount, 1.0, 5, 9.0);
        if (stop() || ! sol.ok)
            return;
        if (sol.reached != std::max (best.audibleDb, -60.0))
            level (sol.value); // the best amount was not the last one measured
        p.setting.set (recipe.control, (float) (linear ? dbToAmplitude (sol.value) : sol.value));
        p.recipe = trial.recipe;
        p.name = recipe.name;
        p.detail = describe (recipe, p.setting);
        p.measure = best;
        p.point = coordinates (best, job.goal);
        p.score = goalScore (best, job) + tasteScore (job.taste, p.point);
        tried[t] = std::move (p);
    };
    auto work = [&] (Probe& probe, bool report) {
        for (std::size_t t = next.fetch_add (1); t < trials.size() && ! stop(); t = next.fetch_add (1))
        {
            tryOne (probe, t);
            finished.fetch_add (1);
            if (report)
                tell (0.75 * (double) finished.load() / (double) trials.size());
        }
    };
    Probe probe;
    {
        std::vector<std::thread> helpers;
        for (int k = 1; k < std::clamp (threads, 1, 4); ++k)
            helpers.emplace_back ([&work, &job] {
                const ScopedFlushDenormals ftz;
                if (job.enterThread)
                    job.enterThread();
                Probe own;
                work (own, false);
            });
        work (probe, true);
        for (auto& h : helpers)
            h.join();
    }
    if (stop())
        return {};
    // A recipe that stays far below the amount asked for has nothing to work with in this signal (an
    // air exciter on a dull recording): a card that changes nothing is no proposal.
    const auto faint = [&] (std::size_t t) { return tried[t].recipe >= 0 && tried[t].measure.audibleDb < trials[t].amount - 10.0; };
    std::size_t good = 0;
    for (std::size_t t = 0; t < tried.size(); ++t)
        good += tried[t].recipe >= 0 && ! faint (t) ? 1 : 0;
    std::vector<int> group, taken; // of the pool, of the chosen ones
    for (std::size_t t = 0; t < tried.size(); ++t) // in the order of the trials: the result does not depend on the threads
        if (tried[t].recipe >= 0 && ! (faint (t) && (int) good >= job.proposals))
        {
            pool.push_back (std::move (tried[t]));
            group.push_back (trials[t].group);
        }

    // 2. The best ones that differ: a recipe once, and distance in the coordinates.
    std::vector<Proposal> chosen;
    while ((int) chosen.size() < job.proposals && ! pool.empty())
    {
        double top = -1.0e300;
        std::size_t index = 0;
        for (std::size_t k = 0; k < pool.size(); ++k)
        {
            double penalty = 0.0;
            for (const auto& c : chosen)
            {
                double d2 = 0.0;
                for (std::size_t j = 0; j < c.point.size(); ++j)
                    d2 += (c.point[j] - pool[k].point[j]) * (c.point[j] - pool[k].point[j]);
                penalty += 1.2 * std::exp (-d2) + (c.recipe == pool[k].recipe ? (job.around >= 0 ? 0.3 : 100.0) : 0.0);
            }
            for (const int g : taken)
                penalty += g >= 0 && g == group[k] ? 100.0 : 0.0;
            if (pool[k].score - penalty > top)
            {
                top = pool[k].score - penalty;
                index = k;
            }
        }
        chosen.push_back (std::move (pool[index]));
        pool.erase (pool.begin() + (std::ptrdiff_t) index);
        taken.push_back (group[index]);
        group.erase (group.begin() + (std::ptrdiff_t) index);
    }

    if (job.goal == Goal::Reference && job.around < 0)
        std::stable_sort (chosen.begin(), chosen.end(), [] (const Proposal& a, const Proposal& b) { return a.measure.audibleDb < b.measure.audibleDb; });

    // 3. Loudness of the input over the whole excerpt; peaks kept below full scale.
    const auto whole = loudestStretch (job.excerpt, 8.0);
    for (std::size_t k = 0; k < chosen.size(); ++k)
    {
        tell (0.75 + 0.25 * (double) k / (double) chosen.size());
        auto& p = chosen[k];
        for (int pass = 0; pass < 2; ++pass)
        {
            const auto m = probe.run (p.setting, job.excerpt, whole.start, whole.length, pass == 1, cancel);
            if (stop() || ! m.ok)
                return {};
            const double error = m.inLufs + p.setting.get ("inputGain") - m.outLufs;
            if (pass == 1)
            {
                p.measure = m;
                p.point = coordinates (m, job.goal);
            }
            if (m.inLufs > -70.0 && m.outLufs > -70.0 && std::abs (error) > 0.05)
                p.setting.set ("outputGain", p.setting.get ("outputGain") + (float) error);
        }
    }
    tell (1.0);
    return chosen;
}

} // namespace zygote::distort::dsp::assist
