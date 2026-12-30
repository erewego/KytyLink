#ifndef KYTYLINK_APP_HEADSET_HANDSLAYER_H_
#define KYTYLINK_APP_HEADSET_HANDSLAYER_H_

#include "app/headset/handModels.h"
#include "app/headset/headsetImage.h"
#include "app/player/gpu.h"
#include "app/player/gpuMemory.h"
#include "app/ui/ray.h"

#include <array>
#include <cstdint>
#include <memory>
#include <span>
#include <string>
#include <utility>
#include <vector>

namespace KytyLink {

// Draws the controllers, each as a layer of its own in front of the pages: seen by each eye from where it is, and no larger than the part of its view that the controller covers.
//
// On the graphics card that is at most two times three images of MOST_SIDE each way for both eyes, two more for drawing that a mobile card keeps in its tiles, and MOST_MODELS models. Nothing of it is made
// before controllers are to be seen for the first time, and from then on it stays, so that a panel opens without a hitch.
class HandsLayer {
public:
	static constexpr uint32_t MOST_SIDE = 640; // pixels. A controller at arm's length has about 500 in the finest headsets

	~HandsLayer() { End(); }

	// It lives on `gpu`; `format`: of the headset's images.
	void Begin(const Runtime& runtime, XrSession session, const Gpu& gpu, VkFormat format);
	void End();

	struct View { // of this picture
		std::array<XrView, 2> eyes;            // from the seat
		uint32_t              eye_width = 0;   // pixels of all that an eye sees
		Plane                 page;            // what is behind it is hidden
	};
	// Before the frame begins, and no other may be out. True: Record has something to do in it, and then Give is to be called after it went out.
	bool Prepare(std::span<const HandModels::Placed> hands, const View& view, VkResult& result);
	void Record(VkCommandBuffer commands);
	void Give();

	// That hand is there to be seen: its model is on the card, whether it is in view now or not.
	[[nodiscard]] bool IsReady(size_t hand) const { return m_ready[hand]; }
	[[nodiscard]] bool Works() const { return m_why.empty(); } // else no controllers can be drawn
	// From the farther to the nearer one. Good until the next call.
	std::span<const XrCompositionLayerBaseHeader* const> Layers(XrSpace seat);
	std::string TakeNews() { return std::exchange(m_news, {}); } // for the report; empty: none

private:
	struct Figures {
		uint32_t triangles = 0; // of the last picture, both eyes
		uint32_t draws     = 0;
		uint32_t pixels    = 0;
		size_t   bytes     = 0; // on the card, by what was asked for
	};
	enum Pipe : size_t { SOLID, CUT, PAGE, PIPES };

	struct Push {
		Matrix               to_eye = SAME;
		std::array<float, 4> view   = {};
		std::array<float, 4> colour = {};
		std::array<float, 4> up     = {};
	};
	static_assert(sizeof(Push) <= 128); // all that is sure to be there

	struct Mesh { // a model on the card
		std::shared_ptr<const HandModel>                model;
		GpuBuffer                                       numbers; // corners, then their order
		VkDeviceSize                                    order = 0;
		std::array<GpuImage, MOST_MODEL_PICTURES>       pictures;
		size_t                                          there = 0; // so many of them are
		VkDescriptorPool                                pool  = VK_NULL_HANDLE;
		std::vector<VkDescriptorSet>                    materials;
		bool                                            ready = false;
	};
	struct Cut { // of what an eye sees, in tangents
		float left = 0, right = 0, top = 0, bottom = 0;
	};
	struct Side { // a hand
		HeadsetImage                                    image;
		std::array<Cut, 2>                              cuts;
		std::array<XrPosef, 2>                          eyes;
		bool                                            draws  = false; // in this frame
		bool                                            seen   = false; // and in the last one
		float                                           away   = 0;     // metres
		std::vector<float>                              now;    // all that its picture goes by,
		std::vector<float>                              drawn;  // and as it was for the last one
		std::vector<const HandModel*>                   models; // of that one
		std::array<XrCompositionLayerProjectionView, 2> views;
		XrCompositionLayerProjection                    layer;
	};

	VkResult MakePipes();
	VkResult MakePipe(VkPipeline& pipe, Pipe kind, VkShaderModule vertex, VkShaderModule fragment);
	VkResult MakeTargets();
	Mesh*    Find(const HandModel* model);
	VkResult Bring(const std::shared_ptr<const HandModel>& model, std::span<const HandModels::Placed> hands); // one step of it
	VkResult MakeMaterials(Mesh& mesh);
	void     Forget(Mesh& mesh);
	void     Stop(const char* what, VkResult result);
	bool     Aim(Side& side, size_t hand, std::span<const HandModels::Placed> hands, const View& view);
	bool     IsStill(Side& side, size_t hand, std::span<const HandModels::Placed> hands, const View& view) const;
	void     Copy(VkCommandBuffer commands);
	void     DrawEye(VkCommandBuffer commands, size_t hand, size_t eye);
	void     DrawMesh(VkCommandBuffer commands, const HandModels::Placed& placed, const Matrix& to_eye, Push& push);

	const Runtime*                      m_runtime = nullptr;
	XrSession                           m_session = XR_NULL_HANDLE;
	const Gpu*                          m_gpu     = nullptr;
	VkFormat                            m_format  = VK_FORMAT_UNDEFINED;
	VkSampleCountFlagBits               m_samples = VK_SAMPLE_COUNT_1_BIT;
	VkSampler                           m_sampler = VK_NULL_HANDLE;
	VkDescriptorSetLayout               m_set     = VK_NULL_HANDLE;
	VkPipelineLayout                    m_layout  = VK_NULL_HANDLE;
	std::array<VkPipeline, PIPES>       m_pipes   = {};
	GpuImage                            m_colour; // of the pixels' parts
	GpuImage                            m_depth;
	GpuImage                            m_white; // for what has no picture
	bool                                m_whited = false;
	GpuBuffer                           m_plane; // the page's corners
	GpuBuffer                           m_staging;
	std::vector<std::unique_ptr<Mesh>>  m_meshes;
	Mesh*                               m_comes = nullptr; // a picture of it is copied in this frame
	std::array<Side, 2>                 m_sides;
	std::array<bool, 2>                 m_ready = {};
	std::span<const HandModels::Placed> m_hands; // as long as the frame is made
	Plane                               m_page;
	std::array<const XrCompositionLayerBaseHeader*, 2> m_layers = {};
	std::string                         m_why;
	std::string                         m_news;
	Figures                             m_figures;
	Figures                             m_said; // the most of them that the report has heard of
};

} // namespace KytyLink

#endif // KYTYLINK_APP_HEADSET_HANDSLAYER_H_
