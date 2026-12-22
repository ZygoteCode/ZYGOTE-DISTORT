// zdist_perf: CPU cost of the ZHIA engine for representative configurations and sample rates.
// Prints a Markdown table (% of one core in real time = CPU time of the processing thread / audio
// duration). Thread CPU time (not wall time) is used so that other processes running on the
// machine do not inflate the figures.
#include "DSP/Engine/ParamTable.h"
#include "DSP/Engine/ZhiaEngine.h"
#include "DSP/Nonlinear/HarmonicShaper.h"
#include "DSP/Oversampling/FirKernels.h"
#include "DSP/Oversampling/Oversampler.h"
#include <string>
#include <cstdlib>

#include <chrono>
#include <cstdio>
#if defined(_WIN32)
 #ifndef NOMINMAX
  #define NOMINMAX
 #endif
 #include <windows.h>
#endif
#include <functional>
#include <memory>
#include <random>
#include <vector>

using namespace zygote::distort::dsp;

namespace
{
double processCpuSeconds()
{
#if defined(_WIN32)
    FILETIME created, exited, kernel, user;
    GetProcessTimes (GetCurrentProcess(), &created, &exited, &kernel, &user);
    const auto toSeconds = [] (const FILETIME& f) {
        return (double) (((unsigned long long) f.dwHighDateTime << 32) | f.dwLowDateTime) * 1.0e-7;
    };
    return toSeconds (kernel) + toSeconds (user);
#else
    return std::chrono::duration<double> (std::chrono::steady_clock::now().time_since_epoch()).count();
#endif
}

double threadCpuSeconds()
{
#if defined(_WIN32)
    FILETIME created, exited, kernel, user;
    GetThreadTimes (GetCurrentThread(), &created, &exited, &kernel, &user);
    const auto toSeconds = [] (const FILETIME& f) {
        return (double) (((unsigned long long) f.dwHighDateTime << 32) | f.dwLowDateTime) * 1.0e-7;
    };
    return toSeconds (kernel) + toSeconds (user);
#else
    return std::chrono::duration<double> (std::chrono::steady_clock::now().time_since_epoch()).count();
#endif
}

struct Case
{
    const char* name;
    std::function<void (EngineParams&)> setup;
};

double lastTotal = 0.0; // CPU of every thread of the process (workers included), last measure()

double measure (const EngineParams& p, double fs, double seconds)
{
    auto e = std::make_unique<ZhiaEngine>();
    e->setParameters (p);
    e->prepare (fs, 512, 2);
    const int total = (int) (seconds * fs);
    std::vector<float> l (512), r (512);
    std::mt19937 rng (1);
    std::normal_distribution<float> d (0.0f, 0.2f);
    // Warm-up (structural fade, caches).
    for (int off = 0; off < (int) (0.2 * fs); off += 512)
    {
        for (int i = 0; i < 512; ++i) { l[(std::size_t) i] = d (rng); r[(std::size_t) i] = d (rng); }
        float* ptr[2] = { l.data(), r.data() };
        e->process (ptr, 2, 512);
    }
    // Pre-generate the input so that only process() is timed.
    std::vector<float> nl ((std::size_t) total + 512), nr ((std::size_t) total + 512);
    for (std::size_t i = 0; i < nl.size(); ++i) { nl[i] = d (rng); nr[i] = d (rng); }
    const double t0 = threadCpuSeconds(), p0 = processCpuSeconds();
    for (int off = 0; off < total; off += 512)
    {
        float* ptr[2] = { nl.data() + off, nr.data() + off };
        e->process (ptr, 2, 512);
    }
    // The processing thread never sleeps inside process() (it waits for the workers by spinning),
    // so its CPU time is the critical path; the process time adds the workers.
    const double busy = threadCpuSeconds() - t0;
    lastTotal = 100.0 * (processCpuSeconds() - p0) / seconds;
    return 100.0 * busy / seconds;
}
} // namespace

std::string environmentValue (const char* name)
{
#if defined(_MSC_VER)
    char* buf = nullptr;
    std::size_t len = 0;
    std::string v;
    if (_dupenv_s (&buf, &len, name) == 0 && buf != nullptr)
        v = buf;
    std::free (buf);
    return v;
#else
    const char* v = std::getenv (name);
    return v != nullptr ? v : "";
#endif
}

