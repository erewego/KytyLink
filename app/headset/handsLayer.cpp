#include "app/headset/handsLayer.h"

#include "app/headset/handControls.h"
#include "app/headset/modelPicture.h"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdio>
#include <cstring>

namespace KytyLink {

namespace {

constexpr uint32_t HAND_VERT[] = {
#include "app/headset/shaders/hand-vert.inc"
};
constexpr uint32_t HAND_FRAG[] = {
#include "app/headset/shaders/hand-frag.inc"
};

constexpr VkFormat DEPTH     = VK_FORMAT_D16_UNORM;
constexpr VkFormat PICTURE   = VK_FORMAT_R8G8B8A8_SRGB;
constexpr float    NEAR_M    = 0.05f; // shaders/hand.vert
constexpr float    GRID      = 16;    // the part that is drawn grows and moves in steps of so many pixels, so that a still controller does not shimmer
constexpr float    EDGE      = 2;     // pixels around it
constexpr float    COARSER   = 0.8f;
constexpr float    STILL     = 3e-4f; // of a metre, or of a turn's sine: what has moved less looks the same

VkResult MakeShader(VkDevice device, std::span<const uint32_t> code, VkShaderModule& shader) {
	const VkShaderModuleCreateInfo info {VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO, nullptr, 0, code.size_bytes(), code.data()};
	return vkCreateShaderModule(device, &info, nullptr, &shader);
}

void Turn(VkCommandBuffer commands, VkImage image, VkImageAspectFlags aspect, uint32_t levels, VkImageLayout from, VkImageLayout to) {
	VkImageMemoryBarrier2 barrier {VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER_2};
	barrier.srcStageMask        = VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT;
	barrier.srcAccessMask       = VK_ACCESS_2_MEMORY_WRITE_BIT;
	barrier.dstStageMask        = VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT;
	barrier.dstAccessMask       = VK_ACCESS_2_MEMORY_READ_BIT | VK_ACCESS_2_MEMORY_WRITE_BIT;
	barrier.oldLayout           = from;
	barrier.newLayout           = to;
	barrier.srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
	barrier.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
	barrier.image               = image;
	barrier.subresourceRange    = {aspect, 0, levels, 0, 1};
	VkDependencyInfo all {VK_STRUCTURE_TYPE_DEPENDENCY_INFO};
	all.imageMemoryBarrierCount = 1;
	all.pImageMemoryBarriers    = &barrier;
	vkCmdPipelineBarrier2(commands, &all);
}

} // namespace

void HandsLayer::Begin(const Runtime& runtime, XrSession session, const Gpu& gpu, VkFormat format) {
	End();
	m_runtime = &runtime;
	m_session = session;
	m_gpu     = &gpu;
	m_format  = format;
	// (These are made at the start with all others: a mobile card takes tens of milliseconds for one.)
	if (const VkResult r = MakePipes(); r != VK_SUCCESS) {
		Stop("the graphics card cannot draw them", r);
	}
}

VkResult HandsLayer::MakePipes() {
	VkDevice                 device = m_gpu->Device();
	VkPhysicalDeviceProperties card;
	vkGetPhysicalDeviceProperties(m_gpu->Physical(), &card);
	const auto four = [&](VkFormat format, VkImageUsageFlags usage) {
		VkImageFormatProperties can;
		return vkGetPhysicalDeviceImageFormatProperties(m_gpu->Physical(), format, VK_IMAGE_TYPE_2D, VK_IMAGE_TILING_OPTIMAL, usage | VK_IMAGE_USAGE_TRANSIENT_ATTACHMENT_BIT, 0, &can) == VK_SUCCESS &&
		       (can.sampleCounts & VK_SAMPLE_COUNT_4_BIT) != 0;
	};
	m_samples = four(m_format, VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT) && four(DEPTH, VK_IMAGE_USAGE_DEPTH_STENCIL_ATTACHMENT_BIT) ? VK_SAMPLE_COUNT_4_BIT : VK_SAMPLE_COUNT_1_BIT;

	VkSamplerCreateInfo sampler {VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO};
	sampler.magFilter = sampler.minFilter = VK_FILTER_LINEAR;
	sampler.mipmapMode                    = VK_SAMPLER_MIPMAP_MODE_LINEAR;
	sampler.maxLod                        = VK_LOD_CLAMP_NONE;
	VkResult r                            = vkCreateSampler(device, &sampler, nullptr, &m_sampler);
	if (r != VK_SUCCESS) {
		return r;
	}
	const VkDescriptorSetLayoutBinding    binding {0, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 1, VK_SHADER_STAGE_FRAGMENT_BIT, nullptr};
	const VkDescriptorSetLayoutCreateInfo set {VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO, nullptr, 0, 1, &binding};
	if ((r = vkCreateDescriptorSetLayout(device, &set, nullptr, &m_set)) != VK_SUCCESS) {
		return r;
	}
	const VkPushConstantRange        push {VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT, 0, sizeof(Push)};
	const VkPipelineLayoutCreateInfo layout {VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO, nullptr, 0, 1, &m_set, 1, &push};
	if ((r = vkCreatePipelineLayout(device, &layout, nullptr, &m_layout)) != VK_SUCCESS) {
		return r;
	}
	VkShaderModule vertex   = VK_NULL_HANDLE;
	VkShaderModule fragment = VK_NULL_HANDLE;
	if ((r = MakeShader(device, HAND_VERT, vertex)) == VK_SUCCESS && (r = MakeShader(device, HAND_FRAG, fragment)) == VK_SUCCESS) {
		for (const Pipe kind: {SOLID, CUT, PAGE}) {
			r = r == VK_SUCCESS ? MakePipe(m_pipes[kind], kind, vertex, fragment) : r;
		}
	}
	vkDestroyShaderModule(device, vertex, nullptr);
	vkDestroyShaderModule(device, fragment, nullptr);
	return r;
}

VkResult HandsLayer::MakePipe(VkPipeline& pipe, Pipe kind, VkShaderModule vertex, VkShaderModule fragment) {
	const VkBool32                        cut = kind == CUT ? VK_TRUE : VK_FALSE;
	const VkSpecializationMapEntry        entry {0, 0, sizeof(cut)};
	const VkSpecializationInfo            special {1, &entry, sizeof(cut), &cut};
	const VkPipelineShaderStageCreateInfo stages[2] {{VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO, nullptr, 0, VK_SHADER_STAGE_VERTEX_BIT, vertex, "main", nullptr},
	                                                 {VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO, nullptr, 0, VK_SHADER_STAGE_FRAGMENT_BIT, fragment, "main", &special}};
	using Vertex = HandModel::Vertex;
	const VkVertexInputBindingDescription   from {0, sizeof(Vertex), VK_VERTEX_INPUT_RATE_VERTEX};
	const VkVertexInputAttributeDescription parts[3] {{0, 0, VK_FORMAT_R32G32B32_SFLOAT, offsetof(Vertex, at)}, {1, 0, VK_FORMAT_R8G8B8A8_SNORM, offsetof(Vertex, normal)}, {2, 0, VK_FORMAT_R32G32_SFLOAT, offsetof(Vertex, uv)}};
	const VkPipelineVertexInputStateCreateInfo input {VK_STRUCTURE_TYPE_PIPELINE_VERTEX_INPUT_STATE_CREATE_INFO, nullptr, 0, 1, &from, 3, parts};
	VkPipelineInputAssemblyStateCreateInfo     assembly {VK_STRUCTURE_TYPE_PIPELINE_INPUT_ASSEMBLY_STATE_CREATE_INFO};
	assembly.topology = VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST;
	VkPipelineViewportStateCreateInfo view {VK_STRUCTURE_TYPE_PIPELINE_VIEWPORT_STATE_CREATE_INFO};
	view.viewportCount = view.scissorCount = 1;
	VkPipelineRasterizationStateCreateInfo raster {VK_STRUCTURE_TYPE_PIPELINE_RASTERIZATION_STATE_CREATE_INFO};
	raster.lineWidth = 1.0f;
	VkPipelineMultisampleStateCreateInfo samples {VK_STRUCTURE_TYPE_PIPELINE_MULTISAMPLE_STATE_CREATE_INFO};
	samples.rasterizationSamples = m_samples;
	VkPipelineDepthStencilStateCreateInfo depth {VK_STRUCTURE_TYPE_PIPELINE_DEPTH_STENCIL_STATE_CREATE_INFO};
	depth.depthTestEnable = depth.depthWriteEnable = VK_TRUE;
	depth.depthCompareOp                           = VK_COMPARE_OP_LESS;
	VkPipelineColorBlendAttachmentState mix {};
	mix.colorWriteMask = kind == PAGE ? 0 : VK_COLOR_COMPONENT_R_BIT | VK_COLOR_COMPONENT_G_BIT | VK_COLOR_COMPONENT_B_BIT | VK_COLOR_COMPONENT_A_BIT;
	VkPipelineColorBlendStateCreateInfo mixes {VK_STRUCTURE_TYPE_PIPELINE_COLOR_BLEND_STATE_CREATE_INFO};
	mixes.attachmentCount = 1;
	mixes.pAttachments    = &mix;
	constexpr VkDynamicState         CHANGES[4] {VK_DYNAMIC_STATE_VIEWPORT, VK_DYNAMIC_STATE_SCISSOR, VK_DYNAMIC_STATE_CULL_MODE, VK_DYNAMIC_STATE_FRONT_FACE};
	VkPipelineDynamicStateCreateInfo changes {VK_STRUCTURE_TYPE_PIPELINE_DYNAMIC_STATE_CREATE_INFO};
	changes.dynamicStateCount = 4;
	changes.pDynamicStates    = CHANGES;
	VkPipelineRenderingCreateInfo onto {VK_STRUCTURE_TYPE_PIPELINE_RENDERING_CREATE_INFO};
	onto.colorAttachmentCount    = 1;
	onto.pColorAttachmentFormats = &m_format;
	onto.depthAttachmentFormat   = DEPTH;
	VkGraphicsPipelineCreateInfo info {VK_STRUCTURE_TYPE_GRAPHICS_PIPELINE_CREATE_INFO, &onto};
	info.stageCount          = 2;
	info.pStages             = stages;
	info.pVertexInputState   = &input;
	info.pInputAssemblyState = &assembly;
	info.pViewportState      = &view;
	info.pRasterizationState = &raster;
	info.pMultisampleState   = &samples;
	info.pDepthStencilState  = &depth;
	info.pColorBlendState    = &mixes;
	info.pDynamicState       = &changes;
	info.layout              = m_layout;
	return vkCreateGraphicsPipelines(m_gpu->Device(), VK_NULL_HANDLE, 1, &info, nullptr, &pipe);
}

VkResult HandsLayer::MakeTargets() {
	if (m_depth.Is()) {
		return VK_SUCCESS;
	}
	VkResult r = VK_SUCCESS;
	if (m_samples != VK_SAMPLE_COUNT_1_BIT) {
		r = m_colour.Make(*m_gpu, MOST_SIDE, MOST_SIDE, m_format, VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_TRANSIENT_ATTACHMENT_BIT, 1, m_samples);
	}
	using Vertex                        = HandModel::Vertex;
	constexpr std::array<Vertex, 4>   CORNERS = {{{.at = {-0.5f, -0.5f, 0}}, {.at = {0.5f, -0.5f, 0}}, {.at = {0.5f, 0.5f, 0}}, {.at = {-0.5f, 0.5f, 0}}}};
	constexpr std::array<uint32_t, 6> ORDER   = {0, 1, 2, 0, 2, 3};
	if (r != VK_SUCCESS || (r = m_plane.AtLeast(*m_gpu, sizeof(CORNERS) + sizeof(ORDER), VK_BUFFER_USAGE_VERTEX_BUFFER_BIT | VK_BUFFER_USAGE_INDEX_BUFFER_BIT)) != VK_SUCCESS ||
	    (r = m_white.Make(*m_gpu, 1, 1, PICTURE, VK_IMAGE_USAGE_TRANSFER_DST_BIT | VK_IMAGE_USAGE_SAMPLED_BIT)) != VK_SUCCESS) {
		return r;
	}
	std::memcpy(m_plane.Bytes().data(), CORNERS.data(), sizeof(CORNERS));
	std::memcpy(m_plane.Bytes().data() + sizeof(CORNERS), ORDER.data(), sizeof(ORDER));
	return m_depth.Make(*m_gpu, MOST_SIDE, MOST_SIDE, DEPTH, VK_IMAGE_USAGE_DEPTH_STENCIL_ATTACHMENT_BIT | VK_IMAGE_USAGE_TRANSIENT_ATTACHMENT_BIT, 1, m_samples);
}

void HandsLayer::Forget(Mesh& mesh) {
	vkDestroyDescriptorPool(m_gpu->Device(), std::exchange(mesh.pool, VK_NULL_HANDLE), nullptr);
}

void HandsLayer::End() {
	if (m_gpu == nullptr) {
		return;
	}
	VkDevice device = m_gpu->Device();
	for (auto& side: m_sides) {
		side.image.Release();
		side.draws = side.seen = false;
	}
	for (auto& mesh: m_meshes) {
		Forget(*mesh);
	}
	m_meshes.clear();
	for (auto* const image: {&m_colour, &m_depth, &m_white}) {
		image->Release();
	}
	m_plane.Release();
	m_staging.Release();
	for (auto& pipe: m_pipes) {
		vkDestroyPipeline(device, std::exchange(pipe, VK_NULL_HANDLE), nullptr);
	}
	vkDestroyPipelineLayout(device, std::exchange(m_layout, VK_NULL_HANDLE), nullptr);
	vkDestroyDescriptorSetLayout(device, std::exchange(m_set, VK_NULL_HANDLE), nullptr);
	vkDestroySampler(device, std::exchange(m_sampler, VK_NULL_HANDLE), nullptr);
	m_whited  = false;
	m_comes   = nullptr;
	m_ready   = {};
	m_hands   = {};
	m_figures = {};
	m_said    = {};
	m_why.clear();
	m_gpu = nullptr;
}

// Without it all goes on as it would without controllers to be seen.
void HandsLayer::Stop(const char* what, VkResult result) {
	const auto* const gpu     = m_gpu;
	const auto* const runtime = m_runtime;
	End();
	m_gpu     = gpu;
	m_runtime = runtime;
	m_why     = std::string(what) + (result != VK_SUCCESS ? " (" + std::to_string(static_cast<int>(result)) + ")" : "");
	m_news    = "their models were to be shown, and the beam alone is: " + m_why;
}

HandsLayer::Mesh* HandsLayer::Find(const HandModel* model) {
	const auto at = std::ranges::find_if(m_meshes, [&](const auto& mesh) { return mesh->model.get() == model; });
	return at != m_meshes.end() ? at->get() : nullptr;
}

VkResult HandsLayer::MakeMaterials(Mesh& mesh) {
	VkDevice                         device = m_gpu->Device();
	const auto                       count  = static_cast<uint32_t>(mesh.model->materials.size());
	const VkDescriptorPoolSize       size {VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, count};
	const VkDescriptorPoolCreateInfo pool {VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO, nullptr, 0, count, 1, &size};
	VkResult                         r = vkCreateDescriptorPool(device, &pool, nullptr, &mesh.pool);
	if (r != VK_SUCCESS) {
		mesh.pool = VK_NULL_HANDLE;
		return r;
	}
	const std::vector<VkDescriptorSetLayout> alike(count, m_set);
	const VkDescriptorSetAllocateInfo        sets {VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO, nullptr, mesh.pool, count, alike.data()};
	mesh.materials.resize(count);
	if ((r = vkAllocateDescriptorSets(device, &sets, mesh.materials.data())) != VK_SUCCESS) {
		return r;
	}
	for (uint32_t i = 0; i < count; i++) {
		const int                   which = mesh.model->materials[i].picture;
		const VkDescriptorImageInfo image {m_sampler, which >= 0 ? mesh.pictures[static_cast<size_t>(which)].View() : m_white.View(), VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL};
		const VkWriteDescriptorSet  write {VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, nullptr, mesh.materials[i], 0, 0, 1, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, &image, nullptr, nullptr};
		vkUpdateDescriptorSets(device, 1, &write, 0, nullptr);
	}
	mesh.ready = true;
	return VK_SUCCESS;
}

// The corners, then a picture with each frame: a few megabytes at once would be felt.
VkResult HandsLayer::Bring(const std::shared_ptr<const HandModel>& model, std::span<const HandModels::Placed> hands) {
	Mesh* mesh = Find(model.get());
	if (mesh == nullptr) {
		if (m_meshes.size() >= HandModels::MOST_MODELS) {
			const auto old = std::ranges::find_if(m_meshes, [&](const auto& m) { return std::ranges::find(hands, m->model, &HandModels::Placed::model) == hands.end(); });
			if (old == m_meshes.end()) {
				return VK_SUCCESS; // (HandModels never shows more than there is room for)
			}
			Forget(**old);
			m_meshes.erase(old);
		}
		mesh              = m_meshes.emplace_back(std::make_unique<Mesh>()).get();
		mesh->model       = model;
		const auto corners = std::as_bytes(std::span(model->vertices));
		const auto order   = std::as_bytes(std::span(model->indices));
		mesh->order        = corners.size();
		const VkResult r   = mesh->numbers.AtLeast(*m_gpu, corners.size() + order.size(), VK_BUFFER_USAGE_VERTEX_BUFFER_BIT | VK_BUFFER_USAGE_INDEX_BUFFER_BIT);
		if (r == VK_SUCCESS) {
			std::memcpy(mesh->numbers.Bytes().data(), corners.data(), corners.size());
			std::memcpy(mesh->numbers.Bytes().data() + corners.size(), order.data(), order.size());
		}
		return r;
	}
	if (mesh->there == model->pictures.size()) {
		m_staging.Release();
		return MakeMaterials(*mesh);
	}
	const auto& picture = model->pictures[mesh->there];
	VkResult    r       = mesh->pictures[mesh->there].Make(*m_gpu, picture.width, picture.height, PICTURE, VK_IMAGE_USAGE_TRANSFER_DST_BIT | VK_IMAGE_USAGE_SAMPLED_BIT, LevelsOf(picture.width, picture.height));
	if (r == VK_SUCCESS && (r = m_staging.AtLeast(*m_gpu, picture.levels.size(), VK_BUFFER_USAGE_TRANSFER_SRC_BIT)) == VK_SUCCESS) {
		std::memcpy(m_staging.Bytes().data(), picture.levels.data(), picture.levels.size());
		m_comes = mesh;
	}
	return r;
}

// The part of each eye's view that the hand covers. Both have one size, in pixels, because they are two layers of one image. False: neither sees it.
bool HandsLayer::Aim(Side& side, size_t hand, std::span<const HandModels::Placed> hands, const View& view) {
	std::array<Cut, 2>  cuts;
	std::array<bool, 2> sees = {};
	float               away = 1000;
	for (size_t eye = 0; eye < 2; eye++) {
		const auto&  fov    = view.eyes[eye].fov;
		const Cut    whole  = {std::tan(fov.angleLeft), std::tan(fov.angleRight), std::tan(fov.angleUp), std::tan(fov.angleDown)};
		const Matrix to_eye = Of(Inverse(FromXr(view.eyes[eye].pose)));
		Cut          cut    = {1e6f, -1e6f, -1e6f, 1e6f};
		bool         ahead  = false; // some of it
		bool         here   = false; // and some of it is not
		for (const auto& placed: hands) {
			for (size_t i = 0; placed.hand == hand && i < placed.places.size(); i++) {
				const auto& joint = placed.model->joints[i];
				if (placed.hidden[i] != 0 || joint.least == joint.most) {
					continue;
				}
				const Matrix place = Times(to_eye, placed.places[i]);
				for (uint32_t corner = 0; corner < 8; corner++) {
					const Vector3 p = Moved(place, {(corner & 1u) != 0 ? joint.most[0] : joint.least[0], (corner & 2u) != 0 ? joint.most[1] : joint.least[1], (corner & 4u) != 0 ? joint.most[2] : joint.least[2]});
					away            = std::min(away, std::hypot(p[0], p[1], p[2]));
					if (!(-p[2] > NEAR_M)) {
						here = true;
						continue;
					}
					ahead      = true;
					cut.left   = std::min(cut.left, p[0] / -p[2]);
					cut.right  = std::max(cut.right, p[0] / -p[2]);
					cut.bottom = std::min(cut.bottom, p[1] / -p[2]);
					cut.top    = std::max(cut.top, p[1] / -p[2]);
				}
			}
		}
		if (ahead && here) { // it reaches past the eye: it may be anywhere in its view
			cut = whole;
		}
		sees[eye] = ahead && whole.right > whole.left && whole.top > whole.bottom && cut.left < whole.right && cut.right > whole.left && cut.bottom < whole.top && cut.top > whole.bottom;
		cuts[eye] = {std::clamp(cut.left, whole.left, std::max(whole.left, whole.right)), std::clamp(cut.right, whole.left, std::max(whole.left, whole.right)),
		             std::clamp(cut.top, whole.bottom, std::max(whole.bottom, whole.top)), std::clamp(cut.bottom, whole.bottom, std::max(whole.bottom, whole.top))};
	}
	if (!sees[0] && !sees[1]) {
		return false;
	}
	const auto& fov    = view.eyes[0].fov;
	const auto  most   = static_cast<float>(MOST_SIDE);
	float       finest = static_cast<float>(view.eye_width) / (std::tan(fov.angleRight) - std::tan(fov.angleLeft)); // pixels for a tangent of 1
	float       width  = 0;
	float       height = 0;
	const auto  low    = [&](float at) { return std::floor((at * finest - EDGE) / GRID) * GRID; };
	const auto  high   = [&](float at) { return std::ceil((at * finest + EDGE) / GRID) * GRID; };
	while (true) {
		width = height = 0;
		for (const auto& cut: cuts) {
			width  = std::max(width, high(cut.right) - low(cut.left));
			height = std::max(height, high(cut.top) - low(cut.bottom));
		}
		if (width <= most && height <= most) {
			break;
		}
		finest *= COARSER; // so near that its pixels are large in any case
	}
	if (!std::isfinite(width) || !std::isfinite(height) || width < 1 || height < 1) {
		return false;
	}
	for (size_t eye = 0; eye < 2; eye++) {
		const float left   = low(cuts[eye].left);
		const float bottom = low(cuts[eye].bottom);
		side.cuts[eye]     = {left / finest, (left + width) / finest, (bottom + height) / finest, bottom / finest};
		side.eyes[eye]     = view.eyes[eye].pose;
	}
	side.away = away;
	side.image.Use(static_cast<uint32_t>(width), static_cast<uint32_t>(height));
	return true;
}

// Nobody would see a difference to its last picture: a controller lies there, and whoever wears the headset only reads. The headset's software goes on showing that one where it belongs, and the battery lasts.
bool HandsLayer::IsStill(Side& side, size_t hand, std::span<const HandModels::Placed> hands, const View& view) const {
	const auto add = [&](const auto& numbers) { side.now.insert(side.now.end(), numbers.begin(), numbers.end()); };
	bool       same = side.seen;
	size_t     i    = 0;
	side.now.clear();
	for (const auto& eye: view.eyes) {
		const Pose pose = FromXr(eye.pose);
		add(pose.position);
		add(pose.orientation);
		add(std::array {eye.fov.angleLeft, eye.fov.angleRight, eye.fov.angleUp, eye.fov.angleDown});
	}
	add(view.page.centre.position);
	add(std::array {view.page.width, view.page.height});
	for (const auto& placed: hands) {
		if (placed.hand != hand) {
			continue;
		}
		same = same && i < side.models.size() && side.models[i] == placed.model.get();
		i++;
		for (size_t joint = 0; joint < placed.places.size(); joint++) {
			add(placed.places[joint]);
			side.now.push_back(static_cast<float>(placed.hidden[joint]));
		}
	}
	return same && i == side.models.size() && std::ranges::equal(side.now, side.drawn, [](float a, float b) { return std::abs(a - b) < STILL; });
}

bool HandsLayer::Prepare(std::span<const HandModels::Placed> hands, const View& view, VkResult& result) {
	result    = VK_SUCCESS;
	m_comes   = nullptr;
	m_ready   = {};
	m_hands   = hands;
	m_page    = view.page;
	m_figures = {};
	for (auto& side: m_sides) {
		side.draws = false;
	}
	const auto fails = [&](const char* what, VkResult r) {
		if (r != VK_SUCCESS) {
			result = r == VK_ERROR_DEVICE_LOST ? r : VK_SUCCESS;
			Stop(what, r);
		}
		return r != VK_SUCCESS;
	};
	if (m_gpu == nullptr || !Works()) {
		return false;
	}
	if (hands.empty()) {
		for (auto& side: m_sides) {
			side.seen = false;
		}
		return false;
	}
	if (fails("there is no memory to draw them", MakeTargets())) {
		return false;
	}
	for (const auto& placed: hands) {
		const Mesh* const mesh = Find(placed.model.get());
		if (mesh == nullptr || !mesh->ready) {
			if (fails("there is no memory for their models", Bring(placed.model, hands))) {
				return false;
			}
			break;
		}
	}
	bool any = m_comes != nullptr || !m_whited;
	for (size_t hand = 0; hand < 2; hand++) {
		auto&  side  = m_sides[hand];
		size_t there = 0;
		size_t ready = 0;
		for (const auto& placed: hands) {
			const Mesh* const mesh = placed.hand == hand ? Find(placed.model.get()) : nullptr;
			there += placed.hand == hand ? 1 : 0;
			ready += mesh != nullptr && mesh->ready ? 1 : 0;
		}
		m_ready[hand] = there != 0 && ready == there;
		if (!m_ready[hand]) {
			side.seen = false;
			continue;
		}
		XrResult r = side.image.Fit(m_runtime->Calls(), m_session, *m_gpu, m_format, MOST_SIDE, MOST_SIDE, 2);
		if (XR_FAILED(r)) {
			const std::string why = "the headset gives no image for them: " + m_runtime->Calls().Name(m_runtime->Instance(), r);
			Stop(why.c_str(), VK_SUCCESS);
			return false;
		}
		if (IsStill(side, hand, hands, view)) {
			continue;
		}
		if (!Aim(side, hand, hands, view)) {
			side.seen = false;
			continue;
		}
		side.draws = side.image.Take(r); // (else the last one is seen once more, from where it was drawn)
		if (side.draws) {
			std::swap(side.drawn, side.now);
			side.models.clear();
			for (const auto& placed: hands) {
				placed.hand == hand ? side.models.push_back(placed.model.get()) : void();
			}
		}
		any        = any || side.draws;
	}
	return any;
}

void HandsLayer::Copy(VkCommandBuffer commands) {
	if (!std::exchange(m_whited, true)) {
		constexpr VkClearColorValue       WHITE = {{1, 1, 1, 1}};
		constexpr VkImageSubresourceRange ALL   = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1};
		Turn(commands, m_white.Image(), VK_IMAGE_ASPECT_COLOR_BIT, 1, VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL);
		vkCmdClearColorImage(commands, m_white.Image(), VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, &WHITE, 1, &ALL);
		Turn(commands, m_white.Image(), VK_IMAGE_ASPECT_COLOR_BIT, 1, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
	}
	if (m_comes == nullptr) {
		return;
	}
	const auto&                    image  = m_comes->pictures[m_comes->there];
	const uint32_t                 levels = LevelsOf(image.Width(), image.Height());
	std::vector<VkBufferImageCopy> copies(levels);
	VkDeviceSize                   from   = 0;
	uint32_t                       width  = image.Width();
	uint32_t                       height = image.Height();
	for (uint32_t level = 0; level < levels; level++) {
		copies[level]                  = {};
		copies[level].bufferOffset     = from;
		copies[level].imageSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, level, 0, 1};
		copies[level].imageExtent      = {width, height, 1};
		from += VkDeviceSize {width} * height * 4;
		width  = std::max(width / 2, 1u);
		height = std::max(height / 2, 1u);
	}
	Turn(commands, image.Image(), VK_IMAGE_ASPECT_COLOR_BIT, levels, VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL);
	vkCmdCopyBufferToImage(commands, m_staging.Buffer(), image.Image(), VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, levels, copies.data());
	Turn(commands, image.Image(), VK_IMAGE_ASPECT_COLOR_BIT, levels, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
	m_comes->there++;
}

void HandsLayer::DrawMesh(VkCommandBuffer commands, const HandModels::Placed& placed, const Matrix& to_eye, Push& push) {
	const Mesh&            mesh  = *Find(placed.model.get());
	const auto&            model = *mesh.model;
	const VkBuffer         buffer = mesh.numbers.Buffer();
	constexpr VkDeviceSize BEGIN  = 0;
	vkCmdBindVertexBuffers(commands, 0, 1, &buffer, &BEGIN);
	vkCmdBindIndexBuffer(commands, buffer, mesh.order, VK_INDEX_TYPE_UINT32);
	for (const auto& part: model.parts) {
		if (placed.hidden[part.joint] != 0) {
			continue;
		}
		const auto& material = model.materials[part.material];
		push.to_eye          = Times(to_eye, placed.places[part.joint]);
		push.colour          = material.colour;
		push.up[3]           = material.cut;
		vkCmdBindPipeline(commands, VK_PIPELINE_BIND_POINT_GRAPHICS, m_pipes[material.cut > 0 ? CUT : SOLID]);
		vkCmdSetCullMode(commands, material.both_sides ? VK_CULL_MODE_NONE : VK_CULL_MODE_BACK_BIT);
		vkCmdSetFrontFace(commands, Volume(push.to_eye) < 0 ? VK_FRONT_FACE_CLOCKWISE : VK_FRONT_FACE_COUNTER_CLOCKWISE);
		vkCmdBindDescriptorSets(commands, VK_PIPELINE_BIND_POINT_GRAPHICS, m_layout, 0, 1, &mesh.materials[part.material], 0, nullptr);
		vkCmdPushConstants(commands, m_layout, VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT, 0, sizeof(push), &push);
		vkCmdDrawIndexed(commands, part.count, 1, part.first, 0, 0);
		m_figures.draws++;
		m_figures.triangles += part.count / 3;
	}
}

void HandsLayer::DrawEye(VkCommandBuffer commands, size_t hand, size_t eye) {
	const auto& side  = m_sides[hand];
	const auto& image = side.image;
	const bool  parts = m_samples != VK_SAMPLE_COUNT_1_BIT;
	if (parts) {
		Turn(commands, m_colour.Image(), VK_IMAGE_ASPECT_COLOR_BIT, 1, VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL);
	}
	Turn(commands, m_depth.Image(), VK_IMAGE_ASPECT_DEPTH_BIT, 1, VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_DEPTH_ATTACHMENT_OPTIMAL);
	VkRenderingAttachmentInfo onto {VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_INFO};
	onto.imageView   = parts ? m_colour.View() : image.View(static_cast<uint32_t>(eye));
	onto.imageLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
	onto.loadOp      = VK_ATTACHMENT_LOAD_OP_CLEAR; // clear, and no colour
	onto.storeOp     = parts ? VK_ATTACHMENT_STORE_OP_DONT_CARE : VK_ATTACHMENT_STORE_OP_STORE;
	if (parts) {
		onto.resolveMode        = VK_RESOLVE_MODE_AVERAGE_BIT;
		onto.resolveImageView   = image.View(static_cast<uint32_t>(eye));
		onto.resolveImageLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
	}
	VkRenderingAttachmentInfo depth {VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_INFO};
	depth.imageView                     = m_depth.View();
	depth.imageLayout                   = VK_IMAGE_LAYOUT_DEPTH_ATTACHMENT_OPTIMAL;
	depth.loadOp                        = VK_ATTACHMENT_LOAD_OP_CLEAR;
	depth.storeOp                       = VK_ATTACHMENT_STORE_OP_DONT_CARE;
	depth.clearValue.depthStencil.depth = 1;
	VkRenderingInfo info {VK_STRUCTURE_TYPE_RENDERING_INFO};
	// (A pixel beyond what is used: the runtime mixes neighbours, also at its edge.)
	info.renderArea           = {{0, 0}, {std::min(image.UsedWidth() + 1, image.Width()), std::min(image.UsedHeight() + 1, image.Height())}};
	info.layerCount           = 1;
	info.colorAttachmentCount = 1;
	info.pColorAttachments    = &onto;
	info.pDepthAttachment     = &depth;
	const VkViewport   screen {0, 0, static_cast<float>(image.UsedWidth()), static_cast<float>(image.UsedHeight()), 0, 1};
	const Pose         from   = Inverse(FromXr(side.eyes[eye]));
	const Matrix       to_eye = Of(from);
	const Vector3      up     = Turned(from.orientation, {0, 1, 0});
	const Cut&         cut    = side.cuts[eye];
	const float        wide   = cut.right - cut.left;
	const float        high   = cut.top - cut.bottom;
	Push               push;
	push.view = {2 / wide, (cut.left + cut.right) / wide, -2 / high, -(cut.top + cut.bottom) / high};
	push.up   = {up[0], up[1], up[2], 0};
	vkCmdBeginRendering(commands, &info);
	vkCmdSetViewport(commands, 0, 1, &screen);
	vkCmdSetScissor(commands, 0, 1, &info.renderArea);

	// The page, of which only the depth is drawn: what is behind it is not seen.
	const VkBuffer         corners = m_plane.Buffer();
	constexpr VkDeviceSize BEGIN   = 0;
	push.to_eye                    = Times(to_eye, Of(m_page.centre.orientation, m_page.centre.position, {m_page.width, m_page.height, 1}));
	vkCmdBindPipeline(commands, VK_PIPELINE_BIND_POINT_GRAPHICS, m_pipes[PAGE]);
	vkCmdSetCullMode(commands, VK_CULL_MODE_BACK_BIT);
	vkCmdSetFrontFace(commands, VK_FRONT_FACE_COUNTER_CLOCKWISE);
	vkCmdBindVertexBuffers(commands, 0, 1, &corners, &BEGIN);
	vkCmdBindIndexBuffer(commands, corners, 4 * sizeof(HandModel::Vertex), VK_INDEX_TYPE_UINT32);
	for (const auto& placed: m_hands) {
		if (placed.hand == hand) { // (any picture will do)
			vkCmdBindDescriptorSets(commands, VK_PIPELINE_BIND_POINT_GRAPHICS, m_layout, 0, 1, &Find(placed.model.get())->materials[0], 0, nullptr);
			break;
		}
	}
	vkCmdPushConstants(commands, m_layout, VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT, 0, sizeof(push), &push);
	vkCmdDrawIndexed(commands, 6, 1, 0, 0, 0);
	for (const auto& placed: m_hands) {
		if (placed.hand == hand) {
			DrawMesh(commands, placed, to_eye, push);
		}
	}
	vkCmdEndRendering(commands);
	m_figures.draws++;
	m_figures.triangles += 2;
	m_figures.pixels += image.UsedWidth() * image.UsedHeight();
}

void HandsLayer::Record(VkCommandBuffer commands) {
	Copy(commands);
	for (size_t hand = 0; hand < 2; hand++) {
		if (m_sides[hand].draws) {
			Barrier(commands, m_sides[hand].image.Image(), VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL, 2);
			DrawEye(commands, hand, 0);
			DrawEye(commands, hand, 1);
		}
	}
	const size_t pixel = m_format == VK_FORMAT_R16G16B16A16_SFLOAT ? 8 : 4;
	const size_t side  = size_t {MOST_SIDE} * MOST_SIDE;
	m_figures.bytes    = side * static_cast<size_t>(m_samples) * (m_samples != VK_SAMPLE_COUNT_1_BIT ? pixel + 2 : 2);
	for (const auto& one: m_sides) {
		m_figures.bytes += one.image.Width() != 0 ? side * 2 * pixel * one.image.Count() : 0;
	}
	for (const auto& mesh: m_meshes) {
		m_figures.bytes += mesh->model->Bytes();
	}
	const bool all = std::ranges::all_of(m_hands, [this](const auto& placed) { return m_ready[placed.hand]; });
	if (all && m_figures.draws > m_said.draws) {
		m_said = m_figures;
		char text[160];
		std::snprintf(text, sizeof(text), "drawn with %u triangles in %u draws for both eyes, %u pixels in %u parts each; %zu KB of the graphics card", m_figures.triangles, m_figures.draws, m_figures.pixels,
		              static_cast<uint32_t>(m_samples), m_figures.bytes / 1024);
		m_news = text;
	}
}

void HandsLayer::Give() {
	for (auto& side: m_sides) {
		if (!std::exchange(side.draws, false) || XR_FAILED(side.image.Give())) {
			continue;
		}
		side.seen = true;
		for (uint32_t eye = 0; eye < 2; eye++) {
			const Cut& cut  = side.cuts[eye];
			side.views[eye] = {XR_TYPE_COMPOSITION_LAYER_PROJECTION_VIEW, nullptr, side.eyes[eye], {std::atan(cut.left), std::atan(cut.right), std::atan(cut.top), std::atan(cut.bottom)}, side.image.What(eye)};
		}
	}
}

std::span<const XrCompositionLayerBaseHeader* const> HandsLayer::Layers(XrSpace seat) {
	size_t     count = 0;
	const bool left_is_farther = m_sides[LEFT].away >= m_sides[RIGHT].away;
	for (const size_t hand: {left_is_farther ? LEFT : RIGHT, left_is_farther ? RIGHT : LEFT}) {
		auto& side = m_sides[hand];
		if (!side.seen) {
			continue;
		}
		side.layer = {XR_TYPE_COMPOSITION_LAYER_PROJECTION, nullptr, XR_COMPOSITION_LAYER_BLEND_TEXTURE_SOURCE_ALPHA_BIT, seat, 2, side.views.data()}; // (its colours are multiplied by it already)
		m_layers[count++] = reinterpret_cast<const XrCompositionLayerBaseHeader*>(&side.layer);
	}
	return std::span(m_layers).first(count);
}

} // namespace KytyLink
