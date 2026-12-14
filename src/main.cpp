// Auto Solver
//  Solve: plays the level in practice mode from the real start (start positions off). It works in short
//  segments: each segment tries input patterns in order; after a segment survives, a checkpoint is placed.
//  On death it tries the next pattern; when a segment runs out of patterns it removes the checkpoint and
//  backtracks into the previous segment. When the level completes the inputs are saved as a macro.
//  Macro: plays the saved inputs from the real start in normal mode, with optional position correction.
#include <Geode/Geode.hpp>
#include <Geode/modify/GJBaseGameLayer.hpp>
#include <Geode/modify/LevelInfoLayer.hpp>
#include <Geode/modify/PlayLayer.hpp>
#include <Geode/ui/Notification.hpp>

#include <map>

using namespace geode::prelude;

enum class Mode { None, Solve, Play };
static Mode g_pending = Mode::None;

// patterns over 4 blocks, simplest first (bit 3 = first block)
static constexpr int kPatterns[16] = {0b0000, 0b1111, 0b1000, 0b0100, 0b0010, 0b0001, 0b1100, 0b0110,
                                      0b0011, 0b1110, 0b0111, 0b1010, 0b0101, 0b1001, 0b1011, 0b1101};

struct Seg {
    int startTick = 0;
    int pattern = 0;
};
struct Pos {
    float x, y;
    double yVel;
};

static auto macroPath(int id) { return Mod::get()->getSaveDir().join(fmt::format("{}.json", id)); }

class $modify(SolverPlayLayer, PlayLayer) {
    struct Fields {
        Mode mode = Mode::None;
        std::vector<Seg> segs;
        std::map<int, bool> inputs; // tick -> held (every tick while solving)
        std::map<int, Pos> path;
        int held = -1; // -1 = unknown, force the next input
        bool waitingCheckpoint = false;
        size_t checkpointsBefore = 0;
        bool busy = false;
        int block = 4;
        int best = 0;
        // playback
        std::map<int, bool> macro; // tick -> new state (changes only)
        std::map<int, Pos> macroPos;
        bool correct = true;
    };

    int tick() { return m_gameState.m_currentProgress; }
    int segLen() { return m_fields->block * 4; }

    void setupHasCompleted() {
        PlayLayer::setupHasCompleted();
        auto f = m_fields.self();
        f->mode = g_pending;
        g_pending = Mode::None;
        if (f->mode == Mode::None) return;
        // Don't reset/toggle practice here: renderer mods (Bismuth) build their renderer inside the level's
        // first reset during setup, and a second reset in this window makes them destroy it -> crash.
        // Start one frame later, once setup is fully done.
        f->busy = true;
        Ref<PlayLayer> self = this;
        Loader::get()->queueInMainThread([self] {
            if (PlayLayer::get() != self.data()) return;
            static_cast<SolverPlayLayer*>(self.data())->startSolver();
        });
    }

    void startSolver() {
        auto f = m_fields.self();
        f->busy = false;
        // start pos 0: ignore every start position in the level
        m_startPosObject = nullptr;

        if (f->mode == Mode::Solve) {
            f->block = static_cast<int>(Mod::get()->getSettingValue<int64_t>("block-ticks"));
            f->segs = {Seg{}};
            if (!m_isPracticeMode) this->togglePracticeMode(true);
            this->removeAllCheckpoints();
            Notification::create("Auto Solver: solving from the start...", NotificationIcon::Loading, 2.f)->show();
        } else {
            if (m_isPracticeMode) this->togglePracticeMode(false);
            if (!this->loadMacro()) {
                Notification::create("No macro saved for this level yet", NotificationIcon::Error)->show();
                f->mode = Mode::None;
                return;
            }
        }
        f->held = -1;
        this->resetLevel();
    }

    bool loadMacro() {
        auto f = m_fields.self();
        auto res = utils::file::readJson(macroPath(m_level->m_levelID.value()));
        if (!res) return false;
        auto& j = res.unwrap();
        f->macro.clear();
        f->macroPos.clear();
        for (auto& e : j["inputs"]) {
            int t = e[0].asInt().unwrapOr(0);
            f->macro[t] = e[1].asBool().unwrapOr(false);
            if (e.size() >= 5) {
                f->macroPos[t] = Pos{static_cast<float>(e[2].asDouble().unwrapOr(0)),
                                     static_cast<float>(e[3].asDouble().unwrapOr(0)), e[4].asDouble().unwrapOr(0)};
            }
        }
        f->correct = Mod::get()->getSettingValue<bool>("correct-position");
        return !f->macro.empty();
    }

