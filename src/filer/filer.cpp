//
// Created by cpasjuste on 12/04/18.
//

#include <algorithm>
#include <cmath>
#include <map>
#include <set>
#include <sstream>
#include "main.h"
#include "paths.h"
#include "filer.h"
#include "external_tracks.h"
#include "history.h"
#include "folder_marks.h"
#include "round_rect.h"
#include "utility.h"
#include "torrserve.h"
#include "p2play.h"
#include "p2play_list_ui.h"
#include "saved.h"
#include "pplay_config.h"
#include "platform.h"
#include "offline.h"
#include "playlists.h"
#include "keyboard.h"
#include "encodings.h"
#include "details_view.h"
#include "media_probe.h"
#include "input_map.h"
#include "poster_cache.h"
#include "pointer_transform.h"

#define ITEM_HEIGHT 30

using namespace c2d;

Filer::Filer(Main *m, const std::string &path, const c2d::FloatRect &rect) : Rectangle(m->getScaled(rect)) {

    main = m;

    mutex = new C2DMutex();

    Filer::setSize(main->getSize().x, main->getScaling().y);
    Vector2f size;
    size = {rect.width, rect.height - (16 * m->getScaling().y)};
    float panelWidth = size.x * 0.4f;
    listWidth = size.x - panelWidth;
    const float inset = 8 * m->getScaling().y;
    float crumbHeight = std::round(44 * m->getScaling().y);
    auto *listCard = new RoundRect({listWidth - 2 * inset, rect.height - crumbHeight - inset},
                                      13 * m->getScaling().y);
    listCard->setPosition(inset, crumbHeight);
    listCard->setFillColor(COLOR_SURFACE);
    Filer::add(listCard);

    auto *detailsCard = new RoundRect({panelWidth - 2 * inset, rect.height - crumbHeight - inset},
                                      13 * m->getScaling().y);
    detailsCard->setPosition(listWidth + inset, crumbHeight);
    detailsCard->setFillColor(COLOR_SURFACE);
    Filer::add(detailsCard);

    details = new DetailsView(main, {listWidth, crumbHeight, panelWidth, size.y - crumbHeight});
    probe = new MediaProbe();
    Filer::add(details);

#ifdef __ANDROID__
    const auto safe = pplay::Platform::safeSideInsets(
            main->getConfig()->getOption(OPT_ANDROID_SAFE_MARGIN_LEFT)->getFloat(),
            main->getConfig()->getOption(OPT_ANDROID_SAFE_MARGIN_RIGHT)->getFloat());
    safeLeft = safe.x;
    safeRight = safe.y;
#endif
    // Leave only a small gap for the status chip; its exact left edge is tracked live below.
    crumbsWidth = size.x - safeLeft - safeRight - 32 * m->getScaling().x;
    crumbs = new Breadcrumb(main, {safeLeft + 16 * m->getScaling().x, 0, crumbsWidth, crumbHeight});
    Filer::add(crumbs);
    float padTop = std::round(12 * m->getScaling().y);
    size.y -= crumbHeight + padTop;

    float rowWidth = listWidth - 2 * inset;
    list = new pplay::ClipRect({inset, crumbHeight + padTop, rowWidth, size.y});
    Filer::add(list);

    item_height = (float) ITEM_HEIGHT * m->getScaling().y;
    item_max = (int) (size.y / item_height);
    if (((float) item_max * item_height) < size.y) {
        item_height = size.y / (float) item_max;
    }
    highlight = new Highlight({rowWidth, item_height}, Highlight::CursorPosition::Left);
    list->add(highlight);

    scrollBar = new RectangleShape(Vector2f{std::max(2.0f, 3 * m->getScaling().x), 1});
    scrollBar->setPosition(inset + rowWidth - (12 * m->getScaling().x - inset), list->getPosition().y);
    scrollBar->setVisibility(Visibility::Hidden);
    Filer::add(scrollBar);

    for (int i = 0; i < item_max + 2; i++) {
        items.emplace_back(new FilerItem(main, {0, item_height * (float) (i - 1), rowWidth, item_height}));
        list->add(items.back());
    }

    cover = new RectangleShape({rect.width, rect.height});
    cover->setFillColor(COLOR_BG);
    cover->setLayer(100);
    cover->setVisibility(Visibility::Hidden);
    Filer::add(cover);
}

void Filer::setVisibility(Visibility visibility, bool tweenPlay) {
    if (!tweenPlay) {
        fadeDirection = 0;
        cover->setVisibility(Visibility::Hidden);
        Rectangle::setVisibility(visibility, false);
        return;
    }
    if (visibility == Visibility::Visible) {
        // from the background (or where a fade out was)
        if (!isVisible()) {
            coverAlpha = 255;
        }
        Rectangle::setVisibility(Visibility::Visible, false);
        fadeDirection = -1;
    } else {
        if (!isVisible()) {
            return;
        }
        fadeDirection = 1;
    }
    cover->setFillColor({COLOR_BG.r, COLOR_BG.g, COLOR_BG.b, (uint8_t) coverAlpha});
    cover->setVisibility(Visibility::Visible);
    fadeClock.restart();
}

void Filer::copyStateFrom(const Filer &other) {
    if (this == &other) {
        return;
    }

    other.mutex->lock();
    path = other.path;
    files = other.files;
    folderCovers = other.folderCovers;
    item_index = other.item_index;
    top = other.top;
    scrollOffset = item_height * (other.item_height > 0 ? other.scrollOffset / other.item_height : 0.0f);
    item_index_prev = other.item_index_prev;
    path_prev = other.path_prev;
    picking = other.picking;
    pickExtensions = other.pickExtensions;
    pickCallback = other.pickCallback;
    pickPrevPath = other.pickPrevPath;
    pickPrevSelection = other.pickPrevSelection;
    pickPrevIndexHistory = other.pickPrevIndexHistory;
    pickPrevPathHistory = other.pickPrevPathHistory;
    dirty = other.dirty;
    playerWasFullscreen = other.playerWasFullscreen;
    playlistGeneration = other.playlistGeneration;
    torrentsGeneration = other.torrentsGeneration;
    durationsGeneration = other.durationsGeneration;
    fadeDirection = other.fadeDirection;
    coverAlpha = other.coverAlpha;
    const bool detailsFocused = other.details->isFocused();
    other.mutex->unlock();

    const int maxTop = std::max(0, (int) files.size() - item_max);
    top = std::max(0, std::min(top, maxTop));
    details->setPicking(picking);
    details->setFocused(detailsFocused);
    auto coverIt = folderCovers.find(path);
    details->setFolderCover(coverIt == folderCovers.end() ? "" : coverIt->second);
    crumbs->setPath(path);
    cover->setFillColor({COLOR_BG.r, COLOR_BG.g, COLOR_BG.b, (uint8_t) coverAlpha});
    cover->setVisibility(fadeDirection != 0 ? Visibility::Visible : Visibility::Hidden);
    setSelection(item_index);
    queueDurations();
}

void Filer::setMediaInfo(const MediaFile &target, const MediaInfo &mediaInfo) {
    mutex->lock();
    for (size_t i = 0; i < files.size(); i++) {
        if (files[i].path == target.path) {
            files[i].mediaInfo = mediaInfo;
            dirty = true;
            break;
        }
    }
    mutex->unlock();
}

void Filer::requestMediaProbe(const MediaFile &file) {
    auto *io = pplay::Io::get();
    if (probe != nullptr && (io == nullptr || io->getDeviceType(file.path) != pplay::Io::DeviceType::P2Play)
        && file.mediaInfo.duration <= 0) {
        probe->requestDuration(file);
    }
}

long Filer::mediaDuration(const std::string &targetPath) const {
    long duration = 0;
    mutex->lock();
    for (const auto &file : files) {
        if (file.path == targetPath) { duration = file.mediaInfo.duration; break; }
    }
    mutex->unlock();
    return duration;
}

