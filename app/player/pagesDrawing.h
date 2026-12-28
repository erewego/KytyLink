#ifndef KYTYLINK_APP_PLAYER_PAGESDRAWING_H_
#define KYTYLINK_APP_PLAYER_PAGESDRAWING_H_

#include "app/player/gpu.h"

struct ImDrawData;
struct ImGuiContext;

namespace KytyLink {

// The app's pages by ImGui's own renderer for Vulkan. It lives in ImGui's context, which has to be the current one at each Draw and has to outlive End.
class PagesDrawing {
public:
	~PagesDrawing() { End(); }

	// ImGui wants to know before its first frame what its renderer can do, and that is before there is one.
	static void Announce(ImGuiContext& context);
	// Makes what is missing, for pictures of that format. Before the frame begins, and no other may be out. False: the renderer cannot be.
	bool Prepare(Gpu& gpu, VkFormat format);
	void End();
	// While the screen is drawn on. What went wrong is in Result().
	void Draw(ImDrawData& pages, VkCommandBuffer commands);
	// Nothing can be seen now, but the pages' textures have to be kept up all the same.
	void KeepUp(ImDrawData& pages);
	// The same number: it would be the same picture. 0: something is to be done for its textures, so it has to be drawn whatever it looks like.
	static uint64_t Print(const ImDrawData& pages);
	// Of ImGui's calls since the last look.
	static VkResult Result();

private:
	ImGuiContext* m_context = nullptr;
	VkFormat      m_format  = VK_FORMAT_UNDEFINED;
};

} // namespace KytyLink

#endif // KYTYLINK_APP_PLAYER_PAGESDRAWING_H_
