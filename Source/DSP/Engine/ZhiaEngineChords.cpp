// Clean Chords in the engine: the graph copies, their levels and the merge (ChordSplitter makes the
// streams; docs/DSP_MATHEMATICS.md 11, docs/ARCHITECTURE.md, Engine v4).
//
//     y = T(x) + (1 - c) d(x) + c m sum_k rho_k d(u_k / rho_k),   c = amount x trust x opening
//
// T(x), the linear part, always comes from the undivided signal: only the generated part changes.
#include "DSP/Engine/ZhiaEngine.h"

#include <algorithm>
#include <cmath>

namespace zygote::distort::dsp
{
namespace
{
    constexpr double kLeastShare = 0.01;   // power share: a stream is lifted by 20 dB at most
    constexpr double kWarmUpS = 0.020;     // the copies run this long (plus their latency) before they are heard
    constexpr double kOpenS = 0.005;       // fade in and out of the copies
    constexpr double kKeepS = 0.300;       // they go on for this long after the last partial has left
    constexpr double kMatchRange = 2.0;    // loudness match of the split part: +-6 dB
} // namespace

void ZhiaEngine::allocateChordGraphs()
{
    const std::lock_guard<std::mutex> lock (chordMutex); // some hosts prepare on a thread of their own
    addChordGraphs();
}

void ZhiaEngine::addChordGraphs()
{
    const int have = chordBands.load (std::memory_order_relaxed), want = std::min (chordBandsWanted.load (std::memory_order_relaxed), kMaxBands);
    if (! prepared || want <= have)
        return;
    for (auto& s : slots)
    {
        if (s.chords == nullptr)
        {
            auto g = std::make_unique<ChordGraph>();
            prepareChords (*g);
            s.chords = std::move (g);
        }
        for (auto& stream : s.chords->band)
            for (int b = have; b < want; ++b)
            {
                auto graph = std::make_unique<BandGraph>();
                linkBand (*graph);
                prepareBand (*graph);
                stream[(std::size_t) b] = std::move (graph);
            }
    }
    // The audio thread looks at the new entries only after it has seen this.
    chordBands.store (want, std::memory_order_release);
}

void ZhiaEngine::prepareChords (ChordGraph& g)
{
    const int look = ChordSplitter::studioLookAhead (fs);
    g.splitter.prepare (fs, 0);
    for (auto& stream : g.bandSplit)
        for (auto& sp : stream)
            sp.prepare (fs);
    for (auto& stream : g.band)
        for (auto& b : stream)
            if (b != nullptr)
                prepareBand (*b);
    for (auto& d : g.rhoDelay)
        d.prepare (8192);
    g.trustDelay.prepare (8192);
    for (auto* lines : { &g.lookIn, &g.lookDry, &g.lookInput, &g.lookTau, &g.lookTransient, &g.lookDrive })
        for (auto& d : *lines)
            d.prepare (look);
    for (int c = 0; c < kMaxChannels; ++c)
    {
        g.weighWhole[(std::size_t) c].prepare (fs);
        g.weighSplit[(std::size_t) c].prepare (fs);
    }
}

void ZhiaEngine::applyChordConfig (Slot& s, int bandChain) noexcept
{
    const auto& c = s.cfg;
    s.look = c.chords == 2 ? ChordSplitter::studioLookAhead (fs) : 0;
    if (c.chords == 0)
        return;
    auto& g = *s.chords;
    g.splitter.setLookAhead (s.look);
    for (auto& stream : g.band)
        for (int b = 0; b < c.bands; ++b)
            configureBand (s, *stream[(std::size_t) b], b, bandChain);
    // The levels are applied to the band outputs, before the cabinet.
    const int behind = s.chain - (c.cabinet != 0 ? Cabinet::latencyFor (c.zero) : 0);
    for (auto& d : g.rhoDelay)
        d.setDelay (behind);
    g.trustDelay.setDelay (behind);
    for (auto* lines : { &g.lookIn, &g.lookDry, &g.lookInput, &g.lookTau, &g.lookTransient, &g.lookDrive })
        for (auto& d : *lines)
            d.setDelay (s.look);
}

void ZhiaEngine::resetChords (ChordGraph& g, int bands) noexcept
{
    g.splitter.reset();
    for (std::size_t k = 0; k < (std::size_t) ChordGraph::kStreams; ++k)
    {
        for (auto& sp : g.bandSplit[k])
            sp.reset();
        for (int b = 0; b < bands; ++b)
            resetBand (*g.band[k][(std::size_t) b]);
        g.rhoDelay[k].reset();
    }
    g.trustDelay.reset();
    for (auto* lines : { &g.lookIn, &g.lookDry, &g.lookInput, &g.lookTau, &g.lookTransient, &g.lookDrive })
        for (auto& d : *lines)
            d.reset();
    for (int c = 0; c < kMaxChannels; ++c)
    {
        g.weighWhole[(std::size_t) c].reset();
        g.weighSplit[(std::size_t) c].reset();
    }
    g.power.fill (0.0);
    g.total = g.loudWhole = g.loudSplit = 0.0;
    g.match = 1.0;
    g.gate = ChordGraph::Gate::Idle;
    g.gateCount = 0;
    g.opening = 0.0;
    std::fill (std::begin (g.trust), std::end (g.trust), 0.0);
}

void ZhiaEngine::splitChords (Slot& s, const Block& in, int C, int n) noexcept
{
    using Gate = ChordGraph::Gate;
    auto& g = *s.chords;
    if (atSegmentStart)
    {
        // With every partial in the first stream the copies would only repeat the plain graph:
        // they stand still, and warm up (latency and filter memory) before they are heard again.
        g.splitter.setSplitFifths (params.chords.splitFifths);
        const bool split = g.splitter.isSplit();
        if (g.gate == Gate::Idle && split)
        {
            g.gate = Gate::Warming;
            g.gateCount = s.chain + (int) std::lround (kWarmUpS * fs);
        }
        else if (g.gate == Gate::Open && ! split)
        {
            g.gate = Gate::Closing;
            g.gateCount = (int) std::lround (kKeepS * fs);
        }
        else if (g.gate == Gate::Closing && split)
            g.gate = Gate::Open;
    }
    Block stream[ChordGraph::kStreams];
    const double* px[kMaxChannels] = { in[0], in[1] };
    double* const pu[ChordGraph::kStreams][kMaxChannels] = { { stream[0][0], stream[0][1] }, { stream[1][0], stream[1][1] }, { stream[2][0], stream[2][1] } };
    g.splitter.process (px, C, n, pu, g.trust);

    // Level of every stream relative to the whole signal.
    for (int i = 0; i < n; ++i)
    {
        double whole = 0.0, p[ChordGraph::kStreams] {};
        for (int c = 0; c < C; ++c)
        {
            double sum = 0.0;
            for (int k = 0; k < ChordGraph::kStreams; ++k)
            {
                sum += stream[k][c][i];
                p[k] += stream[k][c][i] * stream[k][c][i];
            }
            whole += sum * sum;
        }
        g.total = whole + aRho * (g.total - whole);
        for (int k = 0; k < ChordGraph::kStreams; ++k)
        {
            auto& level = g.power[(std::size_t) k];
            level = p[k] + aRho * (level - p[k]);
            g.rho[k][i] = std::sqrt (std::clamp ((level + 1.0e-13) / (g.total + 1.0e-13), kLeastShare, 1.0));
        }
    }
    if (! g.running())
        return;
    for (int k = 0; k < ChordGraph::kStreams; ++k)
        for (int c = 0; c < C; ++c)
            for (int i = 0; i < n; ++i)
            {
                double bands[kMaxBands];
                g.bandSplit[(std::size_t) k][(std::size_t) c].process (stream[k][c][i] / g.rho[k][i], bands);
                for (int b = 0; b < s.cfg.bands; ++b)
                    g.io[(std::size_t) k][(std::size_t) b].in[c][i] = bands[b];
            }
}

void ZhiaEngine::mergeChords (Slot& s, int C, int n) noexcept
{
    using Gate = ChordGraph::Gate;
    auto& g = *s.chords;
    const bool running = g.running();
    const double step = 1.0 / (kOpenS * fs);
    for (int i = 0; i < n; ++i)
    {
        const double trust = g.trustDelay.process (g.trust[i]);
        double rho[ChordGraph::kStreams];
        for (int k = 0; k < ChordGraph::kStreams; ++k)
            rho[k] = g.rhoDelay[(std::size_t) k].process (g.rho[k][i]);
        if (! running)
            continue;
        switch (g.gate)
        {
            case Gate::Warming:
                if (--g.gateCount <= 0)
                    g.gate = Gate::Open;
                break;
            case Gate::Open:
                g.opening = std::min (1.0, g.opening + step);
                break;
            case Gate::Closing:
                if (--g.gateCount <= 0)
                {
                    g.opening = std::max (0.0, g.opening - step);
                    if (g.opening <= 0.0)
                        g.gate = Gate::Idle; // the copies stop at the next sub-block
                }
                break;
            case Gate::Idle:
                break;
        }
        // Generated parts of the whole signal and of the streams, all bands.
        double whole[kMaxChannels] {}, split[kMaxChannels] {};
        for (int b = 0; b < s.cfg.bands; ++b)
            for (int c = 0; c < C; ++c)
            {
                const auto bb = (std::size_t) b;
                whole[c] += s.bandIo[bb].w[c][i] - s.bandIo[bb].t[c][i];
                for (std::size_t k = 0; k < (std::size_t) ChordGraph::kStreams; ++k)
                    split[c] += rho[k] * (g.io[k][bb].w[c][i] - g.io[k][bb].t[c][i]);
            }
        double lw = 0.0, ls = 0.0;
        for (int c = 0; c < C; ++c)
        {
            const double a = g.weighWhole[(std::size_t) c].process (whole[c]), b = g.weighSplit[(std::size_t) c].process (split[c]);
            lw += a * a;
            ls += b * b;
        }
        const double share = trust * g.opening; // the match listens while the split part is heard
        g.loudWhole += (1.0 - aMatch) * share * (lw - g.loudWhole);
        g.loudSplit += (1.0 - aMatch) * share * (ls - g.loudSplit);
        if (g.loudSplit > 1.0e-14)
            g.match = std::sqrt (std::clamp (g.loudWhole / g.loudSplit, 1.0 / (kMatchRange * kMatchRange), kMatchRange * kMatchRange));
        const double mix = chordAmount[i] * share;
        if (mix <= 0.0)
            continue;
        for (int b = 0; b < s.cfg.bands; ++b)
        {
            const auto bb = (std::size_t) b;
            auto& bio = s.bandIo[bb];
            for (int c = 0; c < C; ++c)
            {
                double made = 0.0, monitored = 0.0;
                for (std::size_t k = 0; k < (std::size_t) ChordGraph::kStreams; ++k)
                {
                    made += rho[k] * (g.io[k][bb].w[c][i] - g.io[k][bb].t[c][i]);
                    monitored += rho[k] * g.io[k][bb].m[c][i];
                }
                bio.w[c][i] += mix * (g.match * made - (bio.w[c][i] - bio.t[c][i]));
                bio.m[c][i] += mix * (g.match * monitored - bio.m[c][i]);
            }
        }
    }
}

} // namespace zygote::distort::dsp
