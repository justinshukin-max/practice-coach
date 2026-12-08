// Practice Coach
//  1. "Coach" button in My Levels (Create menu) and on any online level's page -> paste ID -> practice level
//  2. While you play any online level the mod remembers where you die and where you were (for exact start positions)
//  3. In a practice level it made, an on-screen coach lets you jump between sections, loops the
//     current section, and counts clean runs until you've got it.
#include "CoachPopup.hpp"
#include "GameBridge.hpp"

#include <Geode/Geode.hpp>
#include <Geode/modify/LevelBrowserLayer.hpp>
#include <Geode/modify/LevelInfoLayer.hpp>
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

// ------------------------------------------------------------------ playing

class $modify(CoachPlayLayer, PlayLayer) {
    struct Fields {
        // recording (any online level, and practice copies of it)
        int recID = 0;
        Recording rec;
        float lastSampleX = -1000.f;
        int unsavedDeaths = 0;
        bool recordEnabled = false;

        // coach (only in practice levels made by this mod)
        std::optional<CoachSession> session;
        int current = 0;          // index into session->sections
        int streak = 0;           // clean runs in a row
        int sectionDeaths = 0;
        bool loop = true;
        bool pending = false;     // a reset is queued
        bool started = false;
        std::vector<Ref<StartPosObject>> levelStartPos; // start positions in the level itself
        std::map<int, Ref<StartPosObject>> liveStartPos; // ones the coach had to build (fallback)
        StartPosObject* active = nullptr;                // start position of the section being practiced
        CCLabelBMFont* label = nullptr;
        CCLabelBMFont* loopLabel = nullptr;
    };

    bool init(GJGameLevel* level, bool dontCreateObjects) {
        if (!PlayLayer::init(level, dontCreateObjects)) return false;
        auto f = m_fields.self();

        if (!m_isPlatformer && Mod::get()->getSettingValue<bool>("record")) {
            f->recID = bridge::recordingIDFor(level);
            if (f->recID > 0) {
                f->rec = bridge::loadRecording(f->recID);
                f->recordEnabled = true;
            }
        }

        if (level && level->m_levelType == GJLevelType::Editor && !m_isPlatformer) {
            f->session = bridge::loadSession(level->m_originalLevel.value());
            if (f->session) {
                f->loop = Mod::get()->getSettingValue<bool>("loop-default");
                this->buildCoachUI();
            }
        }
        return true;
    }

    // ---- coach UI

    void buildCoachUI() {
        auto f = m_fields.self();
        if (!m_uiLayer) return;
        auto winSize = CCDirector::sharedDirector()->getWinSize();
        float y = winSize.height - 38;

        auto menu = CCMenu::create();
        menu->setID("coach-menu"_spr);
        menu->setPosition({0, 0});
        m_uiLayer->addChild(menu, 100);

        auto arrow = [&](bool right, SEL_MenuHandler cb, float x) {
            auto spr = CCSprite::createWithSpriteFrameName("GJ_arrow_03_001.png");
            spr->setScale(.45f);
            if (right) spr->setFlipX(true);
            auto btn = CCMenuItemSpriteExtra::create(spr, this, cb);
            btn->setPosition({x, y});
            menu->addChild(btn);
        };
        arrow(false, menu_selector(CoachPlayLayer::onPrevSection), winSize.width / 2 - 125);
        arrow(true, menu_selector(CoachPlayLayer::onNextSection), winSize.width / 2 + 125);

        f->label = CCLabelBMFont::create("", "bigFont.fnt");
        f->label->setScale(.32f);
        f->label->setPosition({winSize.width / 2, y});
        f->label->setOpacity(220);
        m_uiLayer->addChild(f->label, 100);

        f->loopLabel = CCLabelBMFont::create("", "goldFont.fnt");
        f->loopLabel->setScale(.45f);
        auto loopBtn = CCMenuItemSpriteExtra::create(f->loopLabel, this, menu_selector(CoachPlayLayer::onToggleLoop));
        loopBtn->setPosition({winSize.width / 2, y - 16});
        menu->addChild(loopBtn);

        this->refreshCoachUI();
    }

    void refreshCoachUI() {
        auto f = m_fields.self();
        if (!f->session || !f->label) return;
        auto const& secs = f->session->sections;
        auto const& s = secs[f->current];
        int goal = static_cast<int>(Mod::get()->getSettingValue<int64_t>("reps-goal"));
        f->label->setString(fmt::format("Section {}/{} (hardest #{})   clean {}/{}   deaths {}", f->current + 1, secs.size(),
                                        s.rank, f->streak, goal, f->sectionDeaths)
                                .c_str());
        f->loopLabel->setString(f->loop ? "Loop: ON" : "Loop: OFF");
        // CCMenuItemSpriteExtra sizes itself from its sprite once; keep the hit box in sync with the text
        if (auto btn = typeinfo_cast<CCMenuItemSpriteExtra*>(f->loopLabel->getParent())) {
            btn->setContentSize(f->loopLabel->getScaledContentSize());
            f->loopLabel->setPosition(btn->getContentSize() / 2);
        }
    }

    void addObject(GameObject* object) {
        PlayLayer::addObject(object);
        // runs during PlayLayer::init (before we know whether this is a coach level), so keep them all;
        // levels have few start positions so this costs nothing
        if (object && object->m_objectID == 31) {
            m_fields->levelStartPos.emplace_back(static_cast<StartPosObject*>(object));
        }
    }