    void saveMacro() {
        auto f = m_fields.self();
        auto arr = matjson::Value::array();
        int last = -1;
        for (auto& [t, h] : f->inputs) {
            if (static_cast<int>(h) == last) continue;
            last = h;
            auto e = matjson::Value::array();
            e.push(t);
            e.push(h);
            if (auto it = f->path.find(t); it != f->path.end()) {
                e.push(it->second.x);
                e.push(it->second.y);
                e.push(it->second.yVel);
            }
            arr.push(e);
        }
        matjson::Value j;
        j["level"] = m_level->m_levelID.value();
        j["tps"] = 240;
        j["inputs"] = arr;
        (void)utils::file::writeString(macroPath(m_level->m_levelID.value()), j.dump());
    }

    void press(bool down) {
        auto f = m_fields.self();
        if (f->held == static_cast<int>(down)) return;
        f->held = down;
        this->handleButton(down, 1, true);
    }

    // called every physics tick, before the game steps
    void solverTick() {
        auto f = m_fields.self();
        if (f->busy || m_player1->m_isDead) return;
        int t = this->tick();

        if (f->mode == Mode::Play) {
            if (auto it = f->macro.find(t); it != f->macro.end()) {
                if (f->correct) {
                    if (auto p = f->macroPos.find(t); p != f->macroPos.end()) {
                        m_player1->setPosition({p->second.x, p->second.y});
                        m_player1->m_yVelocity = p->second.yVel;
                    }
                }
                this->press(it->second);
            } else if (f->held == -1) {
                // restarted mid-level: take the state that applies here
                auto it2 = f->macro.upper_bound(t);
                this->press(it2 != f->macro.begin() && std::prev(it2)->second);
            }
            return;
        }

        // ---- solving
        // a checkpoint we asked for landed: new segment starts here
        if (f->waitingCheckpoint && m_checkpointArray->count() > f->checkpointsBefore) {
            f->waitingCheckpoint = false;
            f->segs.push_back(Seg{t, 0});
        }
        auto& seg = f->segs.back();
        int rel = std::max(0, t - seg.startTick);
        int b = std::min(3, rel / f->block);
        bool down = (kPatterns[seg.pattern] >> (3 - b)) & 1;

        f->inputs.erase(f->inputs.lower_bound(t), f->inputs.end());
        f->path.erase(f->path.lower_bound(t), f->path.end());
        f->inputs[t] = down;
        f->path[t] = Pos{m_player1->getPositionX(), m_player1->getPositionY(), m_player1->m_yVelocity};
        this->press(down);

        if (rel >= this->segLen() && !f->waitingCheckpoint) {
            f->checkpointsBefore = m_checkpointArray->count();
            m_tryPlaceCheckpoint = true; // same as GD's checkpoint button
            f->waitingCheckpoint = true;
        }
        int pct = this->getCurrentPercentInt();
        if (pct >= f->best + 5) {
            f->best = pct;
            Notification::create(fmt::format("Auto Solver: {}%", pct), NotificationIcon::Info, 1.f)->show();
        }
    }

    void onSolverDeath() {
        auto f = m_fields.self();
        f->busy = true;
        f->waitingCheckpoint = false;
        Ref<PlayLayer> self = this;
        Loader::get()->queueInMainThread([self] {
            if (PlayLayer::get() != self.data()) return;
            auto pl = static_cast<SolverPlayLayer*>(self.data());
            auto f = pl->m_fields.self();
            // drop a checkpoint that landed after this segment's attempt began but before we noticed
            while (pl->m_checkpointArray->count() + 1 > f->segs.size() && pl->m_checkpointArray->count() > 0) {
                pl->removeCheckpoint(false);
            }
            f->segs.back().pattern++;
            while (f->segs.back().pattern >= 16) {
                if (f->segs.size() == 1) {
                    Notification::create("Auto Solver: no path found from the start (try lower precision ticks)",
                                         NotificationIcon::Error, 4.f)->show();
                    f->mode = Mode::None;
                    f->busy = false;
                    pl->resetLevel();
                    return;
                }
                f->segs.pop_back();
                pl->removeCheckpoint(false);
                f->segs.back().pattern++;
            }
            f->held = -1;
            f->busy = false;
            pl->resetLevel(); // practice: back to the last checkpoint (or the start)
        });
    }

