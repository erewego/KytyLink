#include "app/player/gpu.h"

#include <SDL3/SDL_vulkan.h>

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <utility>

namespace KytyLink {

namespace {

constexpr uint64_t HANGS_NS = 5000000000; // no frame takes so long: the card does not answer any more

bool Has(const std::vector<VkExtensionProperties>& all, const char* name) {
	return std::any_of(all.begin(), all.end(), [&](const auto& e) { return std::strcmp(e.extensionName, name) == 0; });
}

std::vector<VkExtensionProperties> ExtensionsOf(VkPhysicalDevice card) {
	uint32_t count = 0;
	vkEnumerateDeviceExtensionProperties(card, nullptr, &count, nullptr);
	std::vector<VkExtensionProperties> all(count);
	vkEnumerateDeviceExtensionProperties(card, nullptr, &count, all.data());
	all.resize(count);
	return all;
}

} // namespace

void SayResult(Error& error, const char* what, VkResult result) {
	std::array<char, 120> text;
	std::snprintf(text.data(), text.size(), "%s (%d)", what, static_cast<int>(result));
	error.Set(text.data());
}

bool Gpu::Begin(SDL_Window* window, Error& error) {
	End();
	m_window = window;
	if (!MakeInstance(error) || !PickCard(error) || !MakeDevice(error)) {
		End();
		return false;
	}
	return true;
}

bool Gpu::MakeInstance(Error& error) {
	if (m_window != nullptr) { // the same loader as SDL's, which has loaded it for the window
		const auto way = reinterpret_cast<PFN_vkGetInstanceProcAddr>(SDL_Vulkan_GetVkGetInstanceProcAddr());
		if (way == nullptr) {
			error.Set("The window is not one for Vulkan");
			return false;
		}
		volkInitializeCustom(way);
	} else if (volkInitialize() != VK_SUCCESS) {
		error.Set("There is no Vulkan");
		return false;
	}
	m_instance_extensions.clear();
	if (m_window != nullptr) {
		uint32_t    count = 0;
		const auto* names = SDL_Vulkan_GetInstanceExtensions(&count);
		m_instance_extensions.assign(names, names + (names != nullptr ? count : 0));
	}
	m_app                                   = {VK_STRUCTURE_TYPE_APPLICATION_INFO};
	m_app.pApplicationName                  = "KytyLink";
	m_app.apiVersion                        = VK_API_VERSION_1_3;
	m_instance_info                         = {VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO};
	m_instance_info.pApplicationInfo        = &m_app;
	m_instance_info.enabledExtensionCount   = static_cast<uint32_t>(m_instance_extensions.size());
	m_instance_info.ppEnabledExtensionNames = m_instance_extensions.data();
	if (const VkResult r = vkCreateInstance(&m_instance_info, nullptr, &m_instance); r != VK_SUCCESS) {
		m_instance = VK_NULL_HANDLE;
		SayResult(error, "Vulkan does not start", r);
		return false;
	}
	volkLoadInstance(m_instance); // for whichever device: a lost one is made anew
	if (m_window != nullptr && !SDL_Vulkan_CreateSurface(m_window, m_instance, nullptr, &m_surface)) {
		m_surface = VK_NULL_HANDLE;
		error.Set("Vulkan cannot show in the window");
		return false;
	}
	return true;
}

bool Gpu::PickCard(Error& error) {
	uint32_t count = 0;
	vkEnumeratePhysicalDevices(m_instance, &count, nullptr);
	std::vector<VkPhysicalDevice> cards(count);
	vkEnumeratePhysicalDevices(m_instance, &count, cards.data());
	cards.resize(count);
	int best = -1;
	for (auto* const card: cards) {
		VkPhysicalDeviceProperties properties;
		vkGetPhysicalDeviceProperties(card, &properties);
		if (properties.apiVersion < VK_API_VERSION_1_3 || (m_surface != VK_NULL_HANDLE && !Has(ExtensionsOf(card), VK_KHR_SWAPCHAIN_EXTENSION_NAME))) {
			continue;
		}
		const int rank = properties.deviceType == VK_PHYSICAL_DEVICE_TYPE_DISCRETE_GPU     ? 3
		                 : properties.deviceType == VK_PHYSICAL_DEVICE_TYPE_INTEGRATED_GPU ? 2
		                 : properties.deviceType == VK_PHYSICAL_DEVICE_TYPE_CPU            ? 0
		                                                                                   : 1;
		if (rank <= best) {
			continue;
		}
		uint32_t families_count = 0;
		vkGetPhysicalDeviceQueueFamilyProperties(card, &families_count, nullptr);
		std::vector<VkQueueFamilyProperties> families(families_count);
		vkGetPhysicalDeviceQueueFamilyProperties(card, &families_count, families.data());
		constexpr VkQueueFlags NEED = VK_QUEUE_GRAPHICS_BIT | VK_QUEUE_COMPUTE_BIT;
		for (uint32_t i = 0; i < families_count; i++) {
			VkBool32 shows = VK_TRUE;
			if (m_surface != VK_NULL_HANDLE && vkGetPhysicalDeviceSurfaceSupportKHR(card, i, m_surface, &shows) != VK_SUCCESS) {
				shows = VK_FALSE;
			}
			if ((families[i].queueFlags & NEED) == NEED && shows == VK_TRUE) {
				best         = rank;
				m_physical   = card;
				m_family     = i;
				m_properties = properties;
				m_can_mark   = families[i].timestampValidBits != 0;
				break;
			}
		}
	}
	if (m_physical == VK_NULL_HANDLE) {
		error.Set("No graphics card has Vulkan 1.3");
		return false;
	}
	vkGetPhysicalDeviceMemoryProperties(m_physical, &m_memory);
	return true;
}

bool Gpu::MakeDevice(Error& error) {
	const auto there = ExtensionsOf(m_physical);
	m_device_extensions.clear();
	m_features     = {VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FEATURES_2, &m_features_11};
	m_features_11  = {VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_1_FEATURES, &m_features_12};
	m_features_12  = {VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_2_FEATURES, &m_features_13};
	m_features_13  = {VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_3_FEATURES};
	m_present_id   = {VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_PRESENT_ID_FEATURES_KHR, &m_present_wait};
	m_present_wait = {VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_PRESENT_WAIT_FEATURES_KHR};
	const bool may_know = m_surface != VK_NULL_HANDLE && Has(there, VK_KHR_PRESENT_ID_EXTENSION_NAME) && Has(there, VK_KHR_PRESENT_WAIT_EXTENSION_NAME);
	if (may_know) {
		m_features_13.pNext = &m_present_id;
	}
	vkGetPhysicalDeviceFeatures2(m_physical, &m_features); // all that it has: PyroWave takes from them what it can use. Without what only costs:
	m_features.features.robustBufferAccess = VK_FALSE;
	m_features_11.protectedMemory          = VK_FALSE;
	m_features_13.robustImageAccess        = VK_FALSE;
	if (m_features_13.dynamicRendering == VK_FALSE || m_features_13.synchronization2 == VK_FALSE || m_features_12.descriptorBindingPartiallyBound == VK_FALSE) {
		error.Set("The graphics card's driver is too old");
		return false;
	}
	m_knows_when_shown = may_know && m_present_id.presentId == VK_TRUE && m_present_wait.presentWait == VK_TRUE;
	if (m_surface != VK_NULL_HANDLE) {
		m_device_extensions.push_back(VK_KHR_SWAPCHAIN_EXTENSION_NAME);
	}
	if (m_knows_when_shown) {
		m_device_extensions.push_back(VK_KHR_PRESENT_ID_EXTENSION_NAME);
		m_device_extensions.push_back(VK_KHR_PRESENT_WAIT_EXTENSION_NAME);
	} else {
		m_features_13.pNext = nullptr;
	}
	m_queue_info                          = {VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO};
	m_queue_info.queueFamilyIndex         = m_family;
	m_queue_info.queueCount               = 1;
	m_queue_info.pQueuePriorities         = &m_priority;
	m_device_info                         = {VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO, &m_features};
	m_device_info.queueCreateInfoCount    = 1;
	m_device_info.pQueueCreateInfos       = &m_queue_info;
	m_device_info.enabledExtensionCount   = static_cast<uint32_t>(m_device_extensions.size());
	m_device_info.ppEnabledExtensionNames = m_device_extensions.data();
	VkResult r                            = vkCreateDevice(m_physical, &m_device_info, nullptr, &m_device);
	if (r != VK_SUCCESS) {
		m_device = VK_NULL_HANDLE;
		SayResult(error, "The graphics card does not start", r);
		return false;
	}
	vkGetDeviceQueue(m_device, m_family, 0, &m_queue);

	const VkCommandPoolCreateInfo pool {VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO, nullptr, VK_COMMAND_POOL_CREATE_TRANSIENT_BIT, m_family};
	const VkFenceCreateInfo       fence {VK_STRUCTURE_TYPE_FENCE_CREATE_INFO};
	VkQueryPoolCreateInfo         moments {VK_STRUCTURE_TYPE_QUERY_POOL_CREATE_INFO};
	moments.queryType  = VK_QUERY_TYPE_TIMESTAMP;
	moments.queryCount = MOMENTS;
	if ((r = vkCreateCommandPool(m_device, &pool, nullptr, &m_pool)) != VK_SUCCESS || (r = vkCreateFence(m_device, &fence, nullptr, &m_fence)) != VK_SUCCESS ||
	    (r = vkCreateQueryPool(m_device, &moments, nullptr, &m_moments)) != VK_SUCCESS) {
		SayResult(error, "The graphics card gives no memory", r);
		return false;
	}
	const VkCommandBufferAllocateInfo commands {VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO, nullptr, m_pool, VK_COMMAND_BUFFER_LEVEL_PRIMARY, 1};
	if ((r = vkAllocateCommandBuffers(m_device, &commands, &m_commands)) != VK_SUCCESS) {
		SayResult(error, "The graphics card gives no memory", r);
		return false;
	}

	pyrowave_device_create_queue_info queue {m_queue, m_family, 0};
	pyrowave_device_create_info       pyro {};
	pyro.GetInstanceProcAddr  = vkGetInstanceProcAddr;
	pyro.instance             = m_instance;
	pyro.physical_device      = m_physical;
	pyro.device               = m_device;
	pyro.instance_create_info = &m_instance_info;
	pyro.device_create_info   = &m_device_info;
	pyro.queue_info           = &queue;
	pyro.queue_info_count     = 1;
	if (pyrowave_create_device(&pyro, &m_pyro) != PYROWAVE_SUCCESS) {
		m_pyro = nullptr;
		error.Set("The graphics card cannot unpack the pictures");
		return false;
	}
	return true;
}

void Gpu::End() {
	if (m_device != VK_NULL_HANDLE) {
		vkDeviceWaitIdle(m_device);
		if (m_pyro != nullptr) {
			pyrowave_device_destroy(m_pyro);
		}
		vkDestroyQueryPool(m_device, m_moments, nullptr);
		vkDestroyFence(m_device, m_fence, nullptr);
		vkDestroyCommandPool(m_device, m_pool, nullptr);
		vkDestroyDevice(m_device, nullptr);
	}
	if (m_surface != VK_NULL_HANDLE) {
		SDL_Vulkan_DestroySurface(m_instance, m_surface, nullptr);
	}
	if (m_instance != VK_NULL_HANDLE) {
		vkDestroyInstance(m_instance, nullptr);
	}
	m_pyro             = nullptr;
	m_moments          = VK_NULL_HANDLE;
	m_fence            = VK_NULL_HANDLE;
	m_commands         = VK_NULL_HANDLE;
	m_pool             = VK_NULL_HANDLE;
	m_queue            = VK_NULL_HANDLE;
	m_device           = VK_NULL_HANDLE;
	m_physical         = VK_NULL_HANDLE;
	m_surface          = VK_NULL_HANDLE;
	m_instance         = VK_NULL_HANDLE;
	m_marked           = 0;
	m_out              = false;
	m_knows_when_shown = false;
	m_pretend_lost     = false;
}

uint32_t Gpu::MemoryType(uint32_t bits, VkMemoryPropertyFlags need, VkMemoryPropertyFlags like) const {
	for (const VkMemoryPropertyFlags want: {need | like, need}) {
		for (uint32_t i = 0; i < m_memory.memoryTypeCount; i++) {
			if ((bits >> i & 1u) != 0 && (m_memory.memoryTypes[i].propertyFlags & want) == want) {
				return i;
			}
		}
	}
	return UINT32_MAX;
}

bool Gpu::RemakeSurface() {
	SDL_Vulkan_DestroySurface(m_instance, m_surface, nullptr);
	m_surface = VK_NULL_HANDLE;
	return SDL_Vulkan_CreateSurface(m_window, m_instance, nullptr, &m_surface);
}

VkResult Gpu::Finish() {
	if (!m_out) {
		return VK_SUCCESS;
	}
	VkResult r = vkWaitForFences(m_device, 1, &m_fence, VK_TRUE, HANGS_NS);
	if (r == VK_TIMEOUT) {
		return VK_ERROR_DEVICE_LOST;
	}
	if (r != VK_SUCCESS) {
		return r;
	}
	m_out = false;
	if (m_can_mark && m_marked == MOMENTS) {
		r = vkGetQueryPoolResults(m_device, m_moments, 0, MOMENTS, sizeof(m_at), m_at.data(), sizeof(uint64_t), VK_QUERY_RESULT_64_BIT);
	}
	return r == VK_NOT_READY ? VK_SUCCESS : r;
}

VkResult Gpu::BeginFrame() {
	VkResult r = Finish();
	if (r != VK_SUCCESS || (r = vkResetCommandPool(m_device, m_pool, 0)) != VK_SUCCESS) {
		return r;
	}
	const VkCommandBufferBeginInfo begin {VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO, nullptr, VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT};
	if ((r = vkBeginCommandBuffer(m_commands, &begin)) != VK_SUCCESS) {
		return r;
	}
	m_marked = 0;
	vkCmdResetQueryPool(m_commands, m_moments, 0, MOMENTS);
	return VK_SUCCESS;
}

void Gpu::Mark(Moment moment) {
	if (m_can_mark) {
		vkCmdWriteTimestamp2(m_commands, moment == Moment::Begin ? VK_PIPELINE_STAGE_2_TOP_OF_PIPE_BIT : VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT, m_moments,
		                     static_cast<uint32_t>(moment));
		m_marked++;
	}
}

VkResult Gpu::Submit(VkSemaphore wait, VkSemaphore signal) {
	VkResult r = vkEndCommandBuffer(m_commands);
	if (r != VK_SUCCESS) {
		return r;
	}
	VkSemaphoreSubmitInfo     waits {VK_STRUCTURE_TYPE_SEMAPHORE_SUBMIT_INFO, nullptr, wait, 0, VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT, 0};
	VkSemaphoreSubmitInfo     signals {VK_STRUCTURE_TYPE_SEMAPHORE_SUBMIT_INFO, nullptr, signal, 0, VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT, 0};
	VkCommandBufferSubmitInfo commands {VK_STRUCTURE_TYPE_COMMAND_BUFFER_SUBMIT_INFO, nullptr, m_commands, 0};
	VkSubmitInfo2             submit {VK_STRUCTURE_TYPE_SUBMIT_INFO_2};
	submit.waitSemaphoreInfoCount   = wait != VK_NULL_HANDLE ? 1 : 0;
	submit.pWaitSemaphoreInfos      = &waits;
	submit.commandBufferInfoCount   = 1;
	submit.pCommandBufferInfos      = &commands;
	submit.signalSemaphoreInfoCount = signal != VK_NULL_HANDLE ? 1 : 0;
	submit.pSignalSemaphoreInfos    = &signals;
	if ((r = vkResetFences(m_device, 1, &m_fence)) != VK_SUCCESS || (r = vkQueueSubmit2(m_queue, 1, &submit, m_fence)) != VK_SUCCESS) {
		return r;
	}
	m_out = true;
	return std::exchange(m_pretend_lost, false) ? VK_ERROR_DEVICE_LOST : VK_SUCCESS;
}

uint32_t Gpu::TookUs(Moment from, Moment to) const {
	const uint64_t a = m_at[static_cast<size_t>(from)];
	const uint64_t b = m_at[static_cast<size_t>(to)];
	return b > a ? static_cast<uint32_t>(static_cast<double>(b - a) * static_cast<double>(m_properties.limits.timestampPeriod) / 1000.0) : 0;
}

} // namespace KytyLink
