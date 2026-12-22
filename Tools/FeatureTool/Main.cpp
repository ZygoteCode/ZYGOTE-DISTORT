// zdist_features: runs the ZHIA source classifier (the plugin's own code) over a list of WAV files
// and writes its aggregated features and probabilities to a NumPy array, for training and
// held-out evaluation (scripts/train_source_classifier.py).
//
//   zdist_features --list files.txt --out features.npy [--start 2.0] [--step 1.0]
//
// Row per snapshot: file index, time (s), evidence, 12 features, 5 probabilities, source (-1 = none).

#include "DSP/ZHIA/Perception.h"
#include "RenderTool/WavFile.h"

#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <string>
#include <vector>

using namespace zygote::distort;

int main (int argc, char** argv)
{
    std::string listPath, outPath;
    double start = 2.0, step = 1.0;
    for (int i = 1; i < argc; ++i)
    {
        const std::string a = argv[i];
        auto next = [&]() -> std::string { return i + 1 < argc ? std::string (argv[++i]) : std::string(); };
        if (a == "--list")
            listPath = next();
        else if (a == "--out")
            outPath = next();
        else if (a == "--start")
            start = std::atof (next().c_str());
        else if (a == "--step")
            step = std::max (0.05, std::atof (next().c_str()));
    }
    if (listPath.empty() || outPath.empty())
    {
        std::fprintf (stderr, "usage: zdist_features --list files.txt --out features.npy [--start s] [--step s]\n");
        return 2;
    }
    std::ifstream list (listPath);
    std::vector<std::string> files;
    for (std::string line; std::getline (list, line);)
    {
        while (! line.empty() && (line.back() == '\r' || line.back() == '\n' || line.back() == ' '))
            line.pop_back();
        if (! line.empty())
            files.push_back (line);
    }
    constexpr int kCols = 3 + dsp::SourceClassifier::kFeatures + dsp::SourceClassifier::kClasses + 1;
    std::vector<float> rows;
    int numRows = 0;
    dsp::SourceClassifier classifier;
    double preparedRate = 0.0;
    for (std::size_t f = 0; f < files.size(); ++f)
    {
        tools::AudioData audio;
        std::string error;
        if (! tools::readWav (files[f], audio, error))
        {
            std::fprintf (stderr, "%s: %s\n", files[f].c_str(), error.c_str());
            return 1;
        }
        if (audio.sampleRate != preparedRate)
        {
            classifier.prepare (audio.sampleRate);
            preparedRate = audio.sampleRate;
        }
        classifier.reset();
        const int ns = audio.numSamples(), nc = audio.numChannels();
        const auto stepSamples = (long long) (step * audio.sampleRate);
        long long nextAt = (long long) (start * audio.sampleRate);
        auto snapshot = [&] (long long at) {
            rows.push_back ((float) f);
            rows.push_back ((float) ((double) at / audio.sampleRate));
            rows.push_back ((float) classifier.evidence());
            for (double v : classifier.features())
                rows.push_back ((float) v);
            for (double v : classifier.probabilities())
                rows.push_back ((float) v);
            rows.push_back ((float) classifier.source());
            ++numRows;
        };
        for (int i = 0; i < ns; ++i)
        {
            const double mono = nc >= 2 ? 0.5 * ((double) audio.channels[0][(std::size_t) i] + (double) audio.channels[1][(std::size_t) i])
                                        : (double) audio.channels[0][(std::size_t) i];
            classifier.push (mono);
            if (i + 1 == nextAt)
            {
                snapshot (i + 1);
                nextAt += stepSamples;
            }
        }
        if (ns > 0 && (long long) ns + stepSamples != nextAt)
            snapshot (ns); // the end of the file, unless a snapshot fell on it
    }
    std::string error;
    if (! tools::writeNpyFloat32 (outPath, rows, numRows, kCols, error))
    {
        std::fprintf (stderr, "%s\n", error.c_str());
        return 1;
    }
    std::printf ("%d files, %d rows\n", (int) files.size(), numRows);
    return 0;
}
