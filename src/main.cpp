// Practice Coach
//  - "Coach" button in My Levels and on any online level's page -> paste ID -> practice set:
//      "Drills <name>": a brand-new level made of drill stations (small pieces, chained pieces, full sections,
//                       your death spots), and "Runs <name>": the real level with start positions + full runs.
//  - Press Play on either: pick Original / Nerfed / Buffed practice.
//  - While you play (any online level, or the Runs level) the mod learns how you play: where you die,
//    how far you get, where your icon is and when you click.
//  - In a practice level the on-screen coach runs the plan: loops, clean-run goals, slow-motion help,
//    and redesigns the practice set from your progress when you leave.
#include "CoachPopup.hpp"
#include "DifficultyPopup.hpp"
#include "GameBridge.hpp"
#include "ReportPopup.hpp"

#include <Geode/Geode.hpp>
#include <Geode/modify/EditLevelLayer.hpp>
#include <Geode/modify/GJBaseGameLayer.hpp>
#include <Geode/modify/LevelBrowserLayer.hpp>
#include <Geode/modify/LevelInfoLayer.hpp>
#include <Geode/modify/PauseLayer.hpp>
#include <Geode/modify/PlayLayer.hpp>
#include <Geode/ui/Notification.hpp>

using namespace geode::prelude;
using namespace pcoach;

static CCMenuItemSpriteExtra* makeCoachButton(CCObject* target, SEL_MenuHandler cb) {
    auto spr = ButtonSprite::create("Coach", "goldFont.fnt", "GJ_button_01.png", .7f);
    auto btn = CCMenuItemSpriteExtra::create(spr, target, cb);
    btn->setID("practice-coach-button"_spr);
    return btn;
}

static void setGameSpeed(float scale) {
    CCDirector::sharedDirector()->getScheduler()->setTimeScale(scale);
}

// Practice level made by this mod? Returns the source level ID (0 = no).
static int coachSourceID(GJGameLevel* level) {
    if (!level || level->m_levelType != GJLevelType::Editor) return 0;
    int id = level->m_originalLevel.value();
    if (id <= 0) return 0;
    auto role = bridge::isDrillsLevel(level) ? CoachSession::Role::Drills : CoachSession::Role::Runs;
    return bridge::loadSession(id, role) ? id : 0;
}

// any practice level made by this mod (even a Drills level with nothing to drill yet)
static int practiceSetID(GJGameLevel* level) {
    if (!level || level->m_levelType != GJLevelType::Editor) return 0;
    int id = level->m_originalLevel.value();
    if (id <= 0) return 0;
    return bridge::loadSession(id, CoachSession::Role::Runs) ? id : 0;
}

// ------------------------------------------------------------------ My Levels (Create menu)

class $modify(CoachLevelBrowserLayer, LevelBrowserLayer) {
    bool init(GJSearchObject* object) {
        if (!LevelBrowserLayer::init(object)) return false;
        if (!object || object->m_searchType != SearchType::MyLevels) return true;

        auto btn = makeCoachButton(this, menu_selector(CoachLevelBrowserLayer::onPracticeCoach));
        // With the Node IDs mod this lands in the column with the New / Import buttons.
        if (auto menu = this->getChildByID("new-level-menu")) {
            menu->addChild(btn);
            menu->updateLayout();
        } else {
            auto winSize = CCDirector::sharedDirector()->getWinSize();
            auto ownMenu = CCMenu::create();
            ownMenu->setID("practice-coach-menu"_spr);
            ownMenu->setPosition({winSize.width / 2 - 125, 25});
            ownMenu->addChild(btn);
            this->addChild(ownMenu, 10);
        }
        return true;
    }

    void onPracticeCoach(CCObject*) {
        if (auto popup = CoachPopup::create(0)) popup->show();
    }
};

// ------------------------------------------------------------------ a level's page