    void destroyPlayer(PlayerObject* player, GameObject* object) {
        auto f = m_fields.self();
        if (f->mode == Mode::Solve && object != m_anticheatSpike) {
            if (!f->busy) this->onSolverDeath();
            return; // don't let GD run its death/respawn
        }
        PlayLayer::destroyPlayer(player, object);
    }

    void levelComplete() {
        auto f = m_fields.self();
        if (f->mode == Mode::Solve) {
            this->saveMacro();
            f->mode = Mode::None;
            Notification::create("Auto Solver: solved! Macro saved - press Macro on the level page",
                                 NotificationIcon::Success, 4.f)->show();
        } else if (f->mode == Mode::Play) {
            f->mode = Mode::None;
        }
        PlayLayer::levelComplete();
    }

    void resetLevel() {
        m_fields->held = -1;
        PlayLayer::resetLevel();
    }

    void onQuit() {
        m_fields->mode = Mode::None;
        PlayLayer::onQuit();
    }

    bool solverActive() { return m_fields->mode != Mode::None; }
    bool solving() { return m_fields->mode == Mode::Solve; }
};

class $modify(SolverBaseLayer, GJBaseGameLayer) {
    // start pos 0: while a solve/macro is opening or running, no start position wins
    StartPosObject* findStartPosWinnerInArray(CCArray* objs) {
        auto pl = PlayLayer::get();
        bool ours = g_pending != Mode::None ||
                    (pl && static_cast<GJBaseGameLayer*>(pl) == this && static_cast<SolverPlayLayer*>(pl)->solverActive());
        if (ours) return nullptr;
        return GJBaseGameLayer::findStartPosWinnerInArray(objs);
    }

    void processCommands(float dt, bool isHalfTick, bool isLastTick) {
        auto pl = PlayLayer::get();
        if (pl && static_cast<GJBaseGameLayer*>(pl) == this) {
            auto spl = static_cast<SolverPlayLayer*>(pl);
            if (spl->solverActive()) spl->solverTick();
        }
        GJBaseGameLayer::processCommands(dt, isHalfTick, isLastTick);
    }

    void update(float dt) {
        auto pl = PlayLayer::get();
        if (pl && static_cast<GJBaseGameLayer*>(pl) == this && static_cast<SolverPlayLayer*>(pl)->solving()) {
            dt *= static_cast<float>(Mod::get()->getSettingValue<double>("solve-speed"));
        }
        GJBaseGameLayer::update(dt);
    }
};

class $modify(SolverLevelInfoLayer, LevelInfoLayer) {
    bool init(GJGameLevel* level, bool challenge) {
        if (!LevelInfoLayer::init(level, challenge)) return false;
        if (!level || level->m_levelID.value() <= 0) return true;
        auto win = CCDirector::sharedDirector()->getWinSize();
        auto menu = CCMenu::create();
        menu->setID("auto-solver-menu"_spr);
        menu->setPosition({win.width / 2, 40});
        auto solve = CCMenuItemSpriteExtra::create(ButtonSprite::create("Solve", "goldFont.fnt", "GJ_button_01.png", .6f),
                                                   this, menu_selector(SolverLevelInfoLayer::onSolve));
        auto play = CCMenuItemSpriteExtra::create(ButtonSprite::create("Macro", "goldFont.fnt", "GJ_button_02.png", .6f),
                                                  this, menu_selector(SolverLevelInfoLayer::onMacro));
        menu->addChild(solve);
        menu->addChild(play);
        menu->alignItemsHorizontallyWithPadding(10.f);
        this->addChild(menu, 10);
        return true;
    }

    void onSolve(CCObject* s) {
        g_pending = Mode::Solve;
        this->onPlay(s);
    }
    void onMacro(CCObject* s) {
        if (!utils::file::readString(macroPath(m_level->m_levelID.value()))) {
            Notification::create("Solve this level first", NotificationIcon::Error)->show();
            return;
        }
        g_pending = Mode::Play;
        this->onPlay(s);
    }
};
