// zdist_assist: ADAPT and LISTEN on a WAV file, without the plug-in (measurement scripts, tests of
// the search, documentation figures).
//
//   zdist_assist adapt   --in x.wav --target -18 [--setfile s.txt] [--order 1,0,3,2] [--lanes 0,0,1,1]
//   zdist_assist listen  --in x.wav --goal warmth|grit|density|presence|destroy [--reference r.wav] [--out folder]
//   zdist_assist recipes --in x.wav --goal ...      every recipe of the goal at its first guess
//   zdist_assist measure --in x.wav [--setfile s.txt]
//
// Set files hold one id=value per line (choices by name or index), as for zdist_render.
#include "DSP/Assist/Listen.h"
#include "DSP/Core/Denormals.h"
#include "RenderTool/WavFile.h"

#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <string>

using namespace zygote::distort;
namespace as = dsp::assist;

namespace
{
bool load (const std::string& path, as::Excerpt& x)
{
    tools::AudioData a;
    std::string error;
    if (! tools::readWav (path, a, error))
    {
        std::fprintf (stderr, "%s\n", error.c_str());
        return false;
    }
    x.sampleRate = a.sampleRate;
    x.channels = std::min (2, a.numChannels());
    for (int c = 0; c < x.channels; ++c)
        x.data[(std::size_t) c] = a.channels[(std::size_t) c];
    return true;
}

bool readSetFile (const std::string& path, as::Setting& s)
{
    std::ifstream f (path);
    std::string line;
    if (! f)
        return false;
    while (std::getline (f, line))
    {
        while (! line.empty() && (line.back() == '\r' || line.back() == ' '))
            line.pop_back();
        const auto eq = line.find ('=');
        if (line.empty() || line[0] == '#' || eq == std::string::npos)
            continue;
        const std::string id = line.substr (0, eq), value = line.substr (eq + 1);
        char* end = nullptr;
        const double v = std::strtod (value.c_str(), &end);
        if (end != value.c_str() && *end == '\0')
            s.set (id.c_str(), (float) v);
        else
            s.setChoice (id.c_str(), value.c_str());
    }
    return true;
}

void print (const char* name, const as::Measure& m, const as::Proposal* p = nullptr)
{
    std::printf ("%-20s gen %6.1f  audible %6.1f  top %5.1f  bottom %5.1f  rough %5.2f  crest %4.1f  out %5.1f LUFS (in %5.1f)  peak %5.1f", name, m.generatedDb,
                 m.audibleDb, m.highDb, m.lowDb, m.roughness, m.crestDb, m.outLufs, m.inLufs, m.outPeakDb);
    if (p != nullptr)
        std::printf ("  score %6.2f  %s", p->score, p->detail.c_str());
    std::printf ("\n");
}
} // namespace

int main (int argc, char** argv)
{
    if (argc < 2)
    {
        std::fprintf (stderr, "usage: zdist_assist adapt|listen|recipes|measure --in x.wav [...]\n");
        return 2;
    }
    const std::string mode = argv[1];
    std::string in, reference, goalText = "warmth", out;
    double target = -18.0;
    int threads = 2;
    as::Setting setting;
    setting.values = dsp::defaultValues();
    for (int i = 2; i < argc; ++i)
    {
        const std::string a = argv[i];
        auto next = [&] { return i + 1 < argc ? std::string (argv[++i]) : std::string(); };
        if (a == "--in") in = next();
        else if (a == "--out") out = next();
        else if (a == "--reference") reference = next();
        else if (a == "--goal") goalText = next();
        else if (a == "--threads") threads = std::atoi (next().c_str());
        else if (a == "--target") target = std::atof (next().c_str());
        else if (a == "--setfile") { if (! readSetFile (next(), setting)) return 2; }
        else if (a == "--order") { if (! dsp::decodeOrder (next(), setting.order)) return 2; }
        else if (a == "--lanes") { if (! dsp::decodeLanes (next(), setting.lanes)) return 2; }
        else return 2;
    }
    dsp::ScopedFlushDenormals ftz;
    as::ListenJob job;
    if (! load (in, job.excerpt))
        return 1;
    as::Probe probe;
    const auto t0 = std::chrono::steady_clock::now();
    if (mode == "adapt")
    {
        const auto r = as::solveAdapt (probe, setting, job.excerpt, target);
        std::printf ("{ \"ok\": %s, \"adaptDb\": %.2f, \"trimDb\": %.2f, \"generatedDb\": %.2f, \"renders\": %d }\n", r.ok ? "true" : "false", r.adaptDb, r.trimDb,
                     r.generatedDb, r.renders);
        return r.ok ? 0 : 1;
    }
    if (mode == "measure")
    {
        print ("setting", probe.run (setting, job.excerpt, 0, job.excerpt.size(), true));
        return 0;
    }
    bool known = false;
    for (int g = 0; g < (int) as::Goal::Count; ++g)
    {
        std::string name = as::goalName ((as::Goal) g);
        for (auto& ch : name)
            ch = (char) std::tolower ((unsigned char) ch);
        if (name == goalText)
        {
            job.goal = (as::Goal) g;
            known = true;
        }
    }
    if (! reference.empty())
    {
        as::Excerpt ref;
        if (! load (reference, ref))
            return 1;
        job.goal = as::Goal::Reference;
        job.reference = as::referenceProfile (ref);
        known = job.reference.ok;
    }
    if (! known)
        return 2;
    job.current = setting;
    if (mode == "recipes")
    {
        const auto range = as::loudestStretch (job.excerpt, 1.6);
        for (int r = 0; r < as::recipeCount(); ++r)
        {
            auto s = setting;
            as::applyRecipe (r, s);
            print (as::recipeName (r), probe.run (s, job.excerpt, range.start, range.length, true));
        }
        return 0;
    }
    const auto found = as::listen (job, threads, {}, nullptr);
    for (std::size_t k = 0; k < found.size(); ++k)
    {
        print (found[k].name.c_str(), found[k].measure, &found[k]);
        if (! out.empty())
        {
            std::ofstream f (out + "/proposal_" + std::to_string (k + 1) + ".txt");
            const auto& table = dsp::paramTable();
            for (std::size_t p = 0; p < table.size(); ++p)
                f << table[p].id << "=" << found[k].setting.values[p] << "\n";
        }
    }
    std::printf ("%.1f s for %.1f s of signal\n", std::chrono::duration<double> (std::chrono::steady_clock::now() - t0).count(), job.excerpt.seconds());
    return found.empty() ? 1 : 0;
}
