#pragma once

#include <d2d1.h>
#include "core/search_and_actions.h"

namespace PortPeekUi {

// Renders a crisp monochrome Lucide-style outline icon (24x24 virtual grid)
// centered inside `bounds` using Direct2D vector primitives.
void DrawVectorIcon(
    ID2D1RenderTarget* rt,
    ID2D1Factory* factory,
    PortPeekCore::UiIconId icon,
    const D2D1_RECT_F& bounds,
    ID2D1Brush* brush,
    float strokeWidth = 1.45f);

} // namespace PortPeekUi