void Filer::setSelection(int index) {
    mutex->lock();
    int count = (int) files.size();
    item_index = count > 0 ? std::max(0, std::min(index, count - 1)) : 0;
    index = item_index;
    // the selection kept in view, a row at a time scrolled smoothly
    int first = top;
    if (index < first) {
        first = index;
    } else if (index >= first + item_max) {
        first = index - item_max + 1;
    }
    first = std::max(0, std::min(first, count - item_max));
    if (std::abs(first - top) == 1) {
        scrollOffset = std::max(-item_height, std::min(item_height, scrollOffset + (float) (first - top) * item_height));
    } else if (first != top) {
        scrollOffset = 0;
    }
    top = first;

    for (int i = 0; i < (int) items.size(); i++) {
        int fileIndex = top - 1 + i;
        if (fileIndex < 0 || fileIndex >= count) {
            items[i]->setVisibility(Visibility::Hidden);
            continue;
        }
        const MediaFile &file = files[fileIndex];
        items[i]->setFile(file);
        items[i]->setVisibility(Visibility::Visible);
        if (fileIndex == item_index) {
            if (file.type == Io::Type::Directory) {
                pplay::P2Play::rememberCatalogListNameFromPath(file.path, file.name);
            }
            pplay::Utility::log(pplay::Utility::LogLevel::Info,
                                "Filer: selection commit index=" + std::to_string(fileIndex) +
                                " name=" + file.name + " path=" + file.path +
                                " type=" + std::to_string((int) file.type));
            details->setFile(file);
            auto *io = pplay::Io::get();
            const bool p2playFile = io != nullptr &&
                io->getDeviceType(file.path) == pplay::Io::DeviceType::P2Play;
            if (!p2playFile &&
                (main->getConfig()->getOption(OPT_MEDIA_PROBE)->getInteger() != 0 || details->isFocused())) {
                probe->request(file);
            }
        }
    }
    highlight->tweenTo({0, (float) (item_index - top) * item_height});
    highlight->setVisibility(files.empty() ? Visibility::Hidden : Visibility::Visible);
    mutex->unlock();
    placeItems();

    MediaFile selected = getSelection();
    pplay::Utility::log(pplay::Utility::LogLevel::Debug,
                        "Filer::setSelection finished index=" + std::to_string(item_index) + " path=" + path
                                + " selectedName=" + selected.name + " selectedPath=" + selected.path
                                + " selectedType=" + std::to_string((int) selected.type));
    main->syncLastLocation();
}

void Filer::scrollList(float delta) {
    if (delta == 0.0f) {
        return;
    }

    // A drag can deliver many pointer updates per frame. Keep that path limited to
    // the visible rows: setSelection() also probes media, updates Details and saves
    // the configuration, all of which should happen once after the finger is lifted.
    mutex->lock();
    const int count = (int) files.size();
    if (count <= 0) {
        item_index = 0;
        top = 0;
        scrollOffset = 0.0f;
        mutex->unlock();
        placeItems();
        return;
    }

    const int maxTop = std::max(0, count - item_max);
    scrollOffset += delta;

    // Move the first visible file whenever the finger has crossed a full row.
    while (scrollOffset <= -item_height && top < maxTop) {
        top++;
        scrollOffset += item_height;
    }
    while (scrollOffset >= item_height && top > 0) {
        top--;
        scrollOffset -= item_height;
    }

    // Do not allow blank space to be dragged beyond either end of the list.
    if (top == 0 && scrollOffset > 0.0f) {
        scrollOffset = 0.0f;
    }
    if (top == maxTop && scrollOffset < 0.0f) {
        scrollOffset = 0.0f;
    }

    const int row = std::max(0, std::min(pointerStartRow, item_max - 1));
    item_index = std::max(0, std::min(count - 1, top + row));

    // Rebind only the visible rows while dragging. The details panel and media probe
    // remain on the previous selection until PointerUp commits the new one.
    for (int i = 0; i < (int) items.size(); i++) {
        const int fileIndex = top - 1 + i;
        if (fileIndex < 0 || fileIndex >= count) {
            items[i]->setVisibility(Visibility::Hidden);
            continue;
        }
        items[i]->setFile(files[fileIndex]);
        items[i]->setVisibility(Visibility::Visible);
    }
    highlight->tweenTo({0, (float) (item_index - top) * item_height});
    highlight->setVisibility(Visibility::Visible);
    mutex->unlock();

    placeItems();
}

void Filer::placeItems() {
    for (int i = 0; i < (int) items.size(); i++) {
        items[i]->setPosition(0, std::round((float) (i - 1) * item_height + scrollOffset));
        items[i]->highlight = highlight;
    }
    mutex->lock();
    int count = (int) files.size();
    mutex->unlock();
    if (count <= item_max) {
        scrollBar->setVisibility(Visibility::Hidden);
        return;
    }
    float viewHeight = list->getSize().y;
    float barHeight = std::max(viewHeight * (float) item_max / (float) count, 24 * main->getScaling().y);
    float shown = std::max(0.0f, std::min(1.0f, ((float) top - scrollOffset / item_height) / (float) (count - item_max)));
    scrollBar->setSize(scrollBar->getSize().x, std::round(barHeight));
    scrollBar->setPosition(scrollBar->getPosition().x, std::round(list->getPosition().y + (viewHeight - barHeight) * shown));
    scrollBar->setVisibility(Visibility::Visible);
}

MediaFile Filer::getSelection() const {
    mutex->lock();
    if (!files.empty() && files.size() > (unsigned int) item_index) {
        MediaFile file = files[item_index];
        mutex->unlock();
        return file;
    }
    mutex->unlock();
    return {};
}

std::vector<MediaFile> Filer::getFilesSnapshot() const {
    mutex->lock();
    std::vector<MediaFile> _files = files;
    std::vector<MediaFile> snapshot;
    for (auto &file: _files) {
        if (file.type == Io::Type::File) {
            snapshot.emplace_back(file);
        }
    }
    mutex->unlock();
    return snapshot;
}

bool Filer::selectByPath(const std::string &targetPath) {
    if (targetPath.empty()) {
        return false;
    }
    mutex->lock();
    for (size_t i = 0; i < files.size(); i++) {
        if (files[i].path == targetPath) {
            mutex->unlock();
            setSelection((int) i);
            return true;
        }
    }
    mutex->unlock();
    return false;
}

