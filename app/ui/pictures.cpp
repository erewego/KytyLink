#include "app/ui/pictures.h"

#include <algorithm>

namespace KytyLink {

void Pictures::Clear() {
	for (auto& e: m_entries) {
		EndTexture(*e.texture);
	}
	m_entries.clear();
}

void Pictures::BeginFrame() {
	m_frame++;
	m_new = 0;
	for (size_t i = m_entries.size(); i-- > 0;) {
		if (!StepTexture(*m_entries[i].texture)) {
			m_entries.erase(m_entries.begin() + static_cast<ptrdiff_t>(i));
		}
	}
	auto staying = static_cast<size_t>(std::count_if(m_entries.begin(), m_entries.end(), [](const auto& e) { return !e.texture->WantDestroyNextFrame; }));
	for (; staying > KEPT; staying--) {
		Entry* oldest = nullptr;
		for (auto& e: m_entries) {
			if (!e.texture->WantDestroyNextFrame && e.seen + 1 < m_frame && (oldest == nullptr || e.seen < oldest->seen)) {
				oldest = &e;
			}
		}
		if (oldest == nullptr) {
			break;
		}
		oldest->texture->WantDestroyNextFrame = true;
	}
}

void Pictures::LetAllGo() {
	for (auto& e: m_entries) {
		e.texture->WantDestroyNextFrame = true;
	}
}

ImTextureData* Pictures::Get(AppData& data, const std::string& title, int width, int height) {
	Entry* before = nullptr;
	for (auto& e: m_entries) {
		if (e.title == title && !e.texture->WantDestroyNextFrame) {
			before = &e;
		}
	}
	ImTextureData* old = nullptr;
	if (before != nullptr) {
		before->seen = m_frame;
		old          = before->texture.get();
		if (width <= before->width + before->width / 4) {
			return old;
		}
	}
	// (Until a larger one is there, the old one serves.)
	if (m_entries.size() >= MOST || m_new >= NEW_IN_FRAME) {
		return old;
	}
	TitlePicture picture;
	if (!data.Picture(title, Art::Icon, width, height, picture) || !IsRight(picture, MOST_ON_SIDE)) {
		return old;
	}
	if (before != nullptr) {
		before->texture->WantDestroyNextFrame = true;
	}
	if (const int by = std::min(picture.width / std::max(width, 1), picture.height / std::max(height, 1)); by >= 2) {
		Shrink(picture, by, false);
	}
	m_entries.push_back({title, width, NewTexture(picture), m_frame});
	m_new++;
	return m_entries.back().texture.get();
}

} // namespace KytyLink
