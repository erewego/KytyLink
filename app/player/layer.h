#ifndef KYTYLINK_APP_PLAYER_LAYER_H_
#define KYTYLINK_APP_PLAYER_LAYER_H_

#include "app/player/fit.h"
#include "app/player/gpu.h"
#include "app/player/gpuMemory.h"
#include "protocol/pictureFacts.h"
#include "protocol/room.h"

#include <array>
#include <cstdint>
#include <span>

namespace KytyLink {

// Red from cr; green from cb and cr, taken away; blue from cb.
std::array<float, 4> MatrixOf(Colour colour);
// One triangle over all that is drawn on (`whole`, shaders/whole.vert), and each pixel by `shader`. `blend`: its colours are multiplied by their alpha, and
// go over what is there.
VkResult MakeWholePipeline(VkDevice device, VkPipelineLayout layout, VkShaderModule whole, VkShaderModule shader, const VkSpecializationInfo* special, bool blend,
                           VkFormat format, VkPipeline& pipeline);

// How layers are drawn: one for all of them.
class LayerPipes {
public:
	~LayerPipes() { End(); }

	VkResult Begin(Gpu& gpu);
	void     End();
	// The screen's pictures have this format from now on. No frame may be out.
	VkResult Onto(VkFormat format);

private:
	friend class Layer;
	static constexpr VkFormat BETWEEN = VK_FORMAT_R16G16B16A16_SFLOAT; // the filter goes below 0 and above 1

	VkResult Make(VkPipeline& pipeline, VkShaderModule shader, bool planes, bool blend, VkFormat format);

	Gpu*                      m_gpu     = nullptr;
	VkSampler                 m_sampler = VK_NULL_HANDLE;
	VkDescriptorSetLayout     m_set     = VK_NULL_HANDLE;
	VkPipelineLayout          m_layout  = VK_NULL_HANDLE;
	VkShaderModule            m_whole   = VK_NULL_HANDLE;
	VkShaderModule            m_source  = VK_NULL_HANDLE;
	VkShaderModule            m_down    = VK_NULL_HANDLE;
	std::array<VkPipeline, 2> m_across  = {}; // [planes]
	std::array<VkPipeline, 2> m_direct  = {}; // [planes]; without planes it is mixed with what is there
	std::array<VkPipeline, 2> m_second  = {}; // [planes], the same
	VkFormat                  m_format  = VK_FORMAT_UNDEFINED;
};

// One picture on the screen, the title's or the menu. Pixel for pixel when it is as large as its place, else scaled in two steps, across and then down, by a
// filter made for exactly that size (fit.h). The first step is kept, and done again only when the picture is another one.
class Layer {
public:
	~Layer() { End(); }

	VkResult Begin(Gpu& gpu, const LayerPipes& pipes);
	void     End();

	// What it is drawn on. A layer without planes is SDR, whatever that is.
	struct Target {
		bool  hdr        = false; // PQ
		float white_nits = 203;   // of SDR on it

		bool operator==(const Target&) const = default;
	};
	struct Source {
		bool                       planes = false; // else the first view alone: SDR colours, multiplied by their alpha
		std::array<VkImageView, 3> views  = {};
		uint32_t                   width  = 0; // what is shown of them, from the upper left corner on
		uint32_t                   height = 0;
		bool                       beside = false; // to the right of that comes something else
		Colour                     colour = Colour::Sdr709;
		bool                       full_colour = false; // all planes have the same size
		std::span<const uint8_t>   columns; // Axis::places
		std::span<const uint8_t>   rows;

		[[nodiscard]] uint32_t ShapeWidth() const { return columns.empty() ? width : static_cast<uint32_t>(columns.size() / 2); }
		[[nodiscard]] uint32_t ShapeHeight() const { return rows.empty() ? height : static_cast<uint32_t>(rows.size() / 2); }
	};
	// What is shown from now on, and where. Before the frame begins, and no other may be out.
	VkResult Set(const Source& source, const Placed& placed, const Target& target);
	void     Changed() { m_changed = true; } // the picture's pixels are others
	void     Hide() { m_placed = {}; }

	void Prepare(); // in the frame, before the screen is drawn on
	void Draw();    // while it is

private:
	friend class LayerPipes;
	struct Known { // what the filter was made for
		uint32_t width        = 0;
		uint32_t height       = 0;
		uint32_t screen_width = 0;
		uint32_t screen_height = 0;
		size_t   columns      = 0; // bytes
		size_t   rows         = 0;

		bool operator==(const Known&) const = default;
	};
	enum class Convert : int32_t { AsItIs = 0, SdrOnHdr = 1, HdrOnSdr = 2 }; // shaders/shown.glsl
	struct Push {
		std::array<float, 4>   colour      = {};
		std::array<float, 2>   chroma_most = {};
		std::array<int32_t, 2> offset      = {};
		std::array<int32_t, 2> last        = {};
		int32_t                taps        = 0;
		int32_t                from        = 0;
		int32_t                light       = 0;
		float                  white_nits  = 0;
		Convert                convert     = Convert::AsItIs;
		float                  chroma      = 0.5f;
	};
	static_assert(sizeof(Push) == 64);

	VkResult MakeFilters(const Source& source, const Known& known);
	void     Step(VkPipeline pipeline, const Push& push, const Placed& to);

	Gpu*              m_gpu       = nullptr;
	const LayerPipes* m_pipes     = nullptr;
	VkDescriptorPool  m_pool      = VK_NULL_HANDLE;
	VkDescriptorSet   m_set       = VK_NULL_HANDLE;
	GpuBuffer         m_filter;
	GpuImage          m_between;
	Room<uint8_t>     m_places; // the tables that the filter was made for
	Known             m_known;
	Placed            m_placed; // width 0: hidden
	Push              m_push;
	uint32_t          m_taps_across = 0;
	uint32_t          m_taps_down   = 0;
	bool              m_planes      = false;
	bool              m_scaled      = false;
	bool              m_changed     = true;
};

} // namespace KytyLink

#endif // KYTYLINK_APP_PLAYER_LAYER_H_