bool Filer::onInput(c2d::Input::Player *players) {
    if (main->getMenuMain()->isMenuVisible() || main->getPlayer()->isFullscreen()) {
        return false;
    }

    mutex->lock();
    size_t filesSize = files.size();
    mutex->unlock();

    unsigned int keys = players[0].buttons;
    pplay::Utility::log(pplay::Utility::LogLevel::Debug, "Filer::onInput keys=" + pplay::Utility::getKeysString(keys));

    using Action = DetailsView::Action;
    Player *player = main->getPlayer();
    const pplay::PointerTransform filerPointer = pplay::PointerTransform::fromParent(players[0].touch).child(*this);
    if (keys & Input::Touch) {
        Vector2f position = players[0].touch;
        if (!pointerDown) {
            pointerDown = true;
            pointerClock.restart();
            pointerDragging = false;
            pointerStart = pointerLast = position;
            pointerStartRow = item_index - top;
            pointerListScrolling = false;
            pointerInCrumbs = filerPointer.child(*crumbs).contains(*crumbs);
            pointerInPlayer = !player->isFullscreen() && !player->getMpv()->isStopped()
                              && player->isVisible() && pplay::PointerTransform::fromParent(position).child(*player).contains(*player);
            pointerInDetails = !pointerInCrumbs && !pointerInPlayer && filerPointer.child(*details).contains(*details);
            if (pointerInDetails) {
                details->onPointerDown(position);
            } else if (!pointerInPlayer) {
                // A tap or drag back in the file list (or the path bar) returns focus
                // to the filer, so vertical gestures scroll the list rather than details.
                details->setFocused(false);
            }
        } else if (pointerInDetails) {
            details->onPointerMove(position);
        } else if (pointerInPlayer) {
            const bool wasDragging = pointerDragging;
            if (std::fabs(position.y - pointerStart.y) > 12 * main->getScaling().y
                || std::fabs(position.x - pointerStart.x) > 16 * main->getScaling().x) {
                pointerDragging = true;
            }
            if (pointerDragging) {
                // Include the first threshold-crossing distance; subsequent updates
                // use incremental motion. Apply directly instead of restarting a tween.
                const Vector2f previous = wasDragging ? pointerLast : pointerStart;
                player->moveMiniature(position.x - previous.x, position.y - previous.y, false);
            }
            pointerLast = position;
        } else if (pointerInCrumbs) {
            if (std::fabs(position.x - pointerStart.x) > 12 * main->getScaling().x
                || std::fabs(position.y - pointerStart.y) > 12 * main->getScaling().y) {
                pointerDragging = true;
            }
            pointerLast = position;
        } else if (filerPointer.child(*list).contains(list->getLocalBounds())) {
            const float totalDy = position.y - pointerStart.y;
            const float dx = position.x - pointerStart.x;
            const float verticalThreshold = 12 * main->getScaling().y;
            if (std::fabs(totalDy) > verticalThreshold || std::fabs(dx) > 20 * main->getScaling().x) {
                pointerDragging = true;
            }
            if (pointerDragging && std::fabs(totalDy) > verticalThreshold) {
                // Start scrolling as soon as the gesture crosses the list drag threshold.
                const float delta = pointerListScrolling ? position.y - pointerLast.y : totalDy;
                pointerListScrolling = true;
                scrollList(delta);
            }
            pointerLast = position;
        }
        return true;
    }

    if (keys & pplay::InputMap::PointerUp) {
        Vector2f position = players[0].touch;
        bool wasDown = pointerDown;
        bool dragged = pointerDragging;
        bool inDetails = pointerInDetails;
        bool inCrumbs = pointerInCrumbs;
        bool inPlayer = pointerInPlayer;
        bool listScrolled = pointerListScrolling;
        float dx = position.x - pointerStart.x;
        float dy = position.y - pointerStart.y;
        pointerDown = pointerDragging = pointerInDetails = pointerInCrumbs = pointerInPlayer = false;
        pointerListScrolling = false;

        if (wasDown) {
            if (inPlayer) {
                // A tap opens fullscreen; dragging moves the miniature freely.
                if (!dragged) {
                    details->cancelPointer();
                    player->setFullscreen(true);
                } else {
                    player->snapMiniatureToNearestEdge();
                }
                return true;
            }

            if (inCrumbs) {
                if (!dragged && crumbs->isMenuButtonAt(position)) {
                    pplay::Utility::log(pplay::Utility::LogLevel::Info,
                                        "Filer: breadcrumb menu button pressed");
                    main->getMenuMain()->setVisibility(Visibility::Visible, true);
                    return true;
                }
                std::string target;
                if (!dragged && crumbs->pathAt(position, &target) && target != path) {
                    pplay::Utility::log(pplay::Utility::LogLevel::Info,
                                        "Filer: breadcrumb navigation pressed");
                    clearHistory();
                    getDir(target);
                }
                return true;
            }

            if (inDetails) {
                Action action = details->onPointerUp(position);
                run(action);
                return true;
            }

            if (dragged && !inDetails) {
                const float horizontal = 100 * main->getScaling().x;
                const float vertical = 70 * main->getScaling().y;
                if (std::fabs(dx) >= horizontal && std::fabs(dy) < vertical) {
                    if (dx < 0) {
                        // left: parent directory; right: enter the selected directory
                        exit();
                    } else {
                        MediaFile selected = getSelection();
                        if (selected.type == Io::Type::Directory && !isPlaceholder(selected)) {
                            enter(item_index);
                        }
                    }
                    return true;
                }
            }

            if (listScrolled) {
                // Commit expensive metadata/probe work and the last-location write
                // once, after the list gesture has finished.
                const MediaFile selected = getSelection();
                details->setFile(selected);
                auto *io = pplay::Io::get();
                const bool p2playFile = io != nullptr &&
                    io->getDeviceType(selected.path) == pplay::Io::DeviceType::P2Play;
                if (!p2playFile &&
                    (main->getConfig()->getOption(OPT_MEDIA_PROBE)->getInteger() != 0 || details->isFocused())) {
                    probe->request(selected);
                }
                main->syncLastLocation();
                return true;
            }

            if (!dragged) {
                for (size_t i = 0; i < items.size(); i++) {
                    if (!items[i]->isVisible() || !filerPointer.child(*list).child(*items[i]).contains(items[i]->getLocalBounds())) {
                        continue;
                    }
                    int fileIndex = top - 1 + (int) i;
                    if (fileIndex < 0 || fileIndex >= (int) filesSize) {
                        break;
                    }
                    if (fileIndex == item_index) {
                        if (picking) pick();
                        else run(Action::Open);
                    } else {
                        setSelection(fileIndex);
                    }
                    break;
                }
            }
        }
        return true;
    }

    if (player->isMiniatureSelected()) {
        const float step = 24.0f * main->getScaling().x;
        if (keys & Input::Left) player->moveMiniature(-step, 0);
        else if (keys & Input::Right) player->moveMiniature(step, 0);
        else if (keys & Input::Up) player->moveMiniature(0, -step);
        else if (keys & Input::Down) player->moveMiniature(0, step);
        else if (keys & Input::A) player->setFullscreen(true);
        else if (keys & Input::B) player->deselectMiniature();
        return true;
    }

    if (picking) {
        if (keys & (Input::LB | Input::RB | Input::Left | Input::Right | Input::Y)) {
            return true;
        }
        if (keys & Input::X) {
            const bool returnToPlayer = pickReturnToPlayerOnCancel;
            endPick();
            // The external audio/subtitle picker returns to the active player.
            // A .torrent picker is independent and must never open an idle player.
            if (returnToPlayer && !player->getMpv()->isStopped()) {
                player->setFullscreen(true);
            }
            return true;
        }
        if (keys & Input::A) {
            pick();
            return true;
        }
    }

    Action action = Action::None;
    if (details->isFocused()) {
        action = details->onKeys(keys);
    } else if (keys & (Input::Up | Input::Down)) {
        if (filesSize > 0) {
            const int direction = (keys & Input::Up) ? -1 : 1;
            const int next = std::max(0, std::min(item_index + direction, (int) filesSize - 1));
            // At either boundary this is a true no-op: do not re-feed the same row
            // to Details merely because Down/Up was pressed again.
            if (next != item_index) setSelection(next);
        }
    } else if (keys & (Input::LB | Input::RB | Input::Left)) {
        action = Action::Menu;
    } else if (keys & Input::Right) {
        action = Action::Panel;
    } else if (keys & Input::A) {
        action = Action::Open;
    } else if (keys & Input::B) {
        action = Action::Parent;
    } else if (keys & Input::X) {
        action = Action::Player;
    } else if (keys & Input::Y) {
        action = Action::Reset;
    }
    run(action);

    return true;
}

