#ifndef KYTYLINK_APP_UI_FOCUS_H_
#define KYTYLINK_APP_UI_FOCUS_H_

#include "app/ui/element.h"
#include "app/ui/events.h"

#include <span>

namespace KytyLink {

[[nodiscard]] inline bool TakesFocus(const Element& e) {
	return e.key != 0 && e.top && !e.by_pointer;
}

// The one that lies nearest in that direction, those that do `but` left out; -1: none.
int NextInDirection(std::span<const Element> elements, int from, Direction direction, Act but = Act::None);

// The nearest to a place among those that lie in `within`, whole ones first; -1: none.
int NearestTo(std::span<const Element> elements, const Rect& place, const Rect& within);

} // namespace KytyLink

#endif // KYTYLINK_APP_UI_FOCUS_H_