    // Same steps GD uses in GJBaseGameLayer::createLiveStartPosObject.
    StartPosObject* buildLiveStartPos(CoachSession::Entry const& e) {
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
        auto const& e = f->session->sections[index];
        // 1) the start position this mod put into the level - but only if GD read it back with the
        //    state the coach expects (guards against a format mismatch)
        for (auto& sp : f->levelStartPos) {
            if (std::abs(sp->getPositionX() - e.leadX) >= 4.f) continue;
            auto st = sp->m_startSettings;
            bool matches = st && st->m_startMode == static_cast<int>(e.state.mode) &&
                           static_cast<int>(st->m_startSpeed) == static_cast<int>(e.state.speed) &&
                           st->m_startMini == e.state.mini && st->m_isFlipped == e.state.flipped;
            if (matches) return sp;
            log::warn("Level start position at x={} doesn't match the coach's saved state, building one instead", e.leadX);
        }
        // 2) fallback: build one from what the coach saved
        if (auto it = f->liveStartPos.find(index); it != f->liveStartPos.end()) return it->second;
        auto live = this->buildLiveStartPos(e);
        if (live) f->liveStartPos[index] = live;
        return live;
    }

    void goToSection(int index) {
        auto f = m_fields.self();
        if (!f->session || f->session->sections.empty()) return;
        int n = static_cast<int>(f->session->sections.size());
        index = ((index % n) + n) % n;
        bool changed = index != f->current;
        f->current = index;
        if (changed) {
            f->streak = 0;
            f->sectionDeaths = 0;
        }
        auto sp = this->startPosFor(index);
        if (!sp) {
            Notification::create("Couldn't set up this section's start position", NotificationIcon::Error)->show();
            this->refreshCoachUI();
            return;
        }
        f->active = sp;
        // in practice mode a reset would go back to the last checkpoint instead of the section start
        if (m_isPracticeMode) this->removeAllCheckpoints();
        this->switchToStartPosObject(sp);
        this->refreshCoachUI();
    }

    // never reset in the middle of the game's update loop: do it next frame
    void queueGoToSection(int index) {
        auto f = m_fields.self();
        if (f->pending) return;
        f->pending = true;
        Ref<PlayLayer> self = this;
        Loader::get()->queueInMainThread([self, index] {
            auto pl = static_cast<CoachPlayLayer*>(self.data());
            pl->m_fields->pending = false;
            if (PlayLayer::get() != self.data()) return; // level was closed meanwhile
            pl->goToSection(index);
        });
    }

    void onPrevSection(CCObject*) {
        this->queueGoToSection(m_fields->current - 1);
    }
    void onNextSection(CCObject*) {
        this->queueGoToSection(m_fields->current + 1);
    }
    void onToggleLoop(CCObject*) {
        m_fields->loop = !m_fields->loop;
        this->refreshCoachUI();
    }

    // ---- game hooks

    void postUpdate(float dt) {
        PlayLayer::postUpdate(dt);
        auto f = m_fields.self();
        if (!m_player1) return;

        if (f->session && !f->started) {
            f->started = true;
            if (Mod::get()->getSettingValue<bool>("auto-start-section")) this->queueGoToSection(0);
        }

        if (m_player1->m_isDead) return;
        float x = m_player1->getPositionX();

        if (f->recordEnabled && (x - f->lastSampleX >= 15.f || x < f->lastSampleX)) {
            f->lastSampleX = x;
            f->rec.addSample(x, m_player1->getPositionY(), bridge::stateOf(this, m_player1));
        }

        if (f->session && f->loop && !f->pending) {
            auto const& s = f->session->sections[f->current];
            bool inThisSection = m_startPosObject && m_startPosObject == f->active;
            if (inThisSection && x >= s.endX) {
                f->streak++;
                int goal = static_cast<int>(Mod::get()->getSettingValue<int64_t>("reps-goal"));
                int next = f->current;
                if (f->streak >= goal) {
                    bool last = f->current + 1 >= static_cast<int>(f->session->sections.size());
                    Notification::create(last ? fmt::format("Section {} done! That was the last one.", f->current + 1)
                                              : fmt::format("Section {} done! {} clean runs in a row.", f->current + 1, f->streak),
                                         NotificationIcon::Success)
                        ->show();
                    if (Mod::get()->getSettingValue<bool>("auto-advance") && !last) next = f->current + 1;
                    else f->streak = 0;
                }
                this->refreshCoachUI();
                this->queueGoToSection(next);
            }
        }
    }

    void destroyPlayer(PlayerObject* player, GameObject* object) {
        bool wasDead = player && player->m_isDead;
        PlayLayer::destroyPlayer(player, object);
        // GD "kills" you with an invisible spike at the start to detect cheats - ignore that one
        if (!player || object == m_anticheatSpike || wasDead || !player->m_isDead) return;

        auto f = m_fields.self();
        float x = player->getPositionX();
        if (f->recordEnabled && player == m_player1) {
            f->rec.addDeath(x);
            if (++f->unsavedDeaths >= 10) {
                bridge::saveRecording(f->recID, f->rec);
                f->unsavedDeaths = 0;
            }
        }
        if (f->session) {
            auto const& s = f->session->sections[f->current];
            if (x >= s.leadX - 30 && x <= s.endX + 30) {
                f->streak = 0;
                f->sectionDeaths++;
                this->refreshCoachUI();
            }
        }
    }

    void onQuit() {
        auto f = m_fields.self();
        if (f->recordEnabled) {
            f->rec.attempts += m_attempts;
            bridge::saveRecording(f->recID, f->rec);
        }
        PlayLayer::onQuit();
    }
};
