//
// Log view (see log_view.h).
//

#include <algorithm>
#include <cstdio>
#include <cmath>

#include "main.h"
#include "log_view.h"
#include "pointer_transform.h"
#include "input_map.h"
#include "text_wrap.h"
#include "i18n.h"
#include "round_rect.h"

using namespace c2d;

// the end of a big log only
#define LOG_TAIL_BYTES (192 * 1024)

LogView::LogView(Main *m) : RectangleShape(m->getSize()), main(m) {
    const Vector2f size = main->getSize();
    const float scale = main->getScaling().y;
    const float margin = 24 * scale;

    // as the line editor (Linux)
    LogView::setFillColor(Color(0, 0, 0, 170));
    box = new RoundRect({size.x * 0.88f, size.y * 0.88f}, std::round(12 * scale));
    box->setPosition(size.x * 0.06f, size.y * 0.06f);
    box->setFillColor(COLOR_BG);
    LogView::add(box);

    const float backWidth = std::max(72.0f * scale, (float) main->getFontSize(Main::FontSize::Medium) * 3.2f);
    const float backHeight = (float) main->getFontSize(Main::FontSize::Small) * 2.0f + 10.0f * scale;

    title = new Text("", main->getFontSize(Main::FontSize::Big), main->getFont());
    title->setFillColor(COLOR_FONT);
    title->setPosition(margin, margin);
    title->setSizeMax({box->getSize().x - margin * 3 - backWidth, main->getFontSize(Main::FontSize::Big) * 2.0f});
    box->add(title);

    // Explicit Back control: log view is a full-screen overlay and must be
    // dismissible without a physical keyboard, controller, or remote.
    backButton = new RoundRect({backWidth, backHeight}, std::round(6 * scale));
    backButton->setPosition(box->getSize().x - margin - backWidth, margin * 0.6f);
    backButton->setFillColor(COLOR_BG);
    box->add(backButton);

    backText = new Text(pplay::tr("Back"), main->getFontSize(Main::FontSize::Small), main->getFont());
    backText->setFillColor(COLOR_FONT);
    backText->setOrigin(Origin::Center);
    backText->setPosition(backWidth / 2, backHeight / 2);
    backButton->add(backText);

    hint = new Text("", main->getFontSize(Main::FontSize::Small), main->getFont());
    hint->setFillColor(COLOR_GRAY_LIGHT);
    hint->setOrigin(Origin::BottomLeft);
    hint->setPosition(margin, box->getSize().y - margin);
    box->add(hint);

    const unsigned int fontSize = main->getFontSize(Main::FontSize::XS);
    const float top = margin * 2 + (float) main->getFontSize(Main::FontSize::Big);
    const float height = box->getSize().y - top - margin * 2 - (float) main->getFontSize(Main::FontSize::Small);
    body = new Text("", fontSize, main->getFont());
    body->setFillColor(COLOR_FONT);
    body->setLineSpacingModifier((int) (2 * scale));
    body->setPosition(margin, top);
    bodySize = {box->getSize().x - margin * 2, height};
    body->setSizeMax(bodySize);
    box->add(body);
    maxLines = std::max(1, (int) (height / ((float) fontSize + 2 * scale) * 0.92f));

    scrollBar = new RectangleShape(Vector2f{std::max(2.0f, 3 * scale), 1});
    scrollBar->setFillColor(Color(255, 255, 255, 60));
    scrollBar->setPosition(box->getSize().x - margin / 2, top);
    box->add(scrollBar);

    LogView::setVisibility(Visibility::Hidden);
}

void LogView::load() {
    lines.clear();
    std::string text;
    std::string path = pplay::Utility::getLogPath();
    if (FILE *f = path.empty() ? nullptr : fopen(path.c_str(), "rb")) {
        fseek(f, 0, SEEK_END);
        long size = ftell(f);
        long from = std::max(0L, size - (long) LOG_TAIL_BYTES);
        fseek(f, from, SEEK_SET);
        text.resize((size_t) (size - from));
        text.resize(fread(&text[0], 1, text.size(), f));
        fclose(f);
        // a cut line, the bom
        if (from > 0) {
            size_t eol = text.find('\n');
            text.erase(0, eol == std::string::npos ? text.size() : eol + 1);
        } else if (text.compare(0, 3, "\xEF\xBB\xBF") == 0) {
            text.erase(0, 3);
        }
    }
    const float width = bodySize.x;
    size_t start = 0;
    while (start < text.size()) {
        size_t eol = text.find('\n', start);
        std::string line = text.substr(start, eol == std::string::npos ? std::string::npos : eol - start);
        start = eol == std::string::npos ? text.size() : eol + 1;
        // the time: date and milliseconds kept, the raw clock not
        size_t raw = line.find(" UTC (");
        size_t bar = raw == std::string::npos ? raw : line.find(") | ", raw);
        if (bar != std::string::npos) {
            line = line.substr(0, raw) + " " + line.substr(bar + 4);
        }
        std::string wrapped = pplay::TextWrap::wrap(main->getFont(), body->getCharacterSize(), line, width);
        size_t from = 0;
        while (true) {
            size_t nl = wrapped.find('\n', from);
            lines.push_back(wrapped.substr(from, nl == std::string::npos ? std::string::npos : nl - from));
            if (nl == std::string::npos) {
                break;
            }
            from = nl + 1;
        }
    }
    if (lines.empty()) {
        lines.emplace_back(pplay::tr("<Empty>"));
    }
    scrollState.configure(static_cast<float>(lines.size()), static_cast<float>(maxLines));
    scrollState.setOffset(static_cast<float>(std::max(0, static_cast<int>(lines.size()) - maxLines)));
}

