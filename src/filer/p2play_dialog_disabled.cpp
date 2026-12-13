#include "filer.h"
#include "p2play_dialog.h"

using namespace c2d;

P2PlayWaitScope::P2PlayWaitScope(Main *) {}
P2PlayWaitScope::~P2PlayWaitScope() = default;
void P2PlayWaitScope::hide() {}

P2PlayDialog::P2PlayDialog(Main *owner, const FloatRect &rect, Handler)
    : Dialog(owner, rect) {}
void P2PlayDialog::open(const std::string &title, const std::vector<DialogItem> &items,
                        const std::string &selection, bool preserveSelection, bool) {
    Dialog::open(title, items, selection, preserveSelection);
}
void P2PlayDialog::openContent(const std::string &title, const std::vector<DialogItem> &items,
                               const std::vector<DialogContentBlock> &content,
                               const std::string &selection, bool preserveSelection) {
    Dialog::open(title, items, content, selection, preserveSelection);
}
void P2PlayDialog::onUpdate() { Dialog::onUpdate(); }
void P2PlayDialog::onOptionSelection(DialogItem *) {}
bool P2PlayDialog::onOptionChange(DialogItem *, int) { return false; }
bool P2PlayDialog::onOptionSliderChange(DialogItem *, float, bool) { return false; }
void P2PlayDialog::onTextInputChange(DialogItem *, const std::string &) {}
void P2PlayDialog::onPointerBack() {}

using namespace c2d;
void Filer::ensureP2PlayDialog() {}
void Filer::showP2PlayDialog(const std::string &, const std::vector<DialogItem> &, const std::string &, bool) {}
void Filer::closeP2PlayDialog() {}
void Filer::openP2PlaySearchDialog(const std::string &, bool) {}
void Filer::openP2PlayPosterSearchDialog(const std::string &, const std::string &, const std::string &) {}
void Filer::rebuildP2PlayPosterSearchDialog() {}
void Filer::openP2PlayMarkDialog(const std::string &, const std::string &) {}
void Filer::rebuildP2PlayMarkDialog() {}
void Filer::rebuildP2PlaySearchDialog() {}
void Filer::openP2PlayListSelection() {}
void Filer::rebuildP2PlayListSelection() {}
void Filer::openP2PlayManageLists(bool) {}
void Filer::rebuildP2PlayManageListsDialog(bool) {}
void Filer::startP2PlayManageListsRefresh() {}
void Filer::applyP2PlayManageListsRefresh() {}
void Filer::openP2PlayListPolicy(const std::string &) {}
void Filer::rebuildP2PlayPolicyDialog() {}
void Filer::openP2PlaySortFilter(const std::string &) {}
void Filer::rebuildP2PlaySortFilterDialog() {}
void Filer::openP2PlayAddDialog(const std::string &) {}
void Filer::handleP2PlayDialogAction(const std::string &, const std::string &, int, int) {}
void Filer::searchP2PlayCatalog() {}
void Filer::loadP2PlaySearchHistory(const std::string &) {}
void Filer::saveP2PlaySearchHistory() {}
void Filer::rememberP2PlaySearchQuery(const std::string &) {}
std::vector<std::string> Filer::filteredP2PlaySearchHistory(const std::string &) const { return {}; }
void Filer::returnFromP2PlayManageLists() {}
void Filer::refreshP2PlayLibrarySelect(const std::string &, const std::string &) {}
void Filer::addP2PlayLink(const std::string &) {}
void Filer::addP2PlayFile(const std::string &) {}
void Filer::showP2PlayCatalogRecord(const std::string &, const std::string &) {}
void Filer::searchP2Play(const std::string &) {}
void Filer::showP2PlayRecord(const MediaFile &) {}