void micro()
{
    const int N = 4800000; // 100 s of audio at 48 kHz (mono)
    std::vector<double> x (512);
    std::mt19937 rng (3);
    std::normal_distribution<double> d (0.0, 0.2);
    for (auto& v : x) v = d (rng);
    auto report = [N] (const char* what, double secs) { std::printf ("%-46s %8.2f ns/sample\n", what, 1.0e9 * secs / N); };
    {
        Oversampler os; os.prepare (512); os.configure (1, OversamplingQuality::High);
        std::vector<double> y (512);
        const double t0 = threadCpuSeconds();
        for (int k = 0; k < N; k += 512) { double* u = os.upsample (x.data(), 512); os.downsample (u, y.data(), 512); }
        report ("oversampler 2x up+down (per base sample)", threadCpuSeconds() - t0);
    }
    {
        Oversampler os; os.prepare (512); os.configure (2, OversamplingQuality::High);
        std::vector<double> y (512);
        const double t0 = threadCpuSeconds();
        for (int k = 0; k < N; k += 512) { double* u = os.upsample (x.data(), 512); os.downsample (u, y.data(), 512); }
        report ("oversampler 4x up+down (per base sample)", threadCpuSeconds() - t0);
    }
    std::printf ("FIR kernels: %s\n", fir::kernels().name);
    for (auto q : { OversamplingQuality::High, OversamplingQuality::MinimumPhase, OversamplingQuality::Ultra })
        for (int st : { 1, 3 })
        {
            Oversampler os; os.prepare (512); os.configure (st, q);
            std::vector<double> y (512), y2 (512);
            const double t0 = threadCpuSeconds();
            for (int k = 0; k < N; k += 512)
            {
                double* a = nullptr; double* b = nullptr;
                os.upsample2 (x.data(), x.data(), 512, a, b);
                os.downsample2 (a, b, y.data(), y2.data(), 512);
            }
            const char* qn = q == OversamplingQuality::High ? "High" : (q == OversamplingQuality::MinimumPhase ? "MinPhase" : "Ultra");
            const std::string name = std::string ("dual ") + qn + " " + std::to_string (1 << st) + "x up+down (2 streams)";
            report (name.c_str(), threadCpuSeconds() - t0);
        }
    for (auto type : { ShapeType::Tanh, ShapeType::KneeClip, ShapeType::AsymSoft })
        for (bool adaa : { false, true })
            for (double bias : { 0.0, 0.2 })
            {
                HarmonicShaper sh; HarmonicShaper::Settings st; st.type = type; st.drive = 4.0; st.bias = bias; st.antialias = adaa;
                st.version = HarmonicShaper::nextVersion();
                double acc = 0.0;
                const double t0 = threadCpuSeconds();
                for (int k = 0; k < N; ++k) acc += sh.process (x[(std::size_t) (k & 511)], st);
                const std::string name = std::string ("shaper ") + shapeName (type) + (adaa ? " ADAA" : " plain") + (bias != 0.0 ? " b=0.2" : " b=0");
                report (name.c_str(), threadCpuSeconds() - t0);
                if (acc == 12345.0) std::printf ("x");
            }
    {
        double acc = 0.0; const double t0 = threadCpuSeconds();
        for (int k = 0; k < N; ++k) acc += std::tanh (x[(std::size_t) (k & 511)] * 3.0);
        report ("std::tanh", threadCpuSeconds() - t0);
        const double t1 = threadCpuSeconds();
        for (int k = 0; k < N; ++k) acc += logCosh (x[(std::size_t) (k & 511)] * 3.0);
        report ("logCosh", threadCpuSeconds() - t1);
        if (acc == 12345.0) std::printf ("x");
    }
}