void LogView::show() {
    using pplay::InputMap::buttonName;
    title->setString(pplay::tr("Log") + ": " + pplay::Utility::getLogPath());
    hint->setString(buttonName(Input::Up) + buttonName(Input::Down) + " / " + buttonName(Input::Left)
                    + buttonName(Input::Right) + ": " + pplay::tr("Scroll") + "   "
#ifndef __ANDROID__
                    // (a TV remote: no such key, Settings clears it)
                    + buttonName(Input::Y) + ": " + pplay::tr("Clear log") + "   "
#endif
                    + buttonName(Input::B) + ": " + pplay::tr("Back"));
    load();
    render();
    setVisibility(Visibility::Visible);
}

void LogView::render() {
    scrollState.configure(static_cast<float>(lines.size()), static_cast<float>(maxLines));
    const int first = static_cast<int>(scrollState.offset());
    std::string text;
    for (int i = first; i < static_cast<int>(lines.size()) && i < first + maxLines; i++) {
        text += (i > first ? "\n" : "") + (lines[i].empty() ? " " : lines[i]);
    }
    body->setString(text);

    float height = bodySize.y;
    if (!scrollState.canScroll()) {
        scrollBar->setVisibility(Visibility::Hidden);
        return;
    }
    const float barHeight = scrollState.thumbExtent(height, 24.0f * main->getScaling().y);
    scrollBar->setSize(scrollBar->getSize().x, barHeight);
    scrollBar->setPosition(scrollBar->getPosition().x,
        body->getPosition().y + scrollState.thumbOffset(height, barHeight, scrollState.offset()));
    scrollBar->setVisibility(Visibility::Visible);
}

bool LogView::onInput(c2d::Input::Player *players) {
    unsigned int keys = players[0].buttons;
    if (keys & Input::B) {
        pointerDown = pointerDragging = false;
        setVisibility(Visibility::Hidden);
        return true;
    }

    if (keys & Input::Touch) {
        const Vector2f position = players[0].touch;
        if (!pointerDown) {
            pointerDown = true;
            pointerDragging = false;
            pointerStart = pointerLast = position;
            pointerScrollRemainder = 0;
        } else {
            if (std::fabs(position.x - pointerStart.x) > 12 * main->getScaling().x
                || std::fabs(position.y - pointerStart.y) > 12 * main->getScaling().y) {
                pointerDragging = true;
            }
            if (pointerDragging) {
                const float rowHeight = std::max(1.0f, (float) body->getCharacterSize()
                                                            + 2 * main->getScaling().y);
                pointerScrollRemainder += pointerLast.y - position.y;
                int rows = (int) (pointerScrollRemainder / rowHeight);
                if (rows != 0) {
                    scrollState.scrollBy(static_cast<float>(rows));
                    pointerScrollRemainder -= rows * rowHeight;
                    render();
                }
            }
            pointerLast = position;
        }
        return true;
    }

    if (keys & pplay::InputMap::PointerUp) {
        const Vector2f position = players[0].touch;
        const bool wasDown = pointerDown;
        const bool dragged = pointerDragging;
        pointerDown = pointerDragging = false;
        pointerScrollRemainder = 0;
        if (wasDown && !dragged && pplay::PointerTransform::fromParent(position).child(*this).child(*box).child(*backButton).contains(*backButton)) {
            setVisibility(Visibility::Hidden);
        }
        return true;
    }

#ifndef __ANDROID__
    if (keys & Input::Y) {
        pplay::Utility::clearLog();
        main->getStatus()->show("Info", pplay::tr("Log cleared"));
        load();
        render();
        return true;
    }
#endif
    if (keys & (Input::Up | Input::Down)) {
        scrollState.scrollBy((keys & Input::Up) ? -1.0f : 1.0f);
    } else if (keys & (Input::Left | Input::Right | Input::LB | Input::RB)) {
        const float direction = (keys & (Input::Left | Input::LB)) ? -1.0f : 1.0f;
        scrollState.scrollBy(direction * static_cast<float>(std::max(1, maxLines - 1)));
    }
    render();
    return true;
}