void Filer::run(DetailsView::Action action) {
    using Action = DetailsView::Action;
    Player *player = main->getPlayer();
    MediaFile selection = getSelection();
    switch (action) {
        case Action::Open: {
            details->setFocused(false);
            std::string libraryAction;
            if (pplay::P2Play::isSearchPromptPath(selection.path)) {
                searchP2Play(selection.path);
            } else if (pplay::P2Play::isSearchResultPath(selection.path)) {
                showP2PlayRecord(selection);
            } else if (pplay::P2Play::libraryAction(selection.path, &libraryAction)) {
                runP2PlayLibraryAction(selection);
            } else if (selection.type == Io::Type::Directory) {
                enter(item_index);
            } else if (pplay::Utility::isMedia(selection)) {
                if (!player->getMpv()->isStopped()
                    && pplay::Saved::originalOf(player->getFile().path) == pplay::Saved::originalOf(selection.path)) {
                    player->selectMiniature();
                } else if (pplay::Offline::isOffline(selection.path) && pplay::Saved::localCopy(selection.path).empty()) {
                    main->getStatus()->show("Error", pplay::tr("Offline: the file is not accessible"));
                } else {
                    player->setFullscreen(true);
                    player->load(selection);
                }
            }
            break;
        }
        case Action::Parent:
            exit();
            break;
        case Action::Menu:
            pplay::Utility::log(pplay::Utility::LogLevel::Info,
                                "Filer: main menu opened from action");
            details->setFocused(false);
            main->getMenuMain()->setVisibility(Visibility::Visible, true);
            // Keep the menu's remembered focus; the active module is marked separately.
            break;
        case Action::Panel:
            details->setFocused(true);
            // opened on purpose: read even if not by itself
            probe->request(getSelection());
            break;
        case Action::Files:
            details->setFocused(false);
            break;
        case Action::Player:
            if (!player->getMpv()->isStopped() && !player->isFullscreen()) {
                // Keep Details focused: the selected miniature intercepts its own
                // directional controls, and remains docked opposite this panel.
                player->selectMiniature();
            }
            break;
        case Action::Reset:
            // nothing to reset: marks watched
            if (!DetailsView::isResettable(selection)) {
                if (selection.type == Io::Type::File && !isPlaceholder(selection) && pplay::Utility::isMedia(selection)) {
                    markWatched(selection);
                    pplay::FolderMarks::forget();
                }
                break;
            }
            resetProgress(selection);
            pplay::FolderMarks::forget();
            break;
        case Action::StartOver:
            if (pplay::Utility::isMedia(selection)) {
                details->setFocused(false);
                player->setFullscreen(true);
                player->load(selection, true, "pause=yes,start=0");
            }
            break;
        case Action::Watched:
            markWatched(selection);
            pplay::FolderMarks::forget();
            break;
        case Action::ResetFolder:
            markFolder(selection, false);
            break;
        case Action::WatchedFolder:
            markFolder(selection, true);
            break;
        case Action::Save:
            pplay::Saved::save(selection);
            break;
        case Action::Unsave:
            unsave(selection);
            break;
        case Action::CancelSaving:
            pplay::Saved::cancel(selection.path);
            main->getStatus()->show("Info", pplay::tr("Saving canceled"));
            break;
        case Action::AddToPlaylist:
            addToPlaylist(selection);
            break;
        case Action::RenamePlaylist:
            renamePlaylist(selection);
            break;
        case Action::DeletePlaylist:
            deletePlaylist(selection);
            break;
        case Action::RefreshMetadata: {
            if (details->requestCatalogMetadataRefresh()) {
                main->getStatus()->show("Info", pplay::tr("Updating metadata…"));
            } else {
                main->getStatus()->show("Error", pplay::tr("Could not request metadata update"));
            }
            break;
        }
        case Action::SetTorrentPoster: {
            if (details->requestSetTorrentPoster()) {
                main->getStatus()->show("Info", pplay::tr("Setting torrent poster…"));
            } else {
                main->getStatus()->show("Error", pplay::tr("Could not set torrent poster"));
            }
            break;
        }
        case Action::EditP2PlayTitle:
        case Action::EditP2PlayCategory: {
            std::string target = pplay::P2Play::removeTorrentAction(selection.path);
            const size_t marker = target.rfind("/remove/");
            if (marker != std::string::npos) {
                const std::string replacement = action == Action::EditP2PlayTitle ? "/edit-title/" : "/edit-category/";
                target.replace(marker, 8, replacement);
                selection.path = target;
                runP2PlayLibraryAction(selection);
            }
            break;
        }
        case Action::RemoveP2PlayTorrent: {
            const auto target = pplay::P2Play::removeTorrentAction(selection.path);
            if (!target.empty()) {
                selection.path = target;
                runP2PlayLibraryAction(selection);
            }
            break;
        }
        case Action::RemoveFromPlaylist:
            removeFromPlaylist();
            break;
        default:
            break;
    }
}

namespace {
    std::string p2playTorrentSummary(const pplay::P2Play::TorrentInfo &torrent,
                                     const std::string &provenance = {}) {
        std::ostringstream out;
        out << (torrent.title.empty() ? pplay::tr("Torrent") : torrent.title);
        if (torrent.size > 0) out << "\n" << pplay::tr("Size") << ": "
                                  << pplay::Utility::formatSize(static_cast<uint64_t>(torrent.size));
        if (!provenance.empty()) out << "\n" << pplay::tr("Catalog sources") << ": " << provenance;
        if (!torrent.files.empty()) out << "\n" << pplay::tr("Files") << ": " << torrent.files.size();
        const size_t count = std::min<size_t>(torrent.files.size(), 18);
        for (size_t i = 0; i < count; ++i) {
            const auto &file = torrent.files[i];
            out << "\n" << pplay::Utility::formatSize(static_cast<uint64_t>(std::max<int64_t>(0, file.size)))
                << "  " << file.path;
        }
        if (torrent.files.size() > count) {
            out << "\n" << pplay::tr("More files") << ": " << (torrent.files.size() - count);
        }
        return out.str();
    }
}

void Filer::searchP2Play(const std::string &entryPath) {
    std::string query;
    if (!pplay::Keyboard::edit(pplay::tr("Search torrents"), query, false)) return;
    const size_t first = query.find_first_not_of(" \t\r\n");
    if (first == std::string::npos) return;
    query = query.substr(first, query.find_last_not_of(" \t\r\n") - first + 1);

    const std::string results = pplay::P2Play::searchResultsPath(entryPath, query, {});
    if (results.empty()) return;
    const int previous = item_index;
    const std::string previousPath = path;
    if (getDir(results)) {
        path_prev.push_back(previousPath);
        item_index_prev.push_back(previous);
        setSelection(0);
    }
}

void Filer::showP2PlayRecord(const MediaFile &file) {
    const std::string hash = pplay::P2Play::searchResultHash(file.path);
    if (hash.empty()) return;
    const int timeout = pplay::Io::get()->networkTimeout(file.path);
    pplay::P2Play::CatalogDetails catalog;
    pplay::P2Play::TorrentInfo torrent;
    std::string error;
    pplay::P2Play::LibraryQuery query;
    query.query = hash;
    query.limit = 20;
    std::vector<pplay::P2Play::LibraryTorrent> existing;
    if (!pplay::P2Play::getLibrary(file.path, timeout, &existing, &error, query)) {
        main->showMessage("P2Play", error, pplay::tr("OK"));
        return;
    }
    const auto found = std::find_if(existing.begin(), existing.end(), [&](const pplay::P2Play::LibraryTorrent &item) {
        return item.hash == hash;
    });
    if (found != existing.end()) {
        const int previous = item_index;
        const std::string previousPath = path;
        const std::string folder = pplay::P2Play::directTorrentPath(file.path, found->hash, found->title);
        if (!folder.empty() && getDir(folder)) {
            path_prev.push_back(previousPath);
            item_index_prev.push_back(previous);
            setSelection(0);
        }
        return;
    }
    main->getStatus()->show("Wait", pplay::tr("Loading catalog information"), true);
    if (!pplay::P2Play::getCatalogDetails(file.path, hash, timeout, &catalog, &error)) {
        main->getStatus()->hide();
        main->showMessage("P2Play", error, pplay::tr("OK"));
        return;
    }
    main->getStatus()->hide();

    // A selected search/list record gets one short-lived server preview. The server
    // activates it under an expiring grant and probes at most one playable file,
    // caching its embedded art and media streams. Cancel never needs a client DELETE.
    if (!catalog.torrentLink.empty()) {
        pplay::P2Play::TorrentInfo preview;
        std::string previewError;
        main->getStatus()->show("Wait", pplay::tr("Previewing torrent and reading file media"), true);
        if (pplay::P2Play::previewTorrentLink(file.path, catalog.torrentLink, catalog.title,
                                               timeout, &preview, &previewError, catalog.tags)) {
            torrent = std::move(preview);
        } else if (!previewError.empty()) {
            pplay::Utility::log(pplay::Utility::LogLevel::Info,
                                "P2Play catalog preview: " + previewError);
        }
        main->getStatus()->hide();
    }

    std::ostringstream summary;
    summary << (catalog.title.empty() ? pplay::tr("Torrent") : catalog.title);
    if (catalog.size > 0) summary << "\n" << pplay::tr("Size") << ": "
                                  << pplay::Utility::formatSize(static_cast<uint64_t>(catalog.size));
    if (catalog.files > 0) summary << "\n" << pplay::tr("Files") << ": " << catalog.files;
    if (!torrent.previewMediaSummary.empty()) {
        summary << "\n" << pplay::tr("File") << " #" << (torrent.previewFileIndex + 1);
        if (!torrent.previewFileName.empty()) summary << " — " << torrent.previewFileName;
        summary << ": " << torrent.previewMediaSummary;
        if (torrent.previewHasCover) summary << "\n" << pplay::tr("Embedded cover available");
    }
    if (!catalog.provenance.empty()) summary << "\n" << pplay::tr("Catalog sources") << ": " << catalog.provenance;
    if (!catalog.tags.empty()) {
        summary << "\n" << pplay::tr("Tags") << ": ";
        for (size_t i = 0; i < catalog.tags.size(); ++i) { if (i) summary << ", "; summary << catalog.tags[i]; }
    }
    if (!catalog.description.empty()) summary << "\n\n" << catalog.description;
    int action = main->showMessage(pplay::tr("Torrent details"), summary.str(),
                                   pplay::tr("Add"), pplay::tr("Cancel"));
    if (action != MessageBox::LEFT) return;
    main->getStatus()->show("Wait", pplay::tr("Adding torrent"), true);
    if (!pplay::P2Play::addCatalogRecord(file.path, hash, timeout, &torrent, &error)) {
        main->getStatus()->hide();
        main->showMessage("P2Play", error, pplay::tr("OK"));
        return;
    }
    main->getStatus()->hide();
    const int previous = item_index;
    const std::string previousPath = path;
    const std::string folder = pplay::P2Play::directTorrentPath(file.path, torrent.hash, torrent.title);
    if (!folder.empty() && getDir(folder)) {
        path_prev.push_back(previousPath);
        item_index_prev.push_back(previous);
        setSelection(0);
    }
}

