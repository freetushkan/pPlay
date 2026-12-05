#include <algorithm>
#include <cmath>

#include "wait_overlay.h"
#include "main.h"
#include "round_rect.h"
#include "skin.h"
#include "i18n.h"

using namespace c2d;

WaitOverlay::WaitOverlay(Main *m) : Rectangle({1, 1}), main(m) {
    setOrigin(Origin::TopLeft);
    setPosition(0, 0);
    setLayer(12000);

    backdrop = new RectangleShape(main->getBaseSize());
    backdrop->setPosition(-main->getHorizontalInsets().x, 0.0f);
    backdrop->setFillColor(Color(0, 0, 0, 176));
    add(backdrop);

    panel = new RoundRect({400, 96});
    panel->setOrigin(Origin::Center);
    panel->setFillColor(Color(30, 34, 40, 248));
    add(panel);

    icon = new pplay::IconSprite();
    icon->setOrigin(Origin::Center);
    icon->setFillColor(COLOR_FONT);
    icon->setAlpha(255);
    icon->add(new TweenRotation(360, 0, 1.4f, TweenLoop::Loop, TweenState::Playing));
    add(icon);

    messageText = new Text("", main->getFontSize(Main::FontSize::Medium), main->getFont());
    messageText->setFillColor(COLOR_FONT);
    messageText->setOrigin(Origin::Center);
    messageText->setOverflow(Text::Clamp);
    add(messageText);

    setVisibility(Visibility::Hidden, false);
}

void WaitOverlay::show(const std::string &message) {
    messageText->setString(message);
    textMaxWidth = -1;
    iconSize = -1;
    setVisibility(Visibility::Visible, false);
    layout();
}

void WaitOverlay::hide() {
    setVisibility(Visibility::Hidden, false);
}

void WaitOverlay::layout() {
    const Vector2f screen = main->getSize();
    const Vector2f scale = main->getScaling();
    const float width = std::max(1.0f, std::min(screen.x * 0.88f, 520.0f * scale.x));
    const unsigned int fontSize = main->getFontSize(Main::FontSize::Medium);
    const float height = std::max(88.0f * scale.y, static_cast<float>(fontSize) + 46.0f * scale.y);
    const Vector2f center(screen.x / 2.0f, screen.y / 2.0f);

    setSize(screen);
    backdrop->setSize(main->getBaseSize());
    backdrop->setPosition(-main->getHorizontalInsets().x, 0.0f);
    panel->setSize({width, height});
    panel->setPosition(center);

    const float wantedIconSize = std::round(26.0f * scale.y);
    if (std::fabs(wantedIconSize - iconSize) > 0.5f) {
        iconSize = wantedIconSize;
        icon->setIcon("wait.png", iconSize, true);
    }
    const float iconGap = 12.0f * scale.x;
    const float maxText = std::max(1.0f, width - 72.0f * scale.x - iconSize - iconGap);
    if (std::fabs(maxText - textMaxWidth) > 0.5f) {
        textMaxWidth = maxText;
        messageText->setSizeMax(textMaxWidth, 0);
    }
    messageText->setCharacterSize(fontSize);

    // Center the icon and the actual rendered label as one row. Positioning the
    // spinner at a fixed panel edge makes short messages look visibly off-centre.
    const float textWidth = std::max(0.0f, std::min(maxText, messageText->getLocalBounds().width));
    const float rowWidth = iconSize + iconGap + textWidth;
    const float rowLeft = center.x - rowWidth / 2.0f;
    icon->setPosition(rowLeft + iconSize / 2.0f, center.y);
    messageText->setPosition(rowLeft + iconSize + iconGap + textWidth / 2.0f, center.y);
}

void WaitOverlay::onUpdate() {
    if (!isVisible()) return;
    layout();
    Rectangle::onUpdate();
}
