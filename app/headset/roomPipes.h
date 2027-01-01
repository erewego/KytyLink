#ifndef KYTYLINK_APP_HEADSET_ROOMPIPES_H_
#define KYTYLINK_APP_HEADSET_ROOMPIPES_H_

#include "app/headset/headsetImage.h"
#include "app/headset/shownLight.h"
#include "app/player/gpu.h"
#include "app/player/gpuMemory.h"
#include "app/ui/data.h"
#include "protocol/pictureFacts.h"

#include <array>
#include <cstdint>
#include <span>

namespace KytyLink {

// Draws the title's picture, what hangs in front of it, the ray and its dot into the headset's images. Each of them whole: the runtime puts them into the room.
class RoomPipes {
public:
	~RoomPipes() { End(); }

	VkResult Begin(Gpu& gpu, VkFormat format);
	// The title's picture may also go into images like these, in HDR (HdrWay).
	VkResult AlsoHdr(VkFormat format) { return Make(m_pipes[TITLE_HDR], TitleShader(), format); }
	void     End();

	// Of the planes that the decoder made. Before the frame begins, and no other may be out: the tables are written into memory that it reads.
	VkResult SetTitle(const PictureFacts& facts, std::span<const uint8_t> tables, const std::array<GpuImage, 3>& planes);
	enum class Hanging : uint8_t { Menu, Pages, Count };
	void SetPicture(Hanging which, const GpuImage& picture);

	// Into the frame: all of `to`, which was taken.
	void DrawTitle(const HeadsetImage& to); // one layer: the flat picture; two: the eyes. As much of it as is used
	// With the filter of the window, or as it was before: four looks at each pixel, whatever falls on it. A picture of the very size is never changed.
	void Sharp(bool is) { m_sharp = is; }
	void Brighter(int steps) { m_steps = steps; } // shownLight.h
	void White(float nits) { m_white = nits; }    // of an HDR picture, that becomes white where the image has no HDR
	// A title's SDR pictures have the numbers of a screen of gamma 2.2, and its eyes those of the PS VR2's panel. False: of sRGB, all of them (shaders/eye.frag).
	void OfPanel(bool is) { m_panel = is; }
	// Of the picture that was set: so many pixels an even one has that is as fine all over as this one is where it is finest.
	[[nodiscard]] float FinestWidth() const { return m_finest[0]; }
	[[nodiscard]] float FinestHeight() const { return m_finest[1]; }
	// Over all of `to`. Of the same size it stays as it is, pixel for pixel; of a smaller one each pixel there is the mean of what it covers.
	void DrawPicture(Hanging which, const GpuImage& picture, const HeadsetImage& to);
	void DrawRay(const HeadsetImage& to) { DrawShape(RAY, to); }
	void DrawDot(const HeadsetImage& to) { DrawShape(DOT, to); }
	// The picture test (shaders/test.frag), into an image of this kind.
	VkResult ForTest(VkFormat format);
	void     DrawTest(const HeadsetImage& to);

	// How large a picture becomes that hangs in the room, `headset_pixels` wide. Where those are too few for it, it is made smaller before: a runtime mixes the nearest
	// pixels and would skip the others, so that small letters would sparkle with each move of the head. Never more than that needs, or the letters get blurred.
	static PictureSize SizeFor(PictureSize picture, float headset_pixels); // (0: not known yet)

private:
	enum Pipe : size_t { TITLE, TITLE_HDR, PICTURE, RAY, DOT, TEST, PIPES };
	enum Set : size_t { TITLE_SET, MENU_SET, PAGES_SET, SETS };

	enum class Way : int32_t { PixelForPixel, Plain, Sharp };

	struct TitlePush {
		std::array<float, 4> colour  = {};
		std::array<float, 2> coded   = {};
		std::array<float, 2> part    = {};
		std::array<float, 2> made    = {};
		float                left    = 0;
		int32_t              first   = 0;
		int32_t              columns = 0;
		int32_t              rows    = 0;
		Way                  way     = Way::PixelForPixel;
		float                noise   = 0;
		float                curve   = 1;
		int32_t              hdr     = 0; // shaders/eye.frag
		float                nits    = 0; // shaders/eye.frag
	};

	static std::span<const uint32_t> TitleShader();
	VkResult Make(VkPipeline& pipeline, std::span<const uint32_t> code, VkFormat format);
	void     Write(size_t set, uint32_t binding, VkImageView view);
	void     DrawShape(Pipe pipe, const HeadsetImage& to); // that needs to know nothing but the size
	void     Draw(Pipe pipe, size_t set, const void* push, uint32_t bytes, const HeadsetImage& to, uint32_t layer);

	Gpu*                              m_gpu     = nullptr;
	VkSampler                         m_sampler = VK_NULL_HANDLE;
	VkDescriptorSetLayout             m_set     = VK_NULL_HANDLE;
	VkPipelineLayout                  m_layout  = VK_NULL_HANDLE;
	VkDescriptorPool                  m_pool    = VK_NULL_HANDLE;
	VkShaderModule                    m_whole   = VK_NULL_HANDLE;
	std::array<VkPipeline, PIPES>     m_pipes   = {};
	std::array<VkDescriptorSet, SETS> m_sets    = {};
	GpuBuffer                         m_tables;
	TitlePush                         m_title;
	std::array<float, 2>              m_finest = {};
	int                               m_steps  = 0;
	float                             m_white  = SDR_WHITE_NITS;
	bool                              m_panel  = false;
	bool                              m_is_hdr = false; // the title's picture
	bool                              m_eyes   = false;
	uint32_t                          m_drawn  = 0; // titles' pictures
	bool                              m_sharp  = true;
	bool                              m_fine   = false; // the planes are finer than the headset's images
};

} // namespace KytyLink

#endif // KYTYLINK_APP_HEADSET_ROOMPIPES_H_
