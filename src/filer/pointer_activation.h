#pragma once
namespace pplay::FilerPointerActivation {
    enum class Source { Mouse, Touch };
    enum class Action { Focus, Open, ContextMenu };
    constexpr Action resolve(Source source, bool rowFocused, bool detailsFocused,
                             bool serviceEntry, bool longPress, bool doubleClick) {
        if (serviceEntry) return Action::Open;
        if (source == Source::Touch) {
            if (longPress) return Action::ContextMenu;
            return rowFocused && !detailsFocused ? Action::Open : Action::Focus;
        }
        return doubleClick ? Action::Open : Action::Focus;
    }
    constexpr Action contextMenu(bool serviceEntry) {
        return serviceEntry ? Action::Open : Action::ContextMenu;
    }
}