void Filer::openP2PlayLink(const std::string &url, const std::string &name) {
    auto *io = pplay::Io::get();
    const int network = io ? io->lastP2PlayNetworkIndex() : 0;
    if (network <= 0) {
        main->showMessage("P2Play", pplay::tr("Add a P2Play network before opening this link"),
                          pplay::tr("OK"));
        return;
    }
    main->setCurrentModuleIndex(network);
    std::string root = main->getConfig()->getOption(PPLAYConfig::networkOption(network))->getString();
    if (root.empty()) return;
    if (root.back() != '/') root += '/';
    const int timeout = io->networkTimeout(root);
    pplay::P2Play::TorrentInfo torrent;
    std::string error;
    main->getStatus()->show("Wait", pplay::tr("Loading torrent information"), true);
    if (!pplay::P2Play::previewTorrentLink(root, url, name, timeout, &torrent, &error)) {
        main->getStatus()->hide();
        main->showMessage("P2Play", error, pplay::tr("OK"));
        return;
    }
    main->getStatus()->hide();
    int action = main->showMessage(pplay::tr("Torrent details"), p2playTorrentSummary(torrent),
                                   pplay::tr("Add"), pplay::tr("Cancel"));
    if (action != MessageBox::LEFT) return;
    main->getStatus()->show("Wait", pplay::tr("Adding torrent"), true);
    if (!pplay::P2Play::addTorrentLink(root, url, name, timeout, &torrent, &error)) {
        main->getStatus()->hide();
        main->showMessage("P2Play", error, pplay::tr("OK"));
        return;
    }
    main->getStatus()->hide();
    const std::string folder = pplay::P2Play::directTorrentPath(root, torrent.hash, torrent.title);
    if (!folder.empty() && getDir(folder)) { clearHistory(); setSelection(0); }
}