class $modify(CoachLevelInfoLayer, LevelInfoLayer) {
    bool init(GJGameLevel* level, bool challenge) {
        if (!LevelInfoLayer::init(level, challenge)) return false;
        if (!level || level->m_levelID.value() <= 0) return true;

        auto btn = makeCoachButton(this, menu_selector(CoachLevelInfoLayer::onPracticeCoach));
        if (auto menu = this->getChildByID("left-side-menu")) {
            menu->addChild(btn);
            menu->updateLayout();
        } else {
            auto winSize = CCDirector::sharedDirector()->getWinSize();
            auto ownMenu = CCMenu::create();
            ownMenu->setID("practice-coach-menu"_spr);
            ownMenu->setPosition({35, winSize.height / 2 - 70});
            ownMenu->addChild(btn);
            this->addChild(ownMenu, 10);
        }
        return true;
    }

    void onPracticeCoach(CCObject*) {
        if (auto popup = CoachPopup::create(m_level->m_levelID.value(), m_level)) popup->show();
    }
};

// ------------------------------------------------------------------ Play: Original / Nerfed / Buffed?

// Starts a level the way GD's own Play button does. The coach starts it itself instead of pressing Play
// again, because other mods (e.g. Eclipse Menu) also hook the Play button and can swallow a second press.
static void launchLevel(GJGameLevel* level) {
    if (!level) return;
    log::info("Practice Coach: starting \"{}\"", std::string(level->m_levelName));
    if (auto fmod = FMODAudioEngine::sharedEngine()) {
        fmod->stopAllMusic(true);
        fmod->stopAllEffects();
        fmod->playEffect("playSound_01.ogg");
    }
    LocalLevelManager::sharedState()->save(false);
    GameManager::sharedState()->m_sceneEnum = 3; // back from the level goes to its page
    CCDirector::sharedDirector()->replaceScene(CCTransitionFade::create(.5f, PlayLayer::scene(level, false)));
}

class $modify(CoachEditLevelLayer, EditLevelLayer) {
    void onPlay(CCObject* sender) {
        int id = practiceSetID(m_level);
        if (id <= 0 || !Mod::get()->getSettingValue<bool>("ask-difficulty")) {
            EditLevelLayer::onPlay(sender);
            return;
        }
        log::info("Practice Coach: asking difficulty for level {}", id);
        Ref<GJGameLevel> level = m_level;
        auto popup = DifficultyPopup::create(bridge::loadDifficulty(id), [level, id](Difficulty d) {
            log::info("Practice Coach: picked {}", difficultyName(d));
            auto session = bridge::loadSession(id, CoachSession::Role::Runs);
            bool changed = !session || session->difficulty != d;
            bridge::saveDifficulty(id, d);
            if (changed && bridge::hasOriginal(id)) {
                // Nerfed / Buffed change the level itself: rebuild it before you play
                auto res = bridge::buildPracticeSet(id, session ? session->sourceName : std::to_string(id), nullptr, d);
                if (res.ok) Notification::create(res.summary, NotificationIcon::Info, 4.f)->show();
                else {
                    log::warn("Practice Coach: rebuild failed: {}", res.message);
                    Notification::create(res.message, NotificationIcon::Warning)->show();
                }
            }
            // next frame, once the popup is gone
            Loader::get()->queueInMainThread([level] { launchLevel(level); });
        });
        if (popup) popup->show();
        else EditLevelLayer::onPlay(sender);
    }
};

// ------------------------------------------------------------------ playing

class $modify(CoachPlayLayer, PlayLayer) {
    struct Fields {
        // learning how you play (online levels and the Runs level)
        int recID = 0;
        Profile profile;
        bool record = false;
        float lastSampleX = -1000.f;
        Attempt attempt;
        bool attemptActive = false;
        int unsavedAttempts = 0;
        int newAttempts = 0;

