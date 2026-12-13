#include <cassert>
#include <initializer_list>
#include "dialog_scroll_layout.h"
int main() {
    for (float rowHeight : {38.0f,46.0f,62.0f,79.0f}) {
        for (float rowGap : {3.0f,6.0f,11.0f}) {
            const float step=rowHeight+rowGap;
            for (float viewportHeight=rowHeight; viewportHeight<900.0f; viewportHeight+=7.0f) {
                const int slots=static_cast<int>((viewportHeight+rowGap)/step);
                assert(slots>=0);
                for(int row=0;row<slots+2;++row) {
                    const float top=static_cast<float>(row)*step;
                    const bool visible=pplay::DialogScrollLayout::fullyVisible(top,rowHeight,0.0f,viewportHeight);
                    if(visible) assert(top+rowHeight<=viewportHeight+0.5f);
                }
                assert(!pplay::DialogScrollLayout::fullyVisible(
                    viewportHeight-rowHeight*0.5f,rowHeight,0.0f,viewportHeight));
            }
        }
    }
    return 0;
}