void Filer::runP2PlayLibraryAction(const MediaFile &file) {
    std::string action, hash;
    if (!pplay::P2Play::libraryAction(file.path, &action, &hash)) return;
    auto *io = pplay::Io::get();
    const int timeout = io != nullptr ? io->networkTimeout(file.path) : 15;
    std::string error;

    auto openVirtual = [&](const std::string &target, bool remember = true) {
        const auto previousPath = path;
        const int previous = item_index;
        if (!target.empty() && getDir(target)) {
            if (remember && target != previousPath) {
                path_prev.push_back(previousPath);
                item_index_prev.push_back(previous);
            }
            setSelection(0);
        }
    };
    if (action == "find-lists" || action == "list-key" || action == "search-list") {
        std::string query;
        const auto prompt = action == "find-lists" ? "Search lists by name or key"
                          : action == "list-key" ? "Enter a 64-character list key" : "Search this list";
        if (!pplay::Keyboard::edit(pplay::tr(prompt), query, false)) return;
        const auto first = query.find_first_not_of(" \t\r\n");
        query = first == std::string::npos ? "" : query.substr(first, query.find_last_not_of(" \t\r\n") - first + 1);
        if (action == "find-lists") openVirtual(pplay::P2Play::discoverPath(file.path, query));
        else if (action == "search-list") openVirtual(pplay::P2Play::searchResultsPath(file.path, query, {hash}));
        else {
            const auto target = pplay::P2Play::catalogPath(file.path, query);
            if (target.empty()) main->showMessage("P2Play", pplay::tr("Invalid list key"), pplay::tr("OK"));
            else openVirtual(target);
        }
        return;
    }
    if (action == "refresh-list" || action == "subscribe" || action == "retry-list" ||
        action == "unsubscribe" || action == "catalog-shards" || action == "catalog-budget") {
        using namespace pplay::P2Play;
        const auto target = catalogPath(file.path, hash);
        if (action == "refresh-list") { openVirtual(target, false); return; }
        ListPolicy policy;
        if (action == "catalog-shards" || action == "catalog-budget") {
            if (!getListPolicy(file.path, hash, timeout, &policy, &error)) {
                main->showMessage("P2Play", error, pplay::tr("OK"));
                return;
            }
            if (action == "catalog-budget") {
                constexpr int64_t mib = 1024 * 1024;
                const auto original = std::to_string(policy.recordBytes / mib);
                auto input = original;
                if (!pplay::Keyboard::edit(pplay::tr("Compressed records per list (0–16384 MiB)"), input, false)) return;
                if (input == original) return;
                if (input.empty() || input.size() > 5 || input.find_first_not_of("0123456789") != std::string::npos ||
                    std::stoll(input) > 16384) {
                    main->showMessage("P2Play", pplay::tr("Enter a whole number from 0 to 16384"), pplay::tr("OK"));
                    return;
                }
                policy.recordBytes = std::stoll(input) * mib;
            } else {
                const auto budget = pplay::Utility::formatSize(policy.recordBytes);
                const int mode = main->showMessage(pplay::tr("Choose shards"),
                    pplay::tr("List budget:") + " " + budget + "\n" +
                    pplay::tr("All still respects the budget. Select individual shards or clear the selection."),
                    pplay::tr("All"), pplay::tr("Custom"));
                if (mode == MessageBox::CANCEL) return;
                if (mode == MessageBox::LEFT) policy.requested = {"*"};
                else {
                    const bool all = std::find(policy.requested.begin(), policy.requested.end(), "*") != policy.requested.end();
                    std::vector<std::string> names;
                    int64_t bytes = 0;
                    for (const auto &shard : policy.shards) {
                        const bool requested = all || std::find(policy.requested.begin(), policy.requested.end(), shard.name) != policy.requested.end();
                        const auto state = !requested ? pplay::tr("Not selected") : !shard.selected ? pplay::tr("Over budget")
                            : shard.present ? pplay::tr("Ready") : pplay::tr("Not fully downloaded");
                        const auto message = shardLabel(shard.name) + "\n" + pplay::Utility::formatSize(shard.presentBytes) + " / " +
                            pplay::Utility::formatSize(shard.bytes) + " · " + state;
                        const int choice = main->showMessage(pplay::tr("Choose shards"), message,
                            pplay::tr("Include"), pplay::tr("Skip"));
                        if (choice == MessageBox::CANCEL) return;
                        if (choice == MessageBox::LEFT) { names.push_back(shard.name); bytes += shard.bytes; }
                    }
                    policy.requested = std::move(names);
                    const auto summary = std::to_string(policy.requested.size()) + " " + pplay::tr("shards selected") + " · " +
                        pplay::Utility::formatSize(bytes) + " / " + budget + "\n" +
                        pplay::tr("Unselected files will be removed. Whole shards that do not fit will not download.");
                    if (main->showMessage(pplay::tr("Apply shard selection?"), summary,
                                          pplay::tr("Apply"), pplay::tr("Cancel")) != MessageBox::LEFT) return;
                }
            }
        } else if (action == "unsubscribe" && main->showMessage(pplay::tr("Unsubscribe?"),
                       pplay::tr("The server will remove this catalog and its locally downloaded data."),
                       pplay::tr("Unsubscribe"), pplay::tr("Cancel")) != MessageBox::LEFT) return;
        if (!changeList(file.path, hash, timeout, action, policy, &error)) {
            main->showMessage("P2Play", error, pplay::tr("OK"));
            return;
        }
        openVirtual(target, false);
        return;
    }

    auto openAddedTorrent = [&](const pplay::P2Play::TorrentInfo &torrent) {
        const std::string folder = pplay::P2Play::directTorrentPath(file.path, torrent.hash, torrent.title);
        if (!folder.empty() && getDir(folder)) {
            clearHistory();
            setSelection(0);
        } else {
            getDir(pplay::P2Play::libraryPath(file.path));
        }
    };

    if (action == "add-link") {
        std::string link;
        if (!pplay::Keyboard::edit(pplay::tr("Magnet or torrent URL"), link) || link.empty()) return;
        pplay::P2Play::TorrentInfo torrent;
        main->getStatus()->show("Wait", pplay::tr("Adding torrent to library"), true);
        const bool added = pplay::P2Play::addTorrentLink(file.path, link, "", timeout, &torrent, &error);
        main->getStatus()->hide();
        if (!added) {
            main->showMessage("P2Play", error, pplay::tr("OK"));
            return;
        }
        openAddedTorrent(torrent);
        return;
    }

    if (action == "add-file") {
        std::string home = main->getConfig()->getOption(OPT_HOME_PATH)->getString();
        if (home.empty()) home = "/";
        const std::string context = file.path;
        startPick({".torrent"}, home, pplay::tr("Select a .torrent file"),
                  [this, context, timeout](const MediaFile &selected) {
                      pplay::P2Play::TorrentInfo torrent;
                      std::string failure;
                      main->getStatus()->show("Wait", pplay::tr("Uploading torrent file"), true);
                      const bool added = pplay::P2Play::addTorrentFile(context, selected.path, timeout,
                                                                       &torrent, &failure);
                      main->getStatus()->hide();
                      if (!added) {
                          main->showMessage("P2Play", failure, pplay::tr("OK"));
                          return;
                      }
                      const std::string folder = pplay::P2Play::directTorrentPath(context, torrent.hash, torrent.title);
                      if (!folder.empty() && getDir(folder)) {
                          clearHistory();
                          setSelection(0);
                      } else {
                          getDir(pplay::P2Play::libraryPath(context));
                      }
                  }, false);
        return;
    }

    if (action == "filter-library") {
        // Keep filtering as a view of the same Library path. Back returns to the
        // directory from which Library was opened, not to an unfiltered duplicate.
        pplay::P2Play::LibraryQuery query = pplay::P2Play::getLibraryQuery(file.path);
        const int actionChoice = main->showMessage(pplay::tr("Library"),
            pplay::tr("Choose Search, Filter or Sort."), pplay::tr("Search"), pplay::tr("More"));
        if (actionChoice == MessageBox::CANCEL) return;

        if (actionChoice == MessageBox::LEFT) {
            if (!pplay::Keyboard::edit(pplay::tr("Search torrents"), query.query)) return;
        } else {
            const int moreChoice = main->showMessage(pplay::tr("Library"),
                pplay::tr("Choose Filter or Sort."), pplay::tr("Category"), pplay::tr("Sort"));
            if (moreChoice == MessageBox::CANCEL) return;
            if (moreChoice == MessageBox::LEFT) {
                std::vector<std::string> categories;
                if (!pplay::P2Play::getLibraryCategories(file.path, timeout, &categories, &error)) {
                    main->showMessage("P2Play", error, pplay::tr("OK"));
                    return;
                }
                std::string categoryHelp = pplay::tr("Leave empty for all categories; type none for uncategorized.");
                if (!categories.empty()) {
                    categoryHelp += "\n" + pplay::tr("Available categories: ");
                    for (size_t i = 0; i < categories.size(); ++i) {
                        if (i) categoryHelp += ", ";
                        categoryHelp += pplay::tr(pplay::P2PlayListUi::catalogTagTranslationKey(categories[i]));
                    }
                }
                if (!pplay::Keyboard::edit(pplay::tr("Filter by category") + "\n" + categoryHelp,
                                           query.category)) return;
            } else {
                const int sortChoice = main->showMessage(pplay::tr("Sort library"),
                    pplay::tr("Choose date or more sort options."), pplay::tr("Date"), pplay::tr("More"));
                if (sortChoice == MessageBox::CANCEL) return;
                if (sortChoice == MessageBox::RIGHT) {
                    const int second = main->showMessage(pplay::tr("Sort library"),
                        pplay::tr("Choose title or size."), pplay::tr("Title"), pplay::tr("Size"));
                    if (second == MessageBox::CANCEL) return;
                    query.sort = second == MessageBox::RIGHT ? "size" : "title";
                } else {
                    query.sort = "date";
                }
                query.order = "desc";
            }
        }

        pplay::P2Play::setLibraryQuery(file.path, query);
        const std::string previousPath = path;
        const std::string target = pplay::P2Play::libraryPath(file.path);
        if (!target.empty() && getDir(target)) {
            if (!path_prev.empty() && path_prev.back() == target && previousPath != target) {
                path_prev.pop_back();
                if (!item_index_prev.empty()) item_index_prev.pop_back();
            }
            setSelection(0);
        }
        return;
    }

    if (hash.empty()) return;
    if (action == "edit-title") {
        std::string title;
        if (!pplay::Keyboard::edit(pplay::tr("New shared torrent title"), title) || title.empty()) return;
        if (!pplay::P2Play::updateTorrent(file.path, hash, title, true, "", false, timeout, &error)) {
            main->showMessage("P2Play", error, pplay::tr("OK"));
            return;
        }
        main->getStatus()->show("Info", pplay::tr("Torrent title updated"));
        getDir(pplay::P2Play::libraryPath(file.path));
        return;
    }
    if (action == "edit-category") {
        std::string category;
        if (!pplay::Keyboard::edit(pplay::tr("New shared torrent category (empty clears it)"), category)) return;
        if (!pplay::P2Play::updateTorrent(file.path, hash, "", false, category, true, timeout, &error)) {
            main->showMessage("P2Play", error, pplay::tr("OK"));
            return;
        }
        main->getStatus()->show("Info", pplay::tr("Torrent category updated"));
        getDir(pplay::P2Play::libraryPath(file.path));
        return;
    }
    if (action == "remove") {
        const int choice = main->showMessage(pplay::tr("Remove torrent from my library"),
            pplay::tr("Only your library entry is removed; other users keep theirs.") + "\n" + hash,
            pplay::tr("Remove"), pplay::tr("Cancel"));
        if (choice != MessageBox::LEFT) return;
        const std::string posterUrl = pplay::P2Play::coverPath(file.path);
        if (!pplay::P2Play::deleteTorrent(file.path, hash, timeout, &error)) {
            main->showMessage("P2Play", error, pplay::tr("OK"));
            return;
        }
        if (!posterUrl.empty()) pplay::PosterCache::forget(posterUrl);
        main->getStatus()->show("Info", pplay::tr("Torrent removed from my library"));
        clearHistory();
        getDir(pplay::P2Play::libraryPath(file.path));
        return;
    }
}

void Filer::resetProgress(const MediaFile &file) {
    if (!DetailsView::isResettable(file)) {
        return;
    }
    // the opened file would write its position back (periodic / pause save)
    if (main->getPlayer()->isPlaying(file.path)) {
        main->getPlayer()->forgetProgress();
    }
    std::string url = pplay::Io::get()->streamUrl(file.path);
    if (pplay::Utility::isWatchLaterExist(url)) {
        main->getStatus()->show("Info", "Removing local watch later data");
        pplay::Utility::deleteWatchLater(url);
    }
    const auto device = pplay::Io::get()->getDeviceType(file.path);
    if (device == pplay::Io::DeviceType::TorrServe && pplay::TorrServe::isFileViewed(file.path)) {
        main->getStatus()->show("Info", "Removing TorrServer watched state");
        pplay::TorrServe::remFileViewed(file.path);
    } else if (device == pplay::Io::DeviceType::P2Play) {
        std::string error;
        pplay::P2Play::resetFileProgress(file.path, pplay::Io::get()->networkTimeout(file.path), &error);
    }
    forgetPlayback(file.path);
    dirty = true;
}

// with the progress: the last playback date, the external files bound to it
void Filer::forgetPlayback(const std::string &path) {
    std::string key = Player::keyOf(path);
    pplay::History::forget(key);
    pplay::ExternalTracks::save(key, {});
}

void Filer::unsave(const MediaFile &file) {
    pplay::Saved::State state = pplay::Saved::stateOf(file.path);
    if (state.saved == 0 && state.pending == 0) {
        return;
    }
    Player *player = main->getPlayer();
    bool local = pplay::Saved::isInside(file.path);
    // the copy being played
    if (local && !player->getMpv()->isStopped()
        && pplay::Saved::isInside(player->getFile().path)
        && (player->getFile().path == file.path || c2d::Utility::startWith(player->getFile().path, file.path + "/"))) {
        main->getStatus()->show("Error", "Stop the playback first");
        return;
    }
    if (state.saved > 0) {
        std::string what = file.type == Io::Type::Directory ? pplay::tr("Saved files") + ": " + std::to_string(state.saved)
                                                             : encoding::fix(file.name);
        if (main->showMessage(pplay::tr("Delete saved"), what, pplay::tr("Delete"), pplay::tr("Cancel"))
            != MessageBox::LEFT) {
            return;
        }
    }
    int count = pplay::Saved::remove(file.path);
    main->getStatus()->show("Info", pplay::tr("Saved files deleted") + ": " + std::to_string(count));
    // the saved list without them
    if (local) {
        int index = item_index;
        // the emptied directories are gone
        std::string dir = path;
        while (!pplay::Saved::isRoot(dir) && pplay::Saved::isInside(dir) && !pplay::Saved::hasDir(dir)) {
            dir = dir.substr(0, dir.rfind('/'));
        }
        getDir(dir);
        mutex->lock();
        int listed = (int) files.size();
        mutex->unlock();
        setSelection(std::max(0, std::min(index, listed - 1)));
    }
    dirty = true;
}