int main (int argc, char** argv)
{
    if (argc > 1 && std::string (argv[1]) == "--micro")
    {
        micro();
        return 0;
    }
    const double seconds = argc > 1 ? std::atof (argv[1]) : 4.0;
    const std::vector<Case> cases {
        { "Engine only (no module)", [] (EngineParams& p) { p.saturator.common.enabled = false; } },
        { "Saturator (default, Auto OS)", [] (EngineParams&) {} },
        { "Distortion only (Soft Clip, Auto OS)", [] (EngineParams& p) { p.saturator.common.enabled = false; p.distortion.common.enabled = true; } },
        { "Driver only (Tube, 2 stages)", [] (EngineParams& p) { p.saturator.common.enabled = false; p.driver.common.enabled = true; p.driver.mode = DriverMode::Tube; } },
        { "Exciter only (Presence)", [] (EngineParams& p) { p.saturator.common.enabled = false; p.exciter.common.enabled = true; } },
        { "All four modules, 1 band", [] (EngineParams& p) {
              p.distortion.common.enabled = p.driver.common.enabled = p.exciter.common.enabled = true; } },
        { "All four modules, 4 bands", [] (EngineParams& p) {
              p.distortion.common.enabled = p.driver.common.enabled = p.exciter.common.enabled = true; p.bands = 4; } },
        { "All four modules, 8 bands", [] (EngineParams& p) {
              p.distortion.common.enabled = p.driver.common.enabled = p.exciter.common.enabled = true; p.bands = 8; } },
        { "Diode Clipper (WDF), Auto OS", [] (EngineParams& p) {
              p.saturator.common.enabled = false; p.distortion.common.enabled = true; p.distortion.common.driveDb = 18.0;
              p.distortion.type = DistortionType::DiodeClipper; } },
        { "Op-Amp Clipper (WDF), Auto OS", [] (EngineParams& p) {
              p.saturator.common.enabled = false; p.distortion.common.enabled = true; p.distortion.common.driveDb = 24.0;
              p.distortion.type = DistortionType::OpAmpClipper; } },
        { "Transistor Fuzz, Auto OS", [] (EngineParams& p) {
              p.saturator.common.enabled = false; p.distortion.common.enabled = true; p.distortion.common.driveDb = 14.5;
              p.distortion.type = DistortionType::TransistorFuzz; } },
        { "Power Amp (Sag), Auto OS", [] (EngineParams& p) {
              p.saturator.common.enabled = false; p.driver.common.enabled = true; p.driver.common.driveDb = 12.0;
              p.driver.mode = DriverMode::PowerAmp; } },
        { "Distortion at 32x", [] (EngineParams& p) {
              p.saturator.common.enabled = false; p.distortion.common.enabled = true; p.distortion.common.oversampling = 6; } },
        { "All modules + budget + conflict + EQs", [] (EngineParams& p) {
              p.distortion.common.enabled = p.driver.common.enabled = p.exciter.common.enabled = true;
              p.zhia.intelligence = IntelligenceMode::Adaptive; p.zhia.budgetEnabled = true; p.zhia.conflict = ConflictMode::Guard;
              p.preEq.enabled = p.postEq.enabled = true; p.preEq.bell1Db = 3.0; p.postEq.highShelfDb = -2.0; p.autoGain = true; } },
    };
    // ZD_THREADS=0: one thread (as v0.2); otherwise the band workers run and each cell shows the
    // critical path, then the CPU of all threads in brackets.
    const bool threads = environmentValue ("ZD_THREADS") != "0";
    std::printf ("| Configuration | 44.1 kHz | 48 kHz | 96 kHz | 192 kHz |\n|---|---|---|---|---|\n");
    const std::string only = environmentValue ("ZD_CASE"); // optional filter: run only matching cases
    for (const auto& c : cases)
        if (only.empty() || std::string (c.name).find (only) != std::string::npos)
    {
        auto p = paramsFromValues (defaultValues());
        c.setup (p);
        p.multithreading = threads;
        std::printf ("| %s |", c.name);
        for (double fs : { 44100.0, 48000.0, 96000.0, 192000.0 })
        {
            const double critical = measure (p, fs, seconds);
            if (threads && p.bands >= 2)
                std::printf (" %.2f %% (%.0f %%) |", critical, lastTotal);
            else
                std::printf (" %.2f %% |", critical);
        }
        std::printf ("\n");
        std::fflush (stdout);
    }
    return 0;
}
