#include "app/player/layer.h"

#include <algorithm>
#include <cstring>

namespace KytyLink {

namespace {

constexpr uint32_t WHOLE_VERT[] = {
#include "app/player/shaders/whole.inc"
};
constexpr uint32_t SOURCE_FRAG[] = {
#include "app/player/shaders/source.inc"
};
constexpr uint32_t DOWN_FRAG[] = {
#include "app/player/shaders/down.inc"
};

constexpr uint32_t BINDINGS = 5; // three views, what lies between the steps, the filter

template <size_t N>
VkResult MakeShader(VkDevice device, const uint32_t (&code)[N], VkShaderModule& shader) {
	const VkShaderModuleCreateInfo info {VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO, nullptr, 0, sizeof(code), code};
	return vkCreateShaderModule(device, &info, nullptr, &shader);
}

} // namespace

std::array<float, 4> MatrixOf(Colour colour) {
	return colour == Colour::Hdr10 ? std::array {1.4746f, 0.164553f, 0.571353f, 1.8814f} : std::array {1.5748f, 0.187324f, 0.468124f, 1.8556f};
}

VkResult LayerPipes::Begin(Gpu& gpu) {
	m_gpu                       = &gpu;
	VkDevice            device  = gpu.Device();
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
	std::array<VkDescriptorSetLayoutBinding, BINDINGS> bindings {};
	for (uint32_t i = 0; i < BINDINGS; i++) {
		bindings[i] = {i, i == BINDINGS - 1 ? VK_DESCRIPTOR_TYPE_STORAGE_BUFFER : VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 1, VK_SHADER_STAGE_FRAGMENT_BIT, nullptr};
	}
	// (each step names all of them, and uses only its own)
	std::array<VkDescriptorBindingFlags, BINDINGS> loose {};
	loose.fill(VK_DESCRIPTOR_BINDING_PARTIALLY_BOUND_BIT);
	const VkDescriptorSetLayoutBindingFlagsCreateInfo flags {VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_BINDING_FLAGS_CREATE_INFO, nullptr, BINDINGS, loose.data()};
	const VkDescriptorSetLayoutCreateInfo             set {VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO, &flags, 0, BINDINGS, bindings.data()};
	if ((r = vkCreateDescriptorSetLayout(device, &set, nullptr, &m_set)) != VK_SUCCESS) {
		return r;
	}
	const VkPushConstantRange        push {VK_SHADER_STAGE_FRAGMENT_BIT, 0, sizeof(Layer::Push)};
	const VkPipelineLayoutCreateInfo layout {VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO, nullptr, 0, 1, &m_set, 1, &push};
	if ((r = vkCreatePipelineLayout(device, &layout, nullptr, &m_layout)) != VK_SUCCESS || (r = MakeShader(device, WHOLE_VERT, m_whole)) != VK_SUCCESS ||
	    (r = MakeShader(device, SOURCE_FRAG, m_source)) != VK_SUCCESS || (r = MakeShader(device, DOWN_FRAG, m_down)) != VK_SUCCESS) {
		return r;
	}
	for (size_t planes = 0; planes < 2; planes++) {
		if ((r = Make(m_across[planes], m_source, planes != 0, false, BETWEEN)) != VK_SUCCESS) {
			return r;
		}
	}
	return VK_SUCCESS;
}

VkResult LayerPipes::Onto(VkFormat format) {
	if (format == m_format) {
		return VK_SUCCESS;
	}
	m_format = VK_FORMAT_UNDEFINED;
	for (size_t planes = 0; planes < 2; planes++) {
		for (auto* const pipeline: {&m_direct[planes], &m_second[planes]}) {
			vkDestroyPipeline(m_gpu->Device(), *pipeline, nullptr);
			*pipeline = VK_NULL_HANDLE;
		}
		VkResult r = Make(m_direct[planes], m_source, planes != 0, planes == 0, format);
		if (r != VK_SUCCESS || (r = Make(m_second[planes], m_down, planes != 0, planes == 0, format)) != VK_SUCCESS) {
			return r;
		}
	}
	m_format = format;
	return VK_SUCCESS;
}

VkResult MakeWholePipeline(VkDevice device, VkPipelineLayout layout, VkShaderModule whole, VkShaderModule shader, const VkSpecializationInfo* special, bool blend,
                           VkFormat format, VkPipeline& pipeline) {
	const VkPipelineShaderStageCreateInfo stages[2] {
	    {VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO, nullptr, 0, VK_SHADER_STAGE_VERTEX_BIT, whole, "main", nullptr},
	    {VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO, nullptr, 0, VK_SHADER_STAGE_FRAGMENT_BIT, shader, "main", special}};
	const VkPipelineVertexInputStateCreateInfo input {VK_STRUCTURE_TYPE_PIPELINE_VERTEX_INPUT_STATE_CREATE_INFO};
	VkPipelineInputAssemblyStateCreateInfo     assembly {VK_STRUCTURE_TYPE_PIPELINE_INPUT_ASSEMBLY_STATE_CREATE_INFO};
	assembly.topology = VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST;
	VkPipelineViewportStateCreateInfo view {VK_STRUCTURE_TYPE_PIPELINE_VIEWPORT_STATE_CREATE_INFO};
	view.viewportCount = 1;
	view.scissorCount  = 1;
	VkPipelineRasterizationStateCreateInfo raster {VK_STRUCTURE_TYPE_PIPELINE_RASTERIZATION_STATE_CREATE_INFO};
	raster.lineWidth = 1.0f;
	VkPipelineMultisampleStateCreateInfo samples {VK_STRUCTURE_TYPE_PIPELINE_MULTISAMPLE_STATE_CREATE_INFO};
	samples.rasterizationSamples = VK_SAMPLE_COUNT_1_BIT;
	VkPipelineColorBlendAttachmentState mix {};
	mix.blendEnable         = blend ? VK_TRUE : VK_FALSE;
	mix.srcColorBlendFactor = VK_BLEND_FACTOR_ONE;
	mix.dstColorBlendFactor = VK_BLEND_FACTOR_ONE_MINUS_SRC_ALPHA;
	mix.srcAlphaBlendFactor = VK_BLEND_FACTOR_ONE;
	mix.dstAlphaBlendFactor = VK_BLEND_FACTOR_ONE_MINUS_SRC_ALPHA;
	mix.colorWriteMask      = VK_COLOR_COMPONENT_R_BIT | VK_COLOR_COMPONENT_G_BIT | VK_COLOR_COMPONENT_B_BIT | VK_COLOR_COMPONENT_A_BIT;
	VkPipelineColorBlendStateCreateInfo mixes {VK_STRUCTURE_TYPE_PIPELINE_COLOR_BLEND_STATE_CREATE_INFO};
	mixes.attachmentCount = 1;
	mixes.pAttachments    = &mix;
	constexpr VkDynamicState         CHANGES[2] {VK_DYNAMIC_STATE_VIEWPORT, VK_DYNAMIC_STATE_SCISSOR};
	VkPipelineDynamicStateCreateInfo changes {VK_STRUCTURE_TYPE_PIPELINE_DYNAMIC_STATE_CREATE_INFO};
	changes.dynamicStateCount = 2;
	changes.pDynamicStates    = CHANGES;
	VkPipelineRenderingCreateInfo onto {VK_STRUCTURE_TYPE_PIPELINE_RENDERING_CREATE_INFO};
	onto.colorAttachmentCount    = 1;
	onto.pColorAttachmentFormats = &format;
	VkGraphicsPipelineCreateInfo info {VK_STRUCTURE_TYPE_GRAPHICS_PIPELINE_CREATE_INFO, &onto};
	info.stageCount          = 2;
	info.pStages             = stages;
	info.pVertexInputState   = &input;
	info.pInputAssemblyState = &assembly;
	info.pViewportState      = &view;
	info.pRasterizationState = &raster;
	info.pMultisampleState   = &samples;
	info.pColorBlendState    = &mixes;
	info.pDynamicState       = &changes;
	info.layout              = layout;
	return vkCreateGraphicsPipelines(device, VK_NULL_HANDLE, 1, &info, nullptr, &pipeline);
}

VkResult LayerPipes::Make(VkPipeline& pipeline, VkShaderModule shader, bool planes, bool blend, VkFormat format) {
	const VkBool32                 from_planes = planes ? VK_TRUE : VK_FALSE;
	const VkSpecializationMapEntry entry {0, 0, sizeof(from_planes)};
	const VkSpecializationInfo     special {1, &entry, sizeof(from_planes), &from_planes};
	return MakeWholePipeline(m_gpu->Device(), m_layout, m_whole, shader, &special, blend, format, pipeline);
}

void LayerPipes::End() {
	if (m_gpu == nullptr) {
		return;
	}
	VkDevice device = m_gpu->Device();
	for (auto* const pipelines: {&m_across, &m_direct, &m_second}) {
		for (auto& pipeline: *pipelines) {
			vkDestroyPipeline(device, pipeline, nullptr);
			pipeline = VK_NULL_HANDLE;
		}
	}
	for (auto* const shader: {&m_whole, &m_source, &m_down}) {
		vkDestroyShaderModule(device, *shader, nullptr);
		*shader = VK_NULL_HANDLE;
	}
	vkDestroyPipelineLayout(device, m_layout, nullptr);
	vkDestroyDescriptorSetLayout(device, m_set, nullptr);
	vkDestroySampler(device, m_sampler, nullptr);
	m_layout  = VK_NULL_HANDLE;
	m_set     = VK_NULL_HANDLE;
	m_sampler = VK_NULL_HANDLE;
	m_format  = VK_FORMAT_UNDEFINED;
	m_gpu     = nullptr;
}

VkResult Layer::Begin(Gpu& gpu, const LayerPipes& pipes) {
	m_gpu   = &gpu;
	m_pipes = &pipes;
	const std::array<VkDescriptorPoolSize, 2> sizes {VkDescriptorPoolSize {VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, BINDINGS - 1},
	                                                 VkDescriptorPoolSize {VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, 1}};
	const VkDescriptorPoolCreateInfo pool {VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO, nullptr, 0, 1, static_cast<uint32_t>(sizes.size()), sizes.data()};
	const VkResult                   r = vkCreateDescriptorPool(gpu.Device(), &pool, nullptr, &m_pool);
	if (r != VK_SUCCESS) {
		return r;
	}
	const VkDescriptorSetAllocateInfo set {VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO, nullptr, m_pool, 1, &pipes.m_set};
	return vkAllocateDescriptorSets(gpu.Device(), &set, &m_set);
}

void Layer::End() {
	if (m_gpu == nullptr) {
		return;
	}
	vkDestroyDescriptorPool(m_gpu->Device(), m_pool, nullptr);
	m_pool = VK_NULL_HANDLE;
	m_set  = VK_NULL_HANDLE;
	m_filter.Release();
	m_between.Release();
	m_places.Release();
	m_known  = {};
	m_placed = {};
	m_gpu    = nullptr;
}

VkResult Layer::MakeFilters(const Source& source, const Known& known) {
	if (known == m_known && (known.columns == 0 || std::memcmp(m_places.Data(), source.columns.data(), known.columns) == 0) &&
	    (known.rows == 0 || std::memcmp(m_places.Data() + known.columns, source.rows.data(), known.rows) == 0)) {
		return VK_SUCCESS;
	}
	m_known = {};
	const Axis   across {known.screen_width, known.width, source.columns};
	const Axis   down {known.screen_height, known.height, source.rows};
	m_taps_across       = FilterTaps(across);
	m_taps_down         = FilterTaps(down);
	const size_t first  = FilterRoom(across, m_taps_across);
	const size_t second = FilterRoom(down, m_taps_down);
	const VkResult r    = m_filter.AtLeast(*m_gpu, (first + second) * sizeof(float), VK_BUFFER_USAGE_STORAGE_BUFFER_BIT);
	if (r != VK_SUCCESS) {
		return r;
	}
	if (!m_places.AtLeast(known.columns + known.rows)) {
		return VK_ERROR_OUT_OF_HOST_MEMORY;
	}
	const std::span<float> shares(reinterpret_cast<float*>(m_filter.Bytes().data()), first + second);
	MakeFilter(across, m_taps_across, shares.first(first));
	MakeFilter(down, m_taps_down, shares.subspan(first));
	if (known.columns + known.rows != 0) {
		std::memcpy(m_places.Data(), source.columns.data(), known.columns);
		std::memcpy(m_places.Data() + known.columns, source.rows.data(), known.rows);
	}
	m_known   = known;
	m_changed = true;
	return VK_SUCCESS;
}

VkResult Layer::Set(const Source& source, const Placed& placed, const Target& target) {
	const Known known {source.width, source.height, placed.width, placed.height, source.columns.size(), source.rows.size()};
	m_placed = {};
	m_planes = source.planes;
	m_scaled = known.columns != 0 || known.rows != 0 || placed.width != source.width || placed.height != source.height;
	VkResult r = VK_SUCCESS;
	if (m_scaled) {
		if ((r = MakeFilters(source, known)) != VK_SUCCESS) {
			return r;
		}
		if (m_between.Width() != placed.width || m_between.Height() != source.height) {
			r = m_between.Make(*m_gpu, placed.width, source.height, LayerPipes::BETWEEN, VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_SAMPLED_BIT);
			if (r != VK_SUCCESS) {
				return r;
			}
			m_changed = true;
		}
	} else {
		m_between.Release();
		m_known = {};
	}

	std::array<VkDescriptorImageInfo, BINDINGS - 1> images {};
	std::array<VkWriteDescriptorSet, BINDINGS>      writes {};
	uint32_t                                        count = 0;
	for (uint32_t i = 0; i < images.size(); i++) {
		VkImageView view = i < source.views.size() ? source.views[i] : m_between.View();
		if (view != VK_NULL_HANDLE) {
			images[i]       = {m_pipes->m_sampler, view, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL};
			writes[count++] = {VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, nullptr, m_set, i, 0, 1, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, &images[i], nullptr, nullptr};
		}
	}
	const VkDescriptorBufferInfo filter {m_filter.Buffer(), 0, VK_WHOLE_SIZE};
	if (m_filter.Buffer() != VK_NULL_HANDLE) {
		writes[count++] = {VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, nullptr, m_set, BINDINGS - 1, 0, 1, VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, nullptr, &filter, nullptr};
	}
	vkUpdateDescriptorSets(m_gpu->Device(), count, writes.data(), 0, nullptr);

	m_push.colour = MatrixOf(source.colour);
	// Colour has half the pixels, if not all. At an odd edge half of the last one is outside: that is the picture's own, or already the other eye's.
	const auto most    = [&](uint32_t size, bool beside) { return static_cast<float>(source.full_colour ? size : beside ? size / 2 : (size + 1) / 2) - 0.5f; };
	m_push.chroma      = source.full_colour ? 1.0f : 0.5f;
	m_push.chroma_most = {most(source.width, source.beside), most(source.height, false)};
	m_push.last        = {static_cast<int32_t>(source.width) - 1, static_cast<int32_t>(source.height) - 1};
	// What becomes smaller is mixed as light, or fine bright lines would become too dark. What becomes larger is not: the filter's swing at edges would show
	// on the dark side. PQ is so far from light that it is left alone.
	m_push.light      = source.planes && source.colour == Colour::Sdr709 && placed.width < source.ShapeWidth() ? 1 : 0;
	const bool hdr    = source.planes && source.colour == Colour::Hdr10;
	m_push.white_nits = target.white_nits;
	m_push.convert    = hdr == target.hdr ? Convert::AsItIs : hdr ? Convert::HdrOnSdr : Convert::SdrOnHdr;
	m_placed          = placed;
	return VK_SUCCESS;
}

void Layer::Step(VkPipeline pipeline, const Push& push, const Placed& to) {
	VkCommandBuffer  commands = m_gpu->Commands();
	const VkViewport view {static_cast<float>(to.x), static_cast<float>(to.y), static_cast<float>(to.width), static_cast<float>(to.height), 0.0f, 1.0f};
	const VkRect2D   cut {{to.x, to.y}, {to.width, to.height}};
	vkCmdBindPipeline(commands, VK_PIPELINE_BIND_POINT_GRAPHICS, pipeline);
	vkCmdBindDescriptorSets(commands, VK_PIPELINE_BIND_POINT_GRAPHICS, m_pipes->m_layout, 0, 1, &m_set, 0, nullptr);
	vkCmdPushConstants(commands, m_pipes->m_layout, VK_SHADER_STAGE_FRAGMENT_BIT, 0, sizeof(push), &push);
	vkCmdSetViewport(commands, 0, 1, &view);
	vkCmdSetScissor(commands, 0, 1, &cut);
	vkCmdDraw(commands, 3, 1, 0, 0);
}

void Layer::Prepare() {
	if (m_placed.width == 0 || !m_scaled || !m_changed) {
		return;
	}
	VkCommandBuffer commands = m_gpu->Commands();
	Barrier(commands, m_between.Image(), VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL);
	VkRenderingAttachmentInfo onto {VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_INFO};
	onto.imageView   = m_between.View();
	onto.imageLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
	onto.loadOp      = VK_ATTACHMENT_LOAD_OP_DONT_CARE;
	onto.storeOp     = VK_ATTACHMENT_STORE_OP_STORE;
	VkRenderingInfo info {VK_STRUCTURE_TYPE_RENDERING_INFO};
	info.renderArea           = {{0, 0}, {m_between.Width(), m_between.Height()}};
	info.layerCount           = 1;
	info.colorAttachmentCount = 1;
	info.pColorAttachments    = &onto;
	vkCmdBeginRendering(commands, &info);
	Push push = m_push;
	push.taps = static_cast<int32_t>(m_taps_across);
	Step(m_pipes->m_across[m_planes ? 1 : 0], push, {0, 0, m_between.Width(), m_between.Height()});
	vkCmdEndRendering(commands);
	Barrier(commands, m_between.Image(), VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
	m_changed = false;
}

void Layer::Draw() {
	if (m_placed.width == 0) {
		return;
	}
	Push push   = m_push;
	push.offset = {m_placed.x, m_placed.y};
	if (m_scaled) {
		push.taps = static_cast<int32_t>(m_taps_down);
		push.from = static_cast<int32_t>(size_t {m_placed.width} * (m_taps_across + 1));
	}
	Step((m_scaled ? m_pipes->m_second : m_pipes->m_direct)[m_planes ? 1 : 0], push, m_placed);
}

} // namespace KytyLink