        // coach (practice levels made by this mod)
        int sourceID = 0;
        std::optional<CoachSession> session;
        PracticeStats stats;
        Difficulty difficulty = Difficulty::Original;
        int current = 0;
        int streak = 0;          // clean runs in a row
        int itemDeaths = 0;
        int deathsSinceClean = 0;
        float slow = 1.f;        // your own slow-motion on top of the difficulty speed
        bool loop = true;
        bool pending = false;
        bool started = false;
        bool masteredSomething = false;
        bool planDone = false;
        bool switchOnReset = false; // finished the level on a drill: move on when you replay
        Ref<CheckpointObject> ourCheckpoint = nullptr; // checkpoint drills: the one the coach placed
        bool waitingCheckpoint = false;
        std::vector<Ref<StartPosObject>> levelStartPos;
        std::map<int, Ref<StartPosObject>> liveStartPos;
        StartPosObject* active = nullptr;
        CCLabelBMFont* title = nullptr;
        CCLabelBMFont* info = nullptr;
        CCLabelBMFont* detail = nullptr;
        CCLabelBMFont* loopLabel = nullptr;
        CCLabelBMFont* speedLabel = nullptr;
    };

    bool init(GJGameLevel* level, bool dontCreateObjects) {
        if (!PlayLayer::init(level, dontCreateObjects)) return false;
        auto f = m_fields.self();
        setGameSpeed(1.f); // speed is applied per frame now (see CoachBaseLayer::update)

        if (!m_isPlatformer && Mod::get()->getSettingValue<bool>("record")) {
            f->recID = bridge::recordingIDFor(level);
            if (f->recID > 0) {
                f->profile = bridge::loadProfile(f->recID);
                f->record = true;
            }
        }

        f->sourceID = m_isPlatformer ? 0 : coachSourceID(level);
        if (f->sourceID > 0) {
            auto role = bridge::isDrillsLevel(level) ? CoachSession::Role::Drills : CoachSession::Role::Runs;
            f->session = bridge::loadSession(f->sourceID, role);
            f->stats = bridge::loadStats(f->sourceID);
            f->difficulty = bridge::loadDifficulty(f->sourceID);
            f->loop = Mod::get()->getSettingValue<bool>("loop-default");
            if (f->session && !f->session->items.empty()) this->buildCoachUI();
            else f->session.reset();
        }
        return true;
    }

    // ---- coach UI

    bool coachActive() { return m_fields->session.has_value(); }

    CoachSession::Item const& item() { return m_fields->session->items[m_fields->current]; }

    float speedScale() {
        auto f = m_fields.self();
        return difficultyTimeScale(f->difficulty) * f->slow;
    }

    // game speed for this frame (applied in GJBaseGameLayer::update, so other mods' speed settings can't undo it)
    float coachSpeed() {
        return coachActive() ? this->speedScale() : 1.f;
    }

    // is the player practicing the current item right now?
    bool inThisItem() {
        auto f = m_fields.self();
        if (!coachActive()) return false;
        auto const& it = this->item();
        if (it.checkpoint) return f->ourCheckpoint != nullptr && m_isPracticeMode;
        return m_startPosObject == f->active;
    }

