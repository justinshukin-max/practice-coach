// "Coach Report": how far you get, where you die, what the coach noticed about your timing.
#pragma once

#include <Geode/Geode.hpp>
#include <Geode/ui/Popup.hpp>

class CoachReportPopup : public geode::Popup {
public:
    static CoachReportPopup* create(int levelID);

protected:
    bool init(int levelID);
};