void Filer::addToPlaylist(const MediaFile &file) {
    if (isPlaceholder(file) || file.name == ".." || file.path.empty()) {
        return;
    }
    // the last one confirmed at once, another name typed
    PPLAYConfig *config = main->getConfig();
    std::string name = config->getOption(OPT_LAST_PLAYLIST)->getString();
    bool other = name.empty();
    if (!other) {
        int choice = main->showMessage(pplay::tr("Add to playlist"), pplay::tr("Playlist") + ": " + name,
                                       pplay::tr("Add"), pplay::tr("Other playlist"));
        if (choice != MessageBox::LEFT && choice != MessageBox::RIGHT) {
            return;
        }
        other = choice == MessageBox::RIGHT;
    }
    if (other && (!pplay::Keyboard::edit(pplay::tr("Playlist name"), name) || name.empty())) {
        return;
    }
    config->getOption(OPT_LAST_PLAYLIST)->setString(name);
    config->save();
    pplay::Playlists::add(name, file);
}

void Filer::renamePlaylist(const MediaFile &file) {
    std::string name = pplay::Playlists::nameOf(file.path);
    std::string old = name;
    if (!pplay::Keyboard::edit(pplay::tr("Playlist name"), name) || name.empty() || name == old) {
        return;
    }
    if (!pplay::Playlists::rename(file.path, name)) {
        main->getStatus()->show("Error", pplay::tr("Could not rename") + ": " + name);
        return;
    }
    if (main->getConfig()->getOption(OPT_LAST_PLAYLIST)->getString() == old) {
        main->getConfig()->getOption(OPT_LAST_PLAYLIST)->setString(name);
    }
    int index = item_index;
    getDir(path);
    setSelection(index);
}

void Filer::deletePlaylist(const MediaFile &file) {
    if (main->showMessage(pplay::tr("Delete"), pplay::tr("Playlist") + ": " + encoding::fix(file.name),
                          pplay::tr("Delete"), pplay::tr("Cancel"))
        != MessageBox::LEFT) {
        return;
    }
    if (!pplay::Playlists::remove(file.path)) {
        main->getStatus()->show("Error", pplay::tr("Could not delete") + ": " + file.name);
    }
    int index = item_index;
    getDir(path);
    setSelection(index);
}

void Filer::removeFromPlaylist() {
    // this copy: its place in the playlist ("..": the first row)
    mutex->lock();
    int index = item_index;
    bool parent = !files.empty() && files[0].name == "..";
    mutex->unlock();
    if (!pplay::Playlists::removeEntry(path, parent ? index - 1 : index)) {
        return;
    }
    getDir(path);
    setSelection(index);
}

void Filer::markWatched(const MediaFile &file) {
    if (pplay::Io::get()->getDeviceType(file.path) == pplay::Io::DeviceType::P2Play &&
        !pplay::P2Play::isLibraryFilePath(file.path)) return;
    if (file.type != Io::Type::File || isPlaceholder(file)) {
        return;
    }
    Player *player = main->getPlayer();
    long duration = file.mediaInfo.duration;
    // the opened file: its own duration, and no more saves over the mark
    if (player->isPlaying(file.path)) {
        duration = std::max(duration, player->getMpv()->getDuration());
        player->forgetProgress();
    }
    if (duration <= 0) {
        main->getStatus()->show("Error", "Unknown duration, play the file first");
        return;
    }
    pplay::Utility::setWatchLaterWatched(pplay::Io::get()->streamUrl(file.path), (double) duration);
    const auto device = pplay::Io::get()->getDeviceType(file.path);
    if (device == pplay::Io::DeviceType::TorrServe) {
        pplay::TorrServe::setFileViewed(file.path, (double) duration);
    } else if (device == pplay::Io::DeviceType::P2Play) {
        std::string error;
        pplay::P2Play::setFileViewed(file.path, true, pplay::Io::get()->networkTimeout(file.path), &error);
    }
    main->getStatus()->show("Info", "Marked as watched");
    dirty = true;
}

void Filer::markFolder(const MediaFile &dir, bool watched) {
    auto *io = pplay::Io::get();
    if (io != nullptr && io->getDeviceType(dir.path) == pplay::Io::DeviceType::P2Play &&
        !pplay::P2Play::isLibraryDirectoryPath(dir.path)) return;
    std::map<std::string, std::map<int, pplay::P2Play::PlaybackProgress>> p2playCache;
    std::set<std::string> p2playLoaded;
    std::vector<c2d::Io::File> list = pplay::FolderMarks::files(dir.path);
    if (list.empty()) {
        return;
    }
    Player *player = main->getPlayer();
    int count = 0;
    for (auto &file: list) {
        std::string path = pplay::Saved::originalOf(file.path);
        std::string url = pplay::Io::get()->streamUrl(path);
        bool local = pplay::Utility::isWatchLaterExist(url);
        const auto device = pplay::Io::get()->getDeviceType(path);
        bool server = device == pplay::Io::DeviceType::TorrServe && pplay::TorrServe::isFileViewed(path);
        if (device == pplay::Io::DeviceType::P2Play) {
            std::string hash;
            int index = -1;
            if (pplay::P2Play::libraryFileIdentity(path, &hash, &index)) {
                if (p2playLoaded.insert(hash).second) {
                    std::map<int, pplay::P2Play::PlaybackProgress> values;
                    std::string error;
                    if (!pplay::P2Play::getTorrentFileProgress(path, io->networkTimeout(path), &values, &error)) {
                        pplay::Utility::log(pplay::Utility::LogLevel::Debug, "P2Play folder action: " + error);
                    }
                    p2playCache.emplace(hash, std::move(values));
                }
                const auto torrent = p2playCache.find(hash);
                if (torrent != p2playCache.end()) {
                    const auto value = torrent->second.find(index);
                    if (value != torrent->second.end()) server = value->second.viewed || value->second.position > 0;
                }
            }
        }
        // the opened file: no more saves over the change
        if (player->isPlaying(file.path) || player->isPlaying(path)) {
            player->forgetProgress();
        }
        if (watched) {
            if (local ? pplay::Utility::isWatchLaterWatched(url) : server) {
                continue;
            }
            // the duration if known (the progress line full), else the mark only
            long duration = MediaInfo(file).duration;
            pplay::Utility::setWatchLaterWatched(url, duration > 0 ? (double) duration : 0);
            if (device == pplay::Io::DeviceType::TorrServe) {
                pplay::TorrServe::setFileViewed(path, duration > 0 ? (double) duration : 0);
            } else if (device == pplay::Io::DeviceType::P2Play) {
                std::string error;
                pplay::P2Play::setFileViewed(path, true, pplay::Io::get()->networkTimeout(path), &error);
            }
        } else {
            if (!local && !server) {
                continue;
            }
            pplay::Utility::deleteWatchLater(url);
            if (server && device == pplay::Io::DeviceType::TorrServe) {
                pplay::TorrServe::remFileViewed(path);
            } else if (server && device == pplay::Io::DeviceType::P2Play) {
                std::string error;
                pplay::P2Play::resetFileProgress(path, pplay::Io::get()->networkTimeout(path), &error);
            }
            forgetPlayback(path);
        }
        count++;
    }
    main->getStatus()->show("Info", pplay::tr(watched ? "Marked as watched" : "Progress reset") + ": "
                                            + std::to_string(count));
    pplay::FolderMarks::request(dir, true);
    pplay::FolderMarks::forget();
    dirty = true;
}