    void buildCoachUI() {
        auto f = m_fields.self();
        if (!m_uiLayer) return;
        auto win = CCDirector::sharedDirector()->getWinSize();
        float cx = win.width / 2, y = win.height - 32;

        auto menu = CCMenu::create();
        menu->setID("coach-menu"_spr);
        menu->setPosition({0, 0});
        m_uiLayer->addChild(menu, 100);

        auto arrow = [&](bool right, SEL_MenuHandler cb, float x) {
            auto spr = CCSprite::createWithSpriteFrameName("GJ_arrow_03_001.png");
            spr->setScale(.45f);
            if (right) spr->setFlipX(true);
            auto btn = CCMenuItemSpriteExtra::create(spr, this, cb);
            btn->setPosition({x, y - 8});
            menu->addChild(btn);
        };
        arrow(false, menu_selector(CoachPlayLayer::onPrevItem), cx - 165);
        arrow(true, menu_selector(CoachPlayLayer::onNextItem), cx + 165);

        auto label = [&](char const* font, float scale, float ly, ccColor3B color) {
            auto l = CCLabelBMFont::create("", font);
            l->setScale(scale);
            l->setColor(color);
            l->setPosition({cx, ly});
            m_uiLayer->addChild(l, 100);
            return l;
        };
        f->title = label("bigFont.fnt", .32f, y, {255, 255, 255});
        f->info = label("chatFont.fnt", .5f, y - 15, {255, 255, 255});
        f->detail = label("chatFont.fnt", .42f, y - 27, {255, 230, 140});

        auto textButton = [&](CCLabelBMFont*& out, SEL_MenuHandler cb, float x) {
            out = CCLabelBMFont::create("", "goldFont.fnt");
            out->setScale(.4f);
            auto btn = CCMenuItemSpriteExtra::create(out, this, cb);
            btn->setPosition({x, y - 42});
            menu->addChild(btn);
        };
        textButton(f->loopLabel, menu_selector(CoachPlayLayer::onToggleLoop), cx - 55);
        textButton(f->speedLabel, menu_selector(CoachPlayLayer::onSpeed), cx + 55);

        this->refreshCoachUI();
    }

    void refreshCoachUI() {
        auto f = m_fields.self();
        if (!coachActive() || !f->title) return;
        auto const& it = this->item();
        int n = static_cast<int>(f->session->items.size());
        f->title->setString(fmt::format("{}/{}  {}", f->current + 1, n, it.title).c_str());
        std::string speed = fmt::format("{}%", static_cast<int>(std::lround(this->speedScale() * 100)));
        f->info->setString(fmt::format("clean {}/{}   deaths {}   speed {} ({})", f->streak, it.goal, f->itemDeaths, speed,
                                       difficultyName(f->difficulty))
                               .c_str());
        f->detail->setString(it.detail.c_str());
        f->loopLabel->setString(f->loop ? "Loop: ON" : "Loop: OFF");
        f->speedLabel->setString(f->slow < 1.f ? fmt::format("Slow-mo {}%", static_cast<int>(std::lround(f->slow * 100))).c_str()
                                               : "Slow-mo: OFF");
        // keep the text buttons' hit boxes in sync with their text
        for (auto l : {f->loopLabel, f->speedLabel}) {
            if (auto btn = typeinfo_cast<CCMenuItemSpriteExtra*>(l->getParent())) {
                btn->setContentSize(l->getScaledContentSize());
                l->setPosition(btn->getContentSize() / 2);
            }
        }
    }

    void addObject(GameObject* object) {
        PlayLayer::addObject(object);
        // runs during PlayLayer::init, before we know if this is a coach level; levels have few start positions
        if (object && object->m_objectID == 31) m_fields->levelStartPos.emplace_back(static_cast<StartPosObject*>(object));
    }

    // Same steps GD uses in GJBaseGameLayer::createLiveStartPosObject.
    StartPosObject* buildLiveStartPos(CoachSession::Item const& e) {
        auto obj = static_cast<StartPosObject*>(GameObject::createWithKey(31));
        if (!obj) return nullptr;
        obj->firstSetup();
        obj->customSetup();
        obj->setStartPos({e.leadX, e.spawnY});
        auto st = obj->m_startSettings;
        if (!st) return nullptr;
        st->m_startMode = static_cast<int>(e.state.mode);
        st->m_startSpeed = static_cast<::Speed>(static_cast<int>(e.state.speed));
        st->m_startMini = e.state.mini;
        st->m_isFlipped = e.state.flipped;
        st->m_mirrorMode = e.state.mirrored;
        st->m_startDual = e.state.dual;
        st->m_disableStartPos = true;
        return obj;
    }

