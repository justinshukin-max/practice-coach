// Asked when you press Play on a practice level: Original, Nerfed or Buffed practice.
#pragma once

#include "core/Core.hpp"

#include <Geode/Geode.hpp>
#include <Geode/ui/Popup.hpp>
#include <functional>

class DifficultyPopup : public geode::Popup {
public:
    using Callback = std::function<void(pcoach::Difficulty)>;
    static DifficultyPopup* create(pcoach::Difficulty current, Callback callback);

protected:
    bool init(pcoach::Difficulty current, Callback callback);
    void onPick(cocos2d::CCObject* sender);
    Callback m_callback;
};