void Filer::queueDurations() {
    const auto sourceType = pplay::Io::get()->getDeviceType(path);
    if (sourceType == pplay::Io::DeviceType::P2Play && !pplay::P2Play::isLibraryDirectoryPath(path)) {
        probe->clearBackground();
        return;
    }
    durationsGeneration = sourceType == pplay::Io::DeviceType::TorrServe
                                  ? pplay::TorrServe::viewedGeneration() : 0;
    const int mode = main->getConfig()->getOption(OPT_TS_PROGRESS)->getInteger();
    probe->clearBackground();
    if (main->getConfig()->getOption(OPT_MEDIA_PROBE)->getInteger() != 1) {
        return;
    }
    mutex->lock();
    std::vector<MediaFile> list = files;
    mutex->unlock();
    for (auto &file: list) {
        if (file.type != Io::Type::File || file.mediaInfo.duration > 0 || !pplay::Utility::isMedia(file)) {
            continue;
        }
        const std::string url = pplay::Io::get()->streamUrl(file.path);
        const bool hasPosition = pplay::Utility::watchLaterPosition(url) > 0 ||
                                 (sourceType == pplay::Io::DeviceType::TorrServe &&
                                  pplay::TorrServe::keptPosition(file.path, mode) > 0);
        if (hasPosition) {
            probe->requestBackground(file);
        }
    }
}

void Filer::applySafeInsets() {
#ifdef __ANDROID__
    const auto safe = pplay::Platform::safeSideInsets(
            main->getConfig()->getOption(OPT_ANDROID_SAFE_MARGIN_LEFT)->getFloat(),
            main->getConfig()->getOption(OPT_ANDROID_SAFE_MARGIN_RIGHT)->getFloat());
    safeLeft = safe.x;
    safeRight = safe.y;
    const float gap = 6 * main->getScaling().x;
    const float crumbLeft = safeLeft + 16 * main->getScaling().x;
    crumbsWidth = main->getSize().x - safeLeft - safeRight - 32 * main->getScaling().x;
    if (crumbs != nullptr) {
        crumbs->setPosition(crumbLeft, 0);
        StatusBar *bar = main->getStatusBar();
        if (bar != nullptr && bar->getChipLeft() > crumbLeft) {
            crumbs->setWidth(std::max(1.0f, bar->getChipLeft() - crumbLeft - gap));
        } else {
            crumbs->setWidth(std::max(1.0f, crumbsWidth));
        }
    }
#endif
}

void Filer::onUpdate() {
    const bool playerFullscreen = main->getPlayer()->isFullscreen();
    if (playerWasFullscreen && !playerFullscreen && pplay::P2Play::isContinueWatchingPath(path)) {
        const std::string selectedPath = getSelection().path;
        const int previousIndex = item_index;
        if (getDir(path) && !selectByPath(selectedPath)) {
            setSelection(previousIndex);
        }
    }
    playerWasFullscreen = playerFullscreen;

    // Mirror the Web-UI's periodic library refresh without blocking the render
    // thread. getLibrary() updates the per-account activity cache atomically.
    if (!playerFullscreen && isVisible() && pplay::P2Play::isLibraryListingPath(path) &&
        !libraryActivityRunning.load() && libraryActivityClock.getElapsedTime().asSeconds() >= 30.0f) {
        if (libraryActivityThread.joinable()) libraryActivityThread.join();
        const std::string refreshPath = path;
        const int timeout = std::max(5, std::min(30, pplay::Io::get()->networkTimeout(path)));
        libraryActivityRunning.store(true);
        libraryActivityClock.restart();
        try {
            libraryActivityThread = std::thread([this, refreshPath, timeout]() {
                try {
                    std::string error;
                    if (!pplay::P2Play::refreshLibraryActivity(refreshPath, timeout, &error) && !error.empty()) {
                        pplay::Utility::log(pplay::Utility::LogLevel::Debug,
                                            "Filer: P2Play activity refresh: " + error);
                    }
                } catch (const std::exception &error) {
                    pplay::Utility::log(pplay::Utility::LogLevel::Debug,
                                        "Filer: P2Play activity refresh failed: " + std::string(error.what()));
                }
                libraryActivityRunning.store(false);
            });
        } catch (const std::exception &error) {
            libraryActivityRunning.store(false);
            pplay::Utility::log(pplay::Utility::LogLevel::Error,
                                "Filer: cannot start P2Play activity refresh: " + std::string(error.what()));
        }
    }

    if (fadeDirection != 0) {
        float step = std::min(0.1f, fadeClock.restart().asSeconds()) * 255 / 0.5f;
        coverAlpha = std::min(255.0f, std::max(0.0f, coverAlpha + (float) fadeDirection * step));
        cover->setFillColor({COLOR_BG.r, COLOR_BG.g, COLOR_BG.b, (uint8_t) coverAlpha});
        if (fadeDirection < 0 && coverAlpha <= 0) {
            fadeDirection = 0;
            cover->setVisibility(Visibility::Hidden);
        } else if (fadeDirection > 0 && coverAlpha >= 255) {
            fadeDirection = 0;
            Rectangle::setVisibility(Visibility::Hidden, false);
            return;
        }
    }
    StatusBar *bar = main->getStatusBar();
    const float crumbLeft = safeLeft + 16 * main->getScaling().x;
    if (bar != nullptr && bar->getChipLeft() > crumbLeft) {
        // Use the actual chip edge, including the clock, battery and the Offline
        // label. This keeps the final crumb close without overlapping the status bar.
        crumbs->setWidth(std::max(1.0f, bar->getChipLeft() - crumbLeft - 6 * main->getScaling().x));
    } else {
        crumbs->setWidth(std::max(1.0f, crumbsWidth));
    }
    crumbs->setPosition(crumbLeft, 0);
    crumbs->setPath(path);
    if (pplay::Io::get()->getDeviceType(path) == pplay::Io::DeviceType::TorrServe) {
        if (pplay::TorrServe::viewedGeneration() != durationsGeneration) {
            queueDurations();
        }
        // TorrServe torrents changed: list them again while keeping the selection.
        if (pplay::TorrServe::torrentsGeneration() != torrentsGeneration) {
            torrentsGeneration = pplay::TorrServe::torrentsGeneration();
            std::string selected = getSelection().path;
            int index = item_index;
            getDir(path);
            if (!selectByPath(selected)) {
                setSelection(std::max(0, std::min(index, (int) files.size() - 1)));
            }
        }
    }
    // a playlist written (an addition done): listed again
    if (pplay::Playlists::generation() != playlistGeneration) {
        playlistGeneration = pplay::Playlists::generation();
        if (pplay::Playlists::isPlaylist(path) || pplay::Playlists::isRoot(path)) {
            int index = item_index;
            getDir(path);
            setSelection(index);
        }
    }
    float dt = std::min(0.1f, scrollClock.restart().asSeconds());
    const bool pointerScrolling = pointerDown && pointerDragging && pointerListScrolling;
    if (scrollOffset != 0 && !pointerScrolling) {
        scrollOffset -= scrollOffset * std::min(1.0f, dt * 16);
        if (std::fabs(scrollOffset) < 0.5f) {
            scrollOffset = 0;
        }
        placeItems();
    }
    MediaFile probed;
    if (probe->poll(&probed)) {
        setMediaInfo(probed, probed.mediaInfo);
        std::string error = probe->takeError();
        if (!error.empty()) {
            main->getStatus()->show("Error", encoding::fix(error));
        }
    }
    if (dirty) {
        setSelection(item_index);
        dirty = false;
    } else {
        if (files.empty()) {
            highlight->setVisibility(Visibility::Hidden, true);
        } else {
            highlight->setVisibility(Visibility::Visible, true);
        }
    }
    // the panel focused: dimmed
    highlight->setFillColor(COLOR_HIGHLIGHT, details->isFocused() ? 25 : 60);
    highlight->setCursorColor(details->isFocused() ? COLOR_GRAY : COLOR_ACCENT);
    scrollBar->setFillColor(details->isFocused() ? Color(255, 255, 255, 60) : COLOR_ACCENT);

    C2DObject::onUpdate();
}

Filer::~Filer() {
    // The activity worker owns only a copied path and the P2Play API/cache; join it
    // before this Filer (and its atomic completion flag) goes away.
    if (libraryActivityThread.joinable()) {
        libraryActivityThread.join();
    }
    delete (probe);
    delete (mutex);
}

void Filer::clearMediaInfo() {
    mutex->lock();
    for (auto &file: files) {
        file.mediaInfo = MediaInfo();
    }
    dirty = true;
    mutex->unlock();
    probe->reset();
}