    StartPosObject* startPosFor(int index) {
        auto f = m_fields.self();
        auto const& e = f->session->items[index];
        // the start position in the level - if GD read it back with the state the coach expects
        for (auto& sp : f->levelStartPos) {
            if (std::abs(sp->getPositionX() - e.leadX) >= 4.f) continue;
            auto st = sp->m_startSettings;
            bool matches = st && st->m_startMode == static_cast<int>(e.state.mode) &&
                           static_cast<int>(st->m_startSpeed) == static_cast<int>(e.state.speed) &&
                           st->m_startMini == e.state.mini && st->m_isFlipped == e.state.flipped;
            if (matches) return sp;
            log::warn("Start position at x={} doesn't match the coach's saved state, building one instead", e.leadX);
        }
        if (auto it = f->liveStartPos.find(index); it != f->liveStartPos.end()) return it->second;
        auto live = this->buildLiveStartPos(e);
        if (live) f->liveStartPos[index] = live;
        return live;
    }

    void goToItem(int index) {
        auto f = m_fields.self();
        if (!coachActive()) return;
        int n = static_cast<int>(f->session->items.size());
        index = ((index % n) + n) % n;
        if (index != f->current) {
            f->streak = 0;
            f->itemDeaths = 0;
            f->deathsSinceClean = 0;
        }
        f->current = index;
        auto const& it = this->item();
        f->ourCheckpoint = nullptr;
        f->waitingCheckpoint = false;
        if (it.checkpoint) {
            // moving blocks / no known start: play up to it (practice mode), the coach sets a checkpoint there
            f->active = nullptr;
            if (!m_isPracticeMode) this->togglePracticeMode(true);
            this->removeAllCheckpoints();
            this->switchToStartPosObject(nullptr);
            Notification::create(fmt::format("Get to {} - the coach puts a checkpoint there and loops it", it.title),
                                 NotificationIcon::Info, 3.f)
                ->show();
            this->refreshCoachUI();
            return;
        }
        StartPosObject* sp = nullptr;
        if (!it.fullRun) {
            sp = this->startPosFor(index);
            if (!sp) {
                Notification::create("Couldn't set up this drill's start position", NotificationIcon::Error)->show();
                this->refreshCoachUI();
                return;
            }
        }
        f->active = sp;
        if (m_isPracticeMode) this->removeAllCheckpoints(); // otherwise a reset goes to a checkpoint
        this->switchToStartPosObject(sp);
        this->refreshCoachUI();
    }

    // never reset in the middle of the game's update loop: do it next frame
    void queueGoToItem(int index) {
        auto f = m_fields.self();
        if (f->pending) return;
        f->pending = true;
        Ref<PlayLayer> self = this;
        Loader::get()->queueInMainThread([self, index] {
            auto pl = static_cast<CoachPlayLayer*>(self.data());
            pl->m_fields->pending = false;
            if (PlayLayer::get() != self.data()) return; // level was closed meanwhile
            pl->goToItem(index);
        });
    }

    // back to the coach's checkpoint (drop any newer ones you placed)
    void queueLoopCheckpoint() {
        auto f = m_fields.self();
        if (f->pending) return;
        f->pending = true;
        Ref<PlayLayer> self = this;
        Loader::get()->queueInMainThread([self] {
            auto pl = static_cast<CoachPlayLayer*>(self.data());
            auto f = pl->m_fields.self();
            f->pending = false;
            if (PlayLayer::get() != self.data()) return;
            bool stillThere = false;
            for (auto cp : CCArrayExt<CheckpointObject*>(pl->m_checkpointArray)) stillThere |= cp == f->ourCheckpoint.data();
            if (!stillThere) {
                pl->goToItem(f->current);
                return;
            }
            while (pl->m_checkpointArray->count() > 0 &&
                   static_cast<CheckpointObject*>(pl->m_checkpointArray->lastObject()) != f->ourCheckpoint.data()) {
                pl->removeCheckpoint(false);
            }
            pl->resetLevel(); // practice mode: back to the last checkpoint = the coach's
        });
    }

