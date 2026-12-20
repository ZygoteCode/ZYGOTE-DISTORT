// Parameter table: the single source of parameter IDs, ranges, defaults and engine mapping.
#include "DSP/Engine/ParamTable.h"

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <set>

using namespace zygote::distort::dsp;

TEST_CASE ("Parameter IDs are unique and defaults lie inside their ranges", "[params]")
{
    const auto& t = paramTable();
    REQUIRE (t.size() > 200);
    std::set<std::string> ids, names;
    for (const auto& p : t)
    {
        INFO (p.id);
        REQUIRE (ids.insert (p.id).second);
        REQUIRE (names.insert (p.name).second); // hosts list parameters by name
        REQUIRE (p.min < p.max);
        REQUIRE (p.def >= p.min);
        REQUIRE (p.def <= p.max);
        REQUIRE (p.apply != nullptr);
        if (p.kind == ParamKind::Choice)
            REQUIRE ((int) p.choices.size() == (int) p.max + 1);
        REQUIRE (findParam (p.id) >= 0);
    }
    REQUIRE (findParam ("doesNotExist") == -1);
}

TEST_CASE ("Default values build the documented default engine state", "[params]")
{
    const auto p = paramsFromValues (defaultValues());
    REQUIRE (p.saturator.common.enabled);
    REQUIRE (! p.distortion.common.enabled);
    REQUIRE (p.saturator.common.driveDb == 6.0);
    REQUIRE (p.bands == 1);
    REQUIRE (p.zhia.intelligence == IntelligenceMode::Assisted);
    REQUIRE (p.crossoverType == 0);
    REQUIRE (! p.graphicEq.enabled);
    REQUIRE (p.graphicEq.layout == 2);
    REQUIRE (! p.dynamicEq.enabled);
    REQUIRE (p.distortion.harmonics[2] == Catch::Approx (0.10).margin (1e-6));
}

TEST_CASE ("Values map to the engine by ID, clamped to the range", "[params]")
{
    EngineParams p;
    REQUIRE (applyParamById (p, "b3Drive", 6.0f));
    REQUIRE (p.band[2].driveDb == 6.0);
    REQUIRE (applyParamById (p, "distType", 7.0f));
    REQUIRE (p.distortion.type == DistortionType::Foldback);
    REQUIRE (applyParamById (p, "postHsGain", 99.0f));
    REQUIRE (p.postEq.highShelfDb == 18.0);
    REQUIRE (applyParamById (p, "xoverSlope", 1.0f));
    REQUIRE (p.crossoverType == 1);
    REQUIRE (applyParamById (p, "xoverSlope", 4.0f));
    REQUIRE (p.crossoverType == 4);
    REQUIRE (applyParamById (p, "geq18", 3.0f));
    REQUIRE (p.graphicEq.gainDb[17] == 3.0);
    REQUIRE (applyParamById (p, "deq3Thresh", -30.0f));
    REQUIRE (p.dynamicEq.band[2].thresholdDb == -30.0);
    REQUIRE (! applyParamById (p, "nope", 1.0f));
}

TEST_CASE ("Routing order and lanes round-trip through their text encoding", "[params]")
{
    std::array<ModuleId, kNumModules> order { ModuleId::Exciter, ModuleId::Driver, ModuleId::Saturator, ModuleId::Distortion };
    std::array<ModuleId, kNumModules> back {};
    REQUIRE (decodeOrder (encodeOrder (order), back));
    REQUIRE (back == order);
    REQUIRE (! decodeOrder ("0,0,1,2", back));
    REQUIRE (! decodeOrder ("0,1,2", back));
    std::array<int, kNumModules> lanes { 1, 0, 1, 0 }, lb {};
    REQUIRE (decodeLanes (encodeLanes (lanes), lb));
    REQUIRE (lb == lanes);
}
