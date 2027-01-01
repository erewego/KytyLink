#include "app/player/menuPicture.h"

namespace KytyLink {

void MenuPicture::End() {
	m_room.Release();
	m_image.Release();
	m_change = {};
	m_apart  = {};
	m_open   = false;
}

bool MenuPicture::Take(PlayerFeed& feed, VkResult& result) {
	result = VK_SUCCESS;
	OverlayChange change;
	if (!feed.TakeOverlay(m_room.Bytes(), change)) {
		return false;
	}
	if (change.Bytes() > m_room.Bytes().size()) { // nothing was taken
		if ((result = m_room.AtLeast(*m_gpu, change.Bytes(), VK_BUFFER_USAGE_TRANSFER_SRC_BIT)) != VK_SUCCESS) {
			return false; // it is there the next time, and there may be memory then
		}
		if (!feed.TakeOverlay(m_room.Bytes(), change)) {
			return false;
		}
		if (change.Bytes() > m_room.Bytes().size()) { // it has grown in between: the next time
			return false;
		}
	}
	if (change.width == 0) {
		const bool was = Shown();
		End();
		return was;
	}
	if (m_image.Width() != change.width || m_image.Height() != change.height) {
		if (change.x != 0 || change.y != 0 || change.part_width != change.width || change.part_height != change.height) {
			m_image.Release();
			feed.TakeOverlayAgain(); // it is not here, because there was no memory for it
			return true;
		}
		result  = m_image.Make(*m_gpu, change.width, change.height, VK_FORMAT_R8G8B8A8_UNORM, VK_IMAGE_USAGE_SAMPLED_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT);
		m_fresh = true;
		if (result != VK_SUCCESS) {
			return true;
		}
	}
	m_change = change;
	m_apart  = change.apart;
	m_open   = change.wants_input;
	return change.part_width != 0;
}

void MenuPicture::Record() {
	if (m_change.part_width == 0 || !m_image.Is()) {
		return;
	}
	Barrier(m_gpu->Commands(), m_image.Image(), m_fresh ? VK_IMAGE_LAYOUT_UNDEFINED : VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL);
	VkBufferImageCopy part {};
	part.imageSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1};
	part.imageOffset      = {static_cast<int32_t>(m_change.x), static_cast<int32_t>(m_change.y), 0};
	part.imageExtent      = {m_change.part_width, m_change.part_height, 1};
	vkCmdCopyBufferToImage(m_gpu->Commands(), m_room.Buffer(), m_image.Image(), VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &part);
	Barrier(m_gpu->Commands(), m_image.Image(), VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
	m_change = {};
	m_fresh  = false;
}

} // namespace KytyLink