    void onPrevItem(CCObject*) { this->queueGoToItem(m_fields->current - 1); }
    void onNextItem(CCObject*) { this->queueGoToItem(m_fields->current + 1); }
    void onToggleLoop(CCObject*) {
        m_fields->loop = !m_fields->loop;
        this->refreshCoachUI();
    }
    void onSpeed(CCObject*) {
        auto f = m_fields.self();
        f->slow = f->slow >= 1.f ? .85f : (f->slow > .8f ? .7f : (f->slow > .65f ? .55f : 1.f));
        this->refreshCoachUI();
    }

    // fromComplete: the run ended by finishing the level - don't reset during GD's level-complete screen
    void cleanRun(bool fromComplete = false) {
        auto f = m_fields.self();
        auto const& it = this->item();
        f->deathsSinceClean = 0;
        if (f->slow < 1.f) {
            // made it in slow motion: speed back up, it only counts at full speed
            f->slow = std::min(1.f, f->slow + .15f);
            if (f->slow > .97f) f->slow = 1.f;
                Notification::create(fmt::format("Nice! Speeding up to {}%", static_cast<int>(std::lround(this->speedScale() * 100))),
                                 NotificationIcon::Info)
                ->show();
            this->refreshCoachUI();
            if (!fromComplete) {
                if (it.checkpoint) this->queueLoopCheckpoint();
                else this->queueGoToItem(f->current);
            }
            return;
        }
        f->streak++;
        f->stats.at(it.srcStart, it.srcEnd).reps++;
        int next = f->current;
        if (f->streak >= it.goal) {
            bool last = f->current + 1 >= static_cast<int>(f->session->items.size());
            if (it.kind == DrillKind::Section || it.kind == DrillKind::Review) {
                f->stats.at(it.srcStart, it.srcEnd).mastered++;
                f->masteredSomething = true;
            }
            if (last) {
                f->planDone = true;
                Notification::create("Practice plan done! The coach will redesign it when you leave.", NotificationIcon::Success)->show();
            } else {
                Notification::create(fmt::format("Done: {} ({} clean in a row)", it.title, f->streak), NotificationIcon::Success)->show();
            }
            if (Mod::get()->getSettingValue<bool>("auto-advance") && !last) next = f->current + 1;
            else f->streak = 0;
        }
        if (it.checkpoint && next == f->current && !fromComplete) {
            this->refreshCoachUI();
            this->queueLoopCheckpoint();
            return;
        }
        if (fromComplete) {
            // pick it up from the next drill when you replay
            if (next != f->current) {
                f->current = next;
                f->streak = 0;
                f->itemDeaths = 0;
                f->switchOnReset = true;
            }
            this->refreshCoachUI();
            return;
        }
        this->refreshCoachUI();
        this->queueGoToItem(next);
    }

    // ---- learning

    void startAttempt() {
        auto f = m_fields.self();
        f->attempt = Attempt{};
        f->attempt.startX = m_player1->getPositionX();
        f->attempt.practice = m_isPracticeMode;
        f->attemptActive = true;
    }

    void endAttempt(Attempt::Result result) {
        auto f = m_fields.self();
        if (!f->attemptActive) return;
        f->attemptActive = false;
        if (!f->record) return;
        f->attempt.endX = m_player1->getPositionX();
        f->attempt.result = result;
        if (f->profile.levelLength <= 0) f->profile.levelLength = m_levelLength;
        f->profile.addAttempt(std::move(f->attempt));
        f->newAttempts++;
        if (++f->unsavedAttempts >= 10) {
            bridge::saveProfile(f->recID, f->profile);
            f->unsavedAttempts = 0;
        }
    }

    void onClick(bool down) {
        auto f = m_fields.self();
        if (!f->attemptActive || !m_player1 || f->attempt.clicks.size() >= Profile::MAX_CLICKS) return;
        f->attempt.clicks.emplace_back(m_player1->getPositionX(), down);
    }

    // ---- game hooks

