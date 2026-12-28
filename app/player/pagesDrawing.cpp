#include "app/player/pagesDrawing.h"

#include <backends/imgui_impl_vulkan.h>
#include <imgui.h>

#include <utility>

namespace KytyLink {

namespace {

VkResult g_result = VK_SUCCESS; // ImGui tells it to a plain function, and one thread draws

void Note(VkResult result) {
	if (result < 0 && g_result == VK_SUCCESS) {
		g_result = result;
	}
}

} // namespace

void PagesDrawing::Announce(ImGuiContext& context) {
	ImGuiContext* before = ImGui::GetCurrentContext();
	ImGui::SetCurrentContext(&context);
	ImGui::GetIO().BackendFlags |= ImGuiBackendFlags_RendererHasTextures | ImGuiBackendFlags_RendererHasVtxOffset;
	ImGui::SetCurrentContext(before);
}

bool PagesDrawing::Prepare(Gpu& gpu, VkFormat format) {
	ImGuiContext* context = ImGui::GetCurrentContext();
	if (context == nullptr) {
		return false;
	}
	if (context == m_context && format == m_format) {
		return true;
	}
	End();
	ImGui_ImplVulkan_InitInfo info {};
	info.ApiVersion          = VK_API_VERSION_1_3;
	info.Instance            = gpu.Instance();
	info.PhysicalDevice      = gpu.Physical();
	info.Device              = gpu.Device();
	info.QueueFamily         = gpu.Family();
	info.Queue               = gpu.Queue();
	info.DescriptorPoolSize  = 256; // textures: a tile for each title in view, some backgrounds and the letters
	info.MinImageCount       = 2;
	info.ImageCount          = 2;
	info.UseDynamicRendering = true;
	info.CheckVkResultFn     = Note;
	info.PipelineInfoMain.MSAASamples = VK_SAMPLE_COUNT_1_BIT;
	auto& onto                        = info.PipelineInfoMain.PipelineRenderingCreateInfo;
	onto                              = {VK_STRUCTURE_TYPE_PIPELINE_RENDERING_CREATE_INFO};
	onto.colorAttachmentCount         = 1;
	onto.pColorAttachmentFormats      = &format;
	if (!ImGui_ImplVulkan_Init(&info)) {
		return false;
	}
	m_context = context;
	m_format  = format;
	return true;
}

void PagesDrawing::End() {
	if (m_context != nullptr) {
		ImGuiContext* before = ImGui::GetCurrentContext();
		ImGui::SetCurrentContext(m_context);
		ImGui_ImplVulkan_Shutdown(); // the textures are to be made anew by whoever draws next
		ImGui::SetCurrentContext(before);
		Announce(*m_context); // the next frame of the pages may begin before there is a new one
	}
	m_context = nullptr;
	m_format  = VK_FORMAT_UNDEFINED;
}

void PagesDrawing::Draw(ImDrawData& pages, VkCommandBuffer commands) {
	ImGui_ImplVulkan_RenderDrawData(&pages, commands);
}

void PagesDrawing::KeepUp(ImDrawData& pages) {
	if (m_context == nullptr || m_context != ImGui::GetCurrentContext() || pages.Textures == nullptr) {
		return;
	}
	for (ImTextureData* texture: *pages.Textures) {
		if (texture->Status != ImTextureStatus_OK) {
			ImGui_ImplVulkan_UpdateTexture(texture);
		}
	}
}

VkResult PagesDrawing::Result() {
	return std::exchange(g_result, VK_SUCCESS);
}

} // namespace KytyLink
