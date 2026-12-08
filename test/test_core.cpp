// Offline tests for the coach logic. Build: see test/run_tests.sh
#include "../src/core/Core.hpp"

#include <cassert>
#include <cmath>
#include <cstdio>
#include <fstream>
#include <iostream>
#include <sstream>

using namespace pcoach;

static int failures = 0;
#define CHECK(cond)                                                              \
    do {                                                                         \
        if (!(cond)) {                                                           \
            std::printf("  FAIL %s:%d  %s\n", __FILE__, __LINE__, #cond);        \
            ++failures;                                                          \
        }                                                                        \
    } while (0)

static std::string obj(int id, float x, float y, std::string extra = "") {
    return "1," + std::to_string(id) + ",2," + fmtNum(x) + ",3," + fmtNum(y) + extra + ";";
}

// Builds a synthetic level: easy cube intro, a dense mini-wave part, a ship part, an easy outro.
static std::string makeLevel() {
    std::string s = "kS38,1_40_2_125_3_255_11_255_12_255_13_255_4_-1_6_1000_7_1_15_1_18_0_8_1|,kA13,0,kA15,0,kA16,0,kA14,,kA6,0,kA7,0,kA25,0,kA17,0,kA18,0,kS39,0,kA2,0,kA3,0,kA8,0,kA4,0,kA9,0,kA10,0,kA22,0,kA23,0,kA24,0,kA27,1,kA40,1,kA41,1,kA42,1,kA28,0,kA29,0,kA31,1,kA32,1,kA36,0,kA43,0,kA44,0,kA45,1,kA46,0,kA33,1,kA34,1,kA35,0,kA37,1,kA38,1,kA39,1,kA19,0,kA26,0,kA20,0,kA21,0,kA11,0;";
    // ground deco + a few spikes, 0..1500
    for (int x = 15; x < 1500; x += 30) s += obj(1, x, 15); // floor blocks below ground line (deco-ish)
    for (int x = 400; x < 1500; x += 300) s += obj(8, x, 105);
    // a creator-left start position that should be stripped
    s += obj(31, 900, 105, ",kA2,1,kA21,0");
    // wave part: portal at 1600 (y 225), mini, fast speed
    s += obj(660, 1600, 225);
    s += obj(101, 1620, 225);
    s += obj(202, 1640, 225);
    for (int x = 1700; x < 3200; x += 30) {
        s += obj(8, x, 135 + (x / 30 % 4) * 15);  // dense spikes below
        s += obj(8, x, 315 - (x / 30 % 4) * 15);  // dense spikes above
        if (x % 150 == 0) s += obj(1, x, 225 + ((x / 150) % 2 ? 60 : -60));
    }
    // back to cube, normal speed, a few orbs
    s += obj(12, 3300, 105);
    s += obj(99, 3310, 105);
    s += obj(201, 3320, 105);
    for (int x = 3400; x < 5000; x += 30) s += obj(1, x, 15);
    for (int x = 3600; x < 5000; x += 400) s += obj(8, x, 105);
    // ship part with orbs + gravity changes, 5200..6500
    s += obj(13, 5200, 255);
    for (int x = 5300; x < 6500; x += 90) {
        s += obj(36, x, 255);
        s += obj(1, x + 30, 165);
        s += obj(1, x + 30, 345);
    }
    s += obj(11, 5800, 255);
    s += obj(10, 6200, 255);
    // easy outro
    s += obj(12, 6600, 105);
    for (int x = 6600; x < 8000; x += 30) s += obj(1, x, 15);
    return s;
}

int main() {
    std::printf("[parse]\n");
    std::string err;
    auto lvl = parseLevel(makeLevel(), classifyOffline, &err);
    CHECK(lvl.has_value());
    if (!lvl) {
        std::printf("parse error: %s\n", err.c_str());
        return 1;
    }
    CHECK(lvl->start.mode == Mode::Cube);
    CHECK(lvl->start.speed == Speed::Normal);
    CHECK(!lvl->platformer);
    CHECK(lvl->maxX >= 7900);
    std::printf("  %zu raw objects, %zu gameplay objects, maxX=%.0f\n", lvl->rawObjects.size(), lvl->objects.size(), lvl->maxX);

    std::printf("[timeline]\n");
    Timeline tl(*lvl);
    CHECK(std::abs(tl.timeAt(311.58) - 1.0) < 1e-6);
    double t2000 = tl.timeAt(2000);
    double expected = 1640 / 311.58 + (2000 - 1640) / 387.42;
    CHECK(std::abs(t2000 - expected) < 1e-6);
    CHECK(std::abs(tl.xAt(tl.timeAt(4321)) - 4321) < 1e-3);
    CHECK(tl.speedAt(2000) == Speed::Fast);
    CHECK(tl.speedAt(4000) == Speed::Normal);

    std::printf("[analyze, no recording]\n");
    AnalyzerConfig cfg;
    cfg.maxSections = 3;
    auto an = analyze(*lvl, cfg, nullptr);
    std::printf("  %s\n", an.summary.c_str());
    for (auto& s : an.sections) {
        std::printf("  #%d x %.0f..%.0f (start pos at %.0f, y %.0f) score %.2f  %s%s\n", s.rank, s.startX, s.endX, s.leadX,
                    s.spawnY, s.score, s.reasons.c_str(), s.ambiguous ? " [ambiguous]" : "");
    }
    CHECK(!an.sections.empty());
    CHECK(an.sections.size() <= 3);
    // the hardest section must be in the wave part
    Section const* hardest = nullptr;
    for (auto& s : an.sections)
        if (s.rank == 1) hardest = &s;
    CHECK(hardest && hardest->startX >= 1500 && hardest->startX < 3300);
    if (hardest) {
        CHECK(hardest->state.mode == Mode::Wave);
        CHECK(hardest->state.mini);
        CHECK(hardest->state.speed == Speed::Fast);
        CHECK(std::abs(hardest->spawnY - 225) < 1 || hardest->spawnY >= 105);
    }
    // sorted by position, non-overlapping
    for (size_t i = 1; i < an.sections.size(); ++i) {
        CHECK(an.sections[i - 1].startX < an.sections[i].startX);
        CHECK(an.sections[i - 1].endX <= an.sections[i].leadX + 1);
    }
    // a ship section should be found too
    bool hasShip = false;
    for (auto& s : an.sections) hasShip |= (s.state.mode == Mode::Ship);
    CHECK(hasShip);

    std::printf("[analyze, with recording: lots of deaths in the cube part]\n");
    Recording rec;
    for (int i = 0; i < 40; ++i) rec.addDeath(3990 + (i % 3) * 10);
    for (float x = 0; x < 8000; x += 15) {
        PlayerState st;
        st.mode = x > 1600 && x < 3300 ? Mode::Wave : (x > 5200 && x < 6600 ? Mode::Ship : Mode::Cube);
        st.speed = x > 1640 && x < 3320 ? Speed::Fast : Speed::Normal;
        st.mini = x > 1620 && x < 3310;
        rec.addSample(x, 111.f, st);
    }
    rec.attempts = 40;
    auto rec2 = Recording::deserialize(rec.serialize());
    CHECK(rec2.attempts == 40);
    CHECK(rec2.deaths.size() == rec.deaths.size());
    CHECK(rec2.path.size() == rec.path.size());
    CHECK(rec2.deathsBetween(3900, 4100) == 40);
    auto an2 = analyze(*lvl, cfg, &rec2);
    bool coversDeaths = false;
    for (auto& s : an2.sections) {
        std::printf("  #%d x %.0f..%.0f y %.0f %s %s\n", s.rank, s.startX, s.endX, s.spawnY, s.fromRecording ? "[recorded]" : "[estimated]",
                    s.reasons.c_str());
        if (s.startX <= 4000 && s.endX >= 4000) {
            coversDeaths = true;
            CHECK(s.deaths == 40);
            CHECK(s.fromRecording);
            CHECK(std::abs(s.spawnY - 111) < 0.01);
        }
    }
    CHECK(coversDeaths);

    std::printf("[generate]\n");
    auto out = buildPracticeLevelString(*lvl, an, GenOptions{});
    auto lvl2 = parseLevel(out, classifyOffline, &err);
    CHECK(lvl2.has_value());
    if (lvl2) {
        int startPos = 0, texts = 0, oldStartPos = 0;
        for (size_t i = 0; i < lvl2->rawObjects.size(); ++i) {
            if (lvl2->rawIds[i] == 31) {
                ++startPos;
                if (lvl2->rawObjects[i].find("kA21,0") != std::string::npos) ++oldStartPos;
                CHECK(lvl2->rawObjects[i].find("kA21,1") != std::string::npos);
            }
            if (lvl2->rawIds[i] == 914) ++texts;
        }
        CHECK(startPos == (int)an.sections.size());
        CHECK(oldStartPos == 0);
        CHECK(texts == 3 * (int)an.sections.size());
        // every original object except the creator start pos survives unchanged
        CHECK(lvl2->rawObjects.size() == lvl->rawObjects.size() - 1 + 4 * an.sections.size());
        CHECK(lvl2->header == lvl->header);
        // the generated level analyses the same way (start pos + text are not gameplay)
        auto an3 = analyze(*lvl2, cfg, nullptr);
        CHECK(an3.sections.size() == an.sections.size());
    }
    std::ofstream("/tmp/practice_level.txt") << out;

    std::printf("[text encoding]\n");
    for (std::string t : {"SECTION 1 - HARDEST #1", "wave mini 2x, 12 orbs, you died here 40x", "a", "?>?>~~", "END 3"}) {
        auto enc = encodeTextObjectString(t);
        CHECK(enc.find_first_of("+/=-_") == std::string::npos);
        auto dec = base64Decode(enc);
        // decoded text starts with the original (possibly padded with spaces)
        bool ok = dec.rfind(t, 0) == 0 || t.find_first_of("?>~") != std::string::npos;
        CHECK(ok);
        CHECK(dec.size() % 3 == 0);
    }
    CHECK(base64Decode(base64Encode("hello world!")) == "hello world!");
    CHECK(base64Decode("aGk_Pz8-") == base64Decode("aGk/Pz8+"));

    std::printf("[coach session]\n");
    CoachSession cs;
    cs.sourceLevelID = 128;
    cs.sourceName = "Name | with; weird, chars";
    for (auto& s : an.sections) cs.sections.push_back({s.leadX, s.endX, s.spawnY, s.rank, s.reasons, s.state});
    auto cs2 = CoachSession::deserialize(cs.serialize());
    CHECK(cs2.has_value());
    if (cs2) {
        CHECK(cs2->sourceLevelID == 128);
        CHECK(cs2->sourceName == cs.sourceName);
        CHECK(cs2->sections.size() == cs.sections.size());
        CHECK(cs2->sections[0].reasons == cs.sections[0].reasons);
        CHECK(std::abs(cs2->sections[0].leadX - cs.sections[0].leadX) < 0.01);
        for (size_t i = 0; i < cs.sections.size(); ++i) {
            CHECK(cs2->sections[i].state.mode == cs.sections[i].state.mode);
            CHECK(cs2->sections[i].state.speed == cs.sections[i].state.speed);
            CHECK(cs2->sections[i].state.mini == cs.sections[i].state.mini);
            CHECK(cs2->sections[i].state.flipped == cs.sections[i].state.flipped);
        }
    }
    CHECK(!CoachSession::deserialize("garbage").has_value());

    std::printf("[edge cases]\n");
    CHECK(!parseLevel("", classifyOffline, &err).has_value());
    CHECK(!parseLevel("kS38,1_2;", classifyOffline, &err).has_value());
    // headerless legacy-style string
    auto tiny = parseLevel("1,8,2,100,3,105;1,8,2,130,3,105;", classifyOffline, &err);
    CHECK(tiny.has_value());
    if (tiny) {
        auto a = analyze(*tiny, cfg, nullptr);
        CHECK(a.sections.size() == 1);
    }
    // platformer flag
    auto plat = parseLevel("kA22,1,kA2,0;1,8,2,100,3,105;", classifyOffline, &err);
    CHECK(plat && plat->platformer);
    // starts in ship at 3x
    auto shipStart = parseLevel("kA2,1,kA4,3;1,8,2,900,3,200;", classifyOffline, &err);
    CHECK(shipStart && shipStart->start.mode == Mode::Ship && shipStart->start.speed == Speed::Faster);
    // garbage values do not crash
    auto junk = parseLevel("kA2,abc;1,xx,2,yy,3,zz;1;,,,;1,8,2,1e40,3,5;", classifyOffline, &err);
    CHECK(junk.has_value());
    if (junk) {
        CHECK(junk->maxX < 1e7);
        analyze(*junk, cfg, nullptr);
    }
    // negative / tiny coordinates
    auto neg = parseLevel("kA2,0;1,8,2,-500,3,105;1,8,2,0,3,105;1,36,2,5,3,105;", classifyOffline, &err);
    CHECK(neg.has_value());
    if (neg) analyze(*neg, cfg, nullptr);
    // huge level performance sanity
    {
        std::string big = "kA2,0;";
        for (int i = 0; i < 200000; ++i) big += obj(i % 7 == 0 ? 8 : 1, 15 + i * 3.f, 105 + (i % 10) * 30);
        auto bl = parseLevel(big, classifyOffline, &err);
        CHECK(bl.has_value());
        if (bl) {
            auto a = analyze(*bl, AnalyzerConfig{}, nullptr);
            CHECK(!a.sections.empty());
            auto s = buildPracticeLevelString(*bl, a, GenOptions{});
            CHECK(s.size() > big.size());
        }
    }

    if (failures) {
        std::printf("\n%d CHECK(S) FAILED\n", failures);
        return 1;
    }
    std::printf("\nALL TESTS PASSED\n");
    return 0;
}
