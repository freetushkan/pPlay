//
// Created by cpasjuste on 03/12/18.
//

#ifndef PPLAY_FILERITEM_H
#define PPLAY_FILERITEM_H

#include "cross2d/skeleton/sfml/RectangleShape.hpp"
#include "media_file.h"
#include "clip_rect.h"
#include "highlight.h"
#include "icon_sprite.h"

class Main;

class FilerItem : public c2d::Rectangle {

public:

    FilerItem(Main *main, const c2d::FloatRect &rect, const MediaFile &file = {});

    // its icon in lists
    static std::string iconOf(const MediaFile &file);

    void setFile(const MediaFile &file);

    void onUpdate() override;

    void onDraw(c2d::Transform &transform, bool draw = true) override;

private:

    // skin file, "" for none
    void setIcon(const std::string &name);

    void setColor(const c2d::Color &color);

    // the file state color
    c2d::Color color();

    Main *main;
    MediaFile file;

    c2d::C2DClock updateClock;

    c2d::Color lastAccent;

    c2d::Text *textTitle;
    // duration / folder affordance and, separately, the size at the far right
    c2d::Text *info;
    c2d::Text *sizeInfo;
    // watched: ✓ here (watch later) or on TorrServer, ✓✓ both
    c2d::Text *check;
    c2d::Text *check2;
    float textX = 0, textWidth = 0;
    pplay::IconSprite *icon;
    // a P2Play torrent's active native session: small green dot over the folder icon
    c2d::RectangleShape *activeDot = nullptr;
    unsigned int activeLibraryGeneration = 0;
    c2d::C2DClock activeCheckClock;
    // saved copies inside / being saved (network rows): a floppy / a progress ring
    pplay::IconSprite *savedMark;
    // shown left of x: its width with the gap, 0 if none
    float updateSavedMark(float right);
    c2d::Rectangle *clip;
    pplay::FadeEdge *fade;
    void updateWatched();

    // the watched part (watch later / TorrServer position), up to watchedWidth
    c2d::RectangleShape *watchedTrack;
    float watchedWidth = 0;
    float iconSize = 0;

    bool lastFullscreen = false;
    // the playing file icon shows the pause
    bool shownPaused = false;
    // its stream url and player key (from its path, made once)
    std::string streamUrl, playKey;

    bool isPlaying() const;
    // the TorrServer marks shown: from this answer
    unsigned int viewedGeneration = 0;
    unsigned int p2playProgressGeneration = 0;
    double p2playProgressPosition = 0, p2playProgressDuration = 0;
    bool p2playProgressAvailable = false, p2playProgressViewed = false;
    c2d::C2DClock p2playProgressClock;
    unsigned int savedGeneration = 0;
    // a directory: its watched mark
    unsigned int folderGeneration = 0;
    c2d::C2DClock folderClock;

public:

    // the selection highlight over this row (its fade matches it), nullptr otherwise
    Highlight *highlight = nullptr;
};

#endif //PPLAY_FILERITEM_H
