#ifndef KYTYLINK_APP_UI_PICTURES_H_
#define KYTYLINK_APP_UI_PICTURES_H_

#include "app/ui/data.h"
#include "app/ui/texture.h"

#include <imgui.h>

#include <string>
#include <vector>

namespace KytyLink {

// The titles' icons as textures, for tiles that are seen and some that were just now: 300 of them would take more memory than a video decoder.
class Pictures {
public:
	static constexpr size_t MOST         = 96; // a tall window shows 60 at once
	static constexpr size_t KEPT         = 40; // those that are not seen now go when there are more
	static constexpr int    NEW_IN_FRAME = 4; // each is copied to the graphics card
	static constexpr int    MOST_ON_SIDE = 2048;

	void Clear(); // before its ImGui context goes; the renderer has let go of all textures
	void BeginFrame();
	void LetAllGo();
	// Null: not there yet.
	ImTextureData* Get(AppData& data, const std::string& title, int width, int height);

	[[nodiscard]] size_t Count() const { return m_entries.size(); }

private:
	struct Entry {
		std::string title;
		int         width = 0; // as it was asked for
		Texture     texture;
		uint64_t    seen = 0;
	};
	std::vector<Entry> m_entries;
	uint64_t           m_frame = 0;
	int                m_new   = 0;
};

} // namespace KytyLink

#endif // KYTYLINK_APP_UI_PICTURES_H_
