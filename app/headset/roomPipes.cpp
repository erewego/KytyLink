#include "app/headset/roomPipes.h"

#include "app/player/layer.h"

#include <algorithm>
#include <cmath>

namespace KytyLink {

namespace {

constexpr uint32_t WHOLE_VERT[] = {
#include "app/player/shaders/whole.inc"
};
constexpr uint32_t EYE_FRAG[] = {
#include "app/headset/shaders/eye.inc"
};
constexpr uint32_t PLANE_FRAG[] = {
#include "app/headset/shaders/plane.inc"
};
constexpr uint32_t RAY_FRAG[] = {
#include "app/headset/shaders/ray.inc"
};
constexpr uint32_t DOT_FRAG[] = {
#include "app/headset/shaders/dot.inc"
};

constexpr uint32_t TEST_FRAG[] = {
#include "app/headset/shaders/test.inc"
};

constexpr uint32_t TABLES    = 3; // the binding of the tables, after three pictures
// So many pixels of a picture for one that the headset asks for. It asks for fewer than its display has (one with 2160 asked for 1728), and the lenses show the middle
// finer than the edges: three there are about two in front of the eyes.
constexpr float FINEST = 3;
constexpr uint32_t NOISES    = 64; // so many patterns take turns

struct PicturePush {
	std::array<int32_t, 2> last  = {};
	std::array<float, 2>   ratio = {1, 1};
};

VkResult MakeShader(VkDevice device, std::span<const uint32_t> code, VkShaderModule& shader) {
	const VkShaderModuleCreateInfo info {VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO, nullptr, 0, code.size_bytes(), code.data()};
	return vkCreateShaderModule(device, &info, nullptr, &shader);
}

// How many times as fine as an even picture one is at most by this table. Over some places each time: they are whole numbers, and two beside each other lie only
// a few steps apart.
float FinestOf(std::span<const uint8_t> table) {
	const size_t count  = table.size() / 2;
	const size_t step   = std::min<size_t>(16, count - 1);
	int          finest = 0;
	for (size_t i = step; i < count; i++) {
		finest = std::max(finest, TablePlace(table, i) - TablePlace(table, i - step));
	}
	return step == 0 ? 1 : static_cast<float>(finest) / 65535.0f * static_cast<float>(count) / static_cast<float>(step);
}

} // namespace

VkResult RoomPipes::Begin(Gpu& gpu, VkFormat format) {
	End();
	m_gpu                      = &gpu;
	VkDevice            device = gpu.Device();
	VkSamplerCreateInfo sampler {VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO};
	sampler.magFilter    = VK_FILTER_LINEAR;
	sampler.minFilter    = VK_FILTER_LINEAR;
	sampler.addressModeU = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE;
	sampler.addressModeV = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE;
	sampler.addressModeW = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE;
	VkResult r           = vkCreateSampler(device, &sampler, nullptr, &m_sampler);
	if (r != VK_SUCCESS) {
		return r;
	}
	std::array<VkDescriptorSetLayoutBinding, TABLES + 1> bindings {};
	std::array<VkDescriptorBindingFlags, TABLES + 1>     loose {}; // each names all of them, and uses only its own
	loose.fill(VK_DESCRIPTOR_BINDING_PARTIALLY_BOUND_BIT);
	for (uint32_t i = 0; i < bindings.size(); i++) {
		bindings[i] = {i, i == TABLES ? VK_DESCRIPTOR_TYPE_STORAGE_BUFFER : VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 1, VK_SHADER_STAGE_FRAGMENT_BIT, nullptr};
	}
	const VkDescriptorSetLayoutBindingFlagsCreateInfo flags {VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_BINDING_FLAGS_CREATE_INFO, nullptr, static_cast<uint32_t>(loose.size()),
	                                                         loose.data()};
	const VkDescriptorSetLayoutCreateInfo set {VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO, &flags, 0, static_cast<uint32_t>(bindings.size()), bindings.data()};
	if ((r = vkCreateDescriptorSetLayout(device, &set, nullptr, &m_set)) != VK_SUCCESS) {
		return r;
	}
	const VkPushConstantRange        push {VK_SHADER_STAGE_FRAGMENT_BIT, 0, sizeof(TitlePush)};
	const VkPipelineLayoutCreateInfo layout {VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO, nullptr, 0, 1, &m_set, 1, &push};
	if ((r = vkCreatePipelineLayout(device, &layout, nullptr, &m_layout)) != VK_SUCCESS || (r = MakeShader(device, WHOLE_VERT, m_whole)) != VK_SUCCESS ||
	    (r = Make(m_pipes[TITLE], EYE_FRAG, format)) != VK_SUCCESS || (r = Make(m_pipes[PICTURE], PLANE_FRAG, format)) != VK_SUCCESS ||
	    (r = Make(m_pipes[RAY], RAY_FRAG, format)) != VK_SUCCESS || (r = Make(m_pipes[DOT], DOT_FRAG, format)) != VK_SUCCESS) {
		return r;
	}
	const std::array<VkDescriptorPoolSize, 2> sizes {VkDescriptorPoolSize {VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, TABLES * SETS},
	                                                 VkDescriptorPoolSize {VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, SETS}};
	const VkDescriptorPoolCreateInfo          pool {VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO, nullptr, 0, SETS, static_cast<uint32_t>(sizes.size()), sizes.data()};
	if ((r = vkCreateDescriptorPool(device, &pool, nullptr, &m_pool)) != VK_SUCCESS) {
		return r;
	}
	std::array<VkDescriptorSetLayout, SETS> alike {};
	alike.fill(m_set);
	const VkDescriptorSetAllocateInfo sets {VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO, nullptr, m_pool, SETS, alike.data()};
	return vkAllocateDescriptorSets(device, &sets, m_sets.data());
}

void RoomPipes::End() {
	if (m_gpu == nullptr) {
		return;
	}
	VkDevice device = m_gpu->Device();
	for (auto& pipe: m_pipes) {
		vkDestroyPipeline(device, pipe, nullptr);
		pipe = VK_NULL_HANDLE;
	}
	vkDestroyShaderModule(device, m_whole, nullptr);
	vkDestroyDescriptorPool(device, m_pool, nullptr);
	vkDestroyPipelineLayout(device, m_layout, nullptr);
	vkDestroyDescriptorSetLayout(device, m_set, nullptr);
	vkDestroySampler(device, m_sampler, nullptr);
	m_tables.Release();
	m_whole   = VK_NULL_HANDLE;
	m_pool    = VK_NULL_HANDLE;
	m_layout  = VK_NULL_HANDLE;
	m_set     = VK_NULL_HANDLE;
	m_sampler = VK_NULL_HANDLE;
	m_sets    = {};
	m_gpu     = nullptr;
}

std::span<const uint32_t> RoomPipes::TitleShader() {
	return EYE_FRAG;
}

VkResult RoomPipes::Make(VkPipeline& pipeline, std::span<const uint32_t> code, VkFormat format) {
	VkDevice       device = m_gpu->Device();
	VkShaderModule shader = VK_NULL_HANDLE;
	VkResult       r      = MakeShader(device, code, shader);
	if (r == VK_SUCCESS) {
		r = MakeWholePipeline(device, m_layout, m_whole, shader, nullptr, false, format, pipeline);
	}
	vkDestroyShaderModule(device, shader, nullptr);
	return r;
}

void RoomPipes::Write(size_t set, uint32_t binding, VkImageView view) {
	const VkDescriptorImageInfo image {m_sampler, view, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL};
	const VkWriteDescriptorSet  write {VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, nullptr, m_sets[set], binding, 0, 1, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, &image,
	                                   nullptr, nullptr};
	vkUpdateDescriptorSets(m_gpu->Device(), 1, &write, 0, nullptr);
}

VkResult RoomPipes::SetTitle(const PictureFacts& f, std::span<const uint8_t> tables, const std::array<GpuImage, 3>& planes) {
	const bool   flat   = f.flat_width != 0;
	const size_t places = !flat && tables.size() >= f.Tables() * 2 ? f.Tables() : 0;
	if (places != 0) {
		if (const VkResult r = m_tables.AtLeast(*m_gpu, places * sizeof(float), VK_BUFFER_USAGE_STORAGE_BUFFER_BIT); r != VK_SUCCESS) {
			return r;
		}
		auto* const place = reinterpret_cast<float*>(m_tables.Bytes().data());
		for (size_t i = 0; i < places; i++) {
			place[i] = static_cast<float>(TablePlace(tables, i)) / 65535.0f;
		}
		const VkDescriptorBufferInfo buffer {m_tables.Buffer(), 0, VK_WHOLE_SIZE};
		const VkWriteDescriptorSet   write {VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, nullptr, m_sets[TITLE_SET], TABLES, 0, 1, VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, nullptr,
		                                    &buffer, nullptr};
		vkUpdateDescriptorSets(m_gpu->Device(), 1, &write, 0, nullptr);
	}
	for (uint32_t i = 0; i < planes.size(); i++) {
		Write(TITLE_SET, i, planes[i].View());
	}
	m_title        = {};
	m_title.colour = MatrixOf(f.colour);
	m_title.coded  = {static_cast<float>(f.coded_width), static_cast<float>(f.coded_height)};
	m_title.part   = {static_cast<float>(flat ? f.flat_width : f.eye_width), static_cast<float>(flat ? f.flat_height : f.eye_height)};
	m_finest       = m_title.part;
	m_eyes         = !flat;
	m_is_hdr       = f.colour == Colour::Hdr10;
	m_fine         = f.colour == Colour::Sdr709 && planes[0].Format() == VK_FORMAT_R16_UNORM;
	if (places != 0) {
		m_finest[0] *= FinestOf(tables.first(size_t {f.columns} * 2)); // (of the left eye: both are drawn alike)
		m_finest[1] *= FinestOf(tables.subspan(size_t {f.columns} * 2, size_t {f.rows} * 2));
		m_title.columns = static_cast<int32_t>(f.columns);
		m_title.rows    = static_cast<int32_t>(f.rows);
	}
	return VK_SUCCESS;
}

void RoomPipes::SetPicture(Hanging which, const GpuImage& picture) {
	Write(which == Hanging::Menu ? MENU_SET : PAGES_SET, 0, picture.View());
}

void RoomPipes::Draw(Pipe pipe, size_t set, const void* push, uint32_t bytes, const HeadsetImage& to, uint32_t layer) {
	VkCommandBuffer           commands = m_gpu->Commands();
	VkRenderingAttachmentInfo onto {VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_INFO};
	onto.imageView   = to.View(layer);
	onto.imageLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
	onto.loadOp      = VK_ATTACHMENT_LOAD_OP_DONT_CARE;
	onto.storeOp     = VK_ATTACHMENT_STORE_OP_STORE;
	VkRenderingInfo info {VK_STRUCTURE_TYPE_RENDERING_INFO};
	// (A pixel beyond what is used: the runtime mixes neighbours, also at its edge.)
	info.renderArea           = {{0, 0}, {std::min(to.UsedWidth() + 1, to.Width()), std::min(to.UsedHeight() + 1, to.Height())}};
	info.layerCount           = 1;
	info.colorAttachmentCount = 1;
	info.pColorAttachments    = &onto;
	const VkViewport view {0, 0, static_cast<float>(to.Width()), static_cast<float>(to.Height()), 0, 1};
	vkCmdBeginRendering(commands, &info);
	vkCmdBindPipeline(commands, VK_PIPELINE_BIND_POINT_GRAPHICS, m_pipes[pipe]);
	vkCmdBindDescriptorSets(commands, VK_PIPELINE_BIND_POINT_GRAPHICS, m_layout, 0, 1, &m_sets[set], 0, nullptr);
	vkCmdPushConstants(commands, m_layout, VK_SHADER_STAGE_FRAGMENT_BIT, 0, bytes, push);
	vkCmdSetViewport(commands, 0, 1, &view);
	vkCmdSetScissor(commands, 0, 1, &info.renderArea);
	vkCmdDraw(commands, 3, 1, 0, 0);
	vkCmdEndRendering(commands);
}

void RoomPipes::DrawTitle(const HeadsetImage& to) {
	Barrier(m_gpu->Commands(), to.Image(), VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL, to.Layers());
	for (uint32_t eye = 0; eye < to.Layers(); eye++) {
		TitlePush push = m_title;
		push.made      = {static_cast<float>(to.UsedWidth()), static_cast<float>(to.UsedHeight())};
		push.left      = static_cast<float>(eye) * m_title.part[0];
		push.first     = static_cast<int32_t>(eye) * (m_title.columns + m_title.rows);
		const bool screens = m_panel && !m_is_hdr;
		push.hdr       = (m_is_hdr ? 1 : 0) | (to.IsHdr() ? 2 : 0) | (screens ? 4 : 0) | (screens && m_eyes ? 8 : 0);
		push.curve     = to.IsHdr() || m_is_hdr || !m_eyes ? 1 : CurveOf(m_steps); // (what is HDR already is as bright as it says)
		push.nits      = m_is_hdr ? m_white : NitsOf(m_eyes, m_steps);
		push.noise     = to.IsFine() ? 0 : m_fine || m_is_hdr || screens || push.curve != 1 || to.IsHdr() ? static_cast<float>(1 + m_drawn % NOISES) : 0;
		push.way       = push.made == push.part && push.columns == 0 ? Way::PixelForPixel : m_sharp ? Way::Sharp : Way::Plain;
		Draw(to.IsHdr() ? TITLE_HDR : TITLE, TITLE_SET, &push, sizeof(push), to, eye);
	}
	m_drawn++;
}

void RoomPipes::DrawPicture(Hanging which, const GpuImage& picture, const HeadsetImage& to) {
	const PicturePush push {{static_cast<int32_t>(picture.Width()) - 1, static_cast<int32_t>(picture.Height()) - 1},
	                        {static_cast<float>(picture.Width()) / static_cast<float>(to.Width()), static_cast<float>(picture.Height()) / static_cast<float>(to.Height())}};
	Barrier(m_gpu->Commands(), to.Image(), VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL);
	Draw(PICTURE, which == Hanging::Menu ? MENU_SET : PAGES_SET, &push, sizeof(push), to, 0);
}

void RoomPipes::DrawShape(Pipe pipe, const HeadsetImage& to) {
	const std::array<float, 2> size = {static_cast<float>(to.Width()), static_cast<float>(to.Height())};
	Barrier(m_gpu->Commands(), to.Image(), VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL);
	Draw(pipe, TITLE_SET, &size, sizeof(size), to, 0);
}

VkResult RoomPipes::ForTest(VkFormat format) {
	return m_pipes[TEST] != VK_NULL_HANDLE ? VK_SUCCESS : Make(m_pipes[TEST], TEST_FRAG, format);
}

void RoomPipes::DrawTest(const HeadsetImage& to) {
	const std::array<float, 2> size = {static_cast<float>(to.Width()), static_cast<float>(to.Height())};
	Barrier(m_gpu->Commands(), to.Image(), VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL);
	Draw(TEST, TITLE_SET, &size, sizeof(size), to, 0);
}

PictureSize RoomPipes::SizeFor(PictureSize picture, float headset_pixels) {
	const float most = FINEST * headset_pixels;
	if (most <= 0 || static_cast<float>(picture.width) <= most) {
		return picture;
	}
	const uint32_t width = std::max(static_cast<uint32_t>(most) & ~15u, 16u); // (so that a headset that measures its lenses again does not make it anew for nothing)
	return {width, std::max(static_cast<uint32_t>(std::lround(static_cast<double>(picture.height) * width / picture.width)), 1u)};
}

} // namespace KytyLink