    void postUpdate(float dt) {
        PlayLayer::postUpdate(dt);
        auto f = m_fields.self();
        if (!m_player1) return;

        if (coachActive() && !f->started) {
            f->started = true;
            if (Mod::get()->getSettingValue<bool>("auto-start-section")) this->queueGoToItem(0);
        }
        if (m_player1->m_isDead) return;
        float x = m_player1->getPositionX();
        if (!f->attemptActive) this->startAttempt();

        if (f->record && (x - f->lastSampleX >= 15.f || x < f->lastSampleX)) {
            f->lastSampleX = x;
            float y = m_player1->getPositionY();
            f->profile.rec.addSample(x, y, bridge::stateOf(this, m_player1));
            if (f->attemptActive && f->attempt.path.size() < 20000) f->attempt.path.emplace_back(x, y);
        }

        if (coachActive() && !f->pending) {
            auto const& it = this->item();
            if (it.checkpoint && m_isPracticeMode) {
                if (f->waitingCheckpoint) {
                    // GD placed it during its update: that's ours
                    f->waitingCheckpoint = false;
                    if (m_checkpointArray->count() > 0) {
                        f->ourCheckpoint = static_cast<CheckpointObject*>(m_checkpointArray->lastObject());
                        Notification::create("Checkpoint set: " + it.title, NotificationIcon::Success, 2.f)->show();
                        this->refreshCoachUI();
                    }
                } else if (!f->ourCheckpoint && x >= it.leadX && x <= it.leadX + 150) {
                    // you're really here, with every trigger in its real state: checkpoint, the same way
                    // GD's checkpoint button does it
                    this->removeAllCheckpoints();
                    m_tryPlaceCheckpoint = true; // what GD's checkpoint button does (PlayLayer::queueCheckpoint)
                    f->waitingCheckpoint = true;
                }
            }
            if (f->loop && this->inThisItem() && !it.fullRun && x >= it.endX) this->cleanRun();
        }
    }

    void resetLevel() {
        // a restart without dying (or finishing) doesn't count as an attempt
        m_fields->attemptActive = false;
        PlayLayer::resetLevel();
        if (m_fields->switchOnReset) {
            m_fields->switchOnReset = false;
            this->queueGoToItem(m_fields->current);
        }
    }

    void levelComplete() {
        this->endAttempt(Attempt::Completed);
        PlayLayer::levelComplete();
        if (coachActive() && this->inThisItem()) this->cleanRun(true);
    }

    void destroyPlayer(PlayerObject* player, GameObject* object) {
        bool wasDead = player && player->m_isDead;
        PlayLayer::destroyPlayer(player, object);
        // GD "kills" you with an invisible spike at the start to detect cheats - ignore that one
        if (!player || object == m_anticheatSpike || wasDead || !player->m_isDead || player != m_player1) return;

        auto f = m_fields.self();
        float x = player->getPositionX();
        if (f->record) {
            f->profile.rec.addDeath(x);
            // what killed you (Nerfed removes the ones that get you most)
            if (object) f->profile.addKiller(object->getPositionX(), object->getPositionY());
        }
        this->endAttempt(Attempt::Died);

        if (coachActive()) {
            auto const& it = this->item();
            if (this->inThisItem() && x >= it.leadX - 30 && x <= it.endX + 30) {
                f->streak = 0;
                f->itemDeaths++;
                f->deathsSinceClean++;
                f->stats.at(it.srcStart, it.srcEnd).deaths++;
                int slowAfter = static_cast<int>(Mod::get()->getSettingValue<int64_t>("slow-after"));
                if (Mod::get()->getSettingValue<bool>("auto-slow") && f->difficulty != Difficulty::Buffed &&
                    f->deathsSinceClean >= slowAfter && f->slow > .6f) {
                    f->slow = std::max(.55f, f->slow - .15f);
                    f->deathsSinceClean = 0;
                                Notification::create(fmt::format("Slowing down to {}% - get it clean, then speed back up",
                                                     static_cast<int>(std::lround(this->speedScale() * 100))),
                                         NotificationIcon::Info)
                        ->show();
                }
                this->refreshCoachUI();
            }
        }
    }

