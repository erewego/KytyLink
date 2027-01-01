#ifndef KYTYLINK_APP_PLAYER_MENUPICTURE_H_
#define KYTYLINK_APP_PLAYER_MENUPICTURE_H_

#include "app/player/gpu.h"
#include "app/player/gpuMemory.h"
#include "app/playerFeed.h"

namespace KytyLink {

// The emulator's menu on the graphics card. Only what changed goes there. While there is none it has no memory.
class MenuPicture {
public:
	void Begin(Gpu& gpu) { m_gpu = &gpu; }
	void End(); // no frame may be out

	// True: something is different. Before the frame begins, and no other may be out.
	bool Take(PlayerFeed& feed, VkResult& result);
	void Record(); // into the frame

	[[nodiscard]] bool            Shown() const { return m_image.Is(); }
	[[nodiscard]] const GpuImage& Image() const { return m_image; }
	// OverlayHead::apart: all else is above it.
	[[nodiscard]] const OverlayArea& Apart() const { return m_apart; }
	[[nodiscard]] bool               IsOpen() const { return m_open; } // OverlayHead::wants_input

private:
	Gpu*          m_gpu = nullptr;
	GpuBuffer     m_room;
	GpuImage      m_image;
	OverlayChange m_change; // to be recorded, if it has a part
	OverlayArea   m_apart;
	bool          m_open  = false;
	bool          m_fresh = false; // nothing is in the image yet
};

} // namespace KytyLink

#endif // KYTYLINK_APP_PLAYER_MENUPICTURE_H_