    void saveEverything() {
        auto f = m_fields.self();
        if (f->record && f->recID > 0) bridge::saveProfile(f->recID, f->profile);
        if (f->sourceID > 0) bridge::saveStats(f->sourceID, f->stats);
    }

    void onQuit() {
        auto f = m_fields.self();
        this->saveEverything();
        setGameSpeed(1.f);
        // redesign the practice set from what changed: mastered sections drop out, new problem spots come in
        int id = f->sourceID > 0 ? f->sourceID : 0;
        if (id <= 0 && f->recID > 0 && f->newAttempts >= 5 && bridge::findPracticeLevel(f->recID, CoachSession::Role::Runs)) {
            id = f->recID; // played the real level: its practice set can learn from that
        }
        bool worth = f->masteredSomething || f->planDone || f->newAttempts >= 5;
        if (id > 0 && worth && Mod::get()->getSettingValue<bool>("auto-redesign") && bridge::hasOriginal(id)) {
            Difficulty d = bridge::loadDifficulty(id);
            std::string name = f->session ? f->session->sourceName : "";
            if (name.empty()) {
                if (auto s = bridge::loadSession(id, CoachSession::Role::Runs)) name = s->sourceName;
            }
            Loader::get()->queueInMainThread([id, d, name] {
                auto res = bridge::buildPracticeSet(id, name.empty() ? std::to_string(id) : name, nullptr, d);
                if (res.ok) Notification::create("Coach redesigned your practice set: " + res.summary, NotificationIcon::Success)->show();
            });
        }
        PlayLayer::onQuit();
    }

    void onExit() {
        // leaving by any other route (closing the game, other mods) - still keep what was learned
        this->saveEverything();
        setGameSpeed(1.f);
        PlayLayer::onExit();
    }
};

// clicks, for "how you move": GD routes every jump press/release through here
class $modify(CoachBaseLayer, GJBaseGameLayer) {
    // Nerfed 80% / Buffed 110% / slow-mo: scale the game's own time step (the music keeps its pace)
    void update(float dt) {
        auto pl = PlayLayer::get();
        if (pl && static_cast<GJBaseGameLayer*>(pl) == this) dt *= static_cast<CoachPlayLayer*>(pl)->coachSpeed();
        GJBaseGameLayer::update(dt);
    }

    void handleButton(bool down, int button, bool isPlayer1) {
        GJBaseGameLayer::handleButton(down, button, isPlayer1);
        if (button != 1 || !isPlayer1) return; // 1 = jump
        auto pl = PlayLayer::get();
        if (pl && static_cast<GJBaseGameLayer*>(pl) == this) static_cast<CoachPlayLayer*>(pl)->onClick(down);
    }
};

// ------------------------------------------------------------------ pause menu: report

class $modify(CoachPauseLayer, PauseLayer) {
    void customSetup() {
        PauseLayer::customSetup();
        auto pl = PlayLayer::get();
        if (!pl) return;
        int id = bridge::recordingIDFor(pl->m_level);
        if (id <= 0) id = coachSourceID(pl->m_level);
        if (id <= 0) return;
        auto win = CCDirector::sharedDirector()->getWinSize();
        auto menu = CCMenu::create();
        menu->setID("coach-report-menu"_spr);
        menu->setPosition({45, win.height / 2 - 80});
        auto spr = ButtonSprite::create("Coach\nreport", "goldFont.fnt", "GJ_button_04.png", .5f);
        auto btn = CCMenuItemSpriteExtra::create(spr, this, menu_selector(CoachPauseLayer::onCoachReport));
        btn->setTag(id);
        menu->addChild(btn);
        this->addChild(menu, 10);
    }

    void onCoachReport(CCObject* sender) {
        // save what was learned so far so the report is up to date
        if (auto pl = PlayLayer::get()) static_cast<CoachPlayLayer*>(pl)->saveEverything();
        if (auto popup = CoachReportPopup::create(static_cast<CCNode*>(sender)->getTag())) popup->show();
    }
};
