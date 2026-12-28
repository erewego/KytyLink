#include "app/player/gpu.h"

#include <SDL3/SDL_vulkan.h>

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <type_traits>
#include <utility>

namespace KytyLink {

namespace {

// KYTYLINK_ASK_WHEN_SEEN=1: the driver is asked when a picture was seen. Not by itself: VK_EXT_present_timing is new, and one driver tells times that cannot be (full
// screen, NVIDIA 621.47). Without it the time at which the picture was handed over counts, which is up to a refresh or so before that.
bool AsksWhenSeen() {
	static const bool asks = [] {
		const char* v = SDL_getenv("KYTYLINK_ASK_WHEN_SEEN");
		return v != nullptr && v[0] == '1' && v[1] == '\0';
	}();
	return asks;
}

constexpr std::array TIMES {VK_KHR_PRESENT_ID_2_EXTENSION_NAME, VK_KHR_CALIBRATED_TIMESTAMPS_EXTENSION_NAME, VK_EXT_PRESENT_TIMING_EXTENSION_NAME};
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
	return Start(error);
}

bool Gpu::Begin(const GpuWish& wish, Error& error) {
	End();
	m_window = nullptr;
	m_wish   = wish;
	return Start(error);
}

bool Gpu::Start(Error& error) {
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
			error.Set("Wrong window");
			return false;
		}
		volkInitializeCustom(way);
	} else if (volkInitialize() != VK_SUCCESS) {
		error.Set("No Vulkan");
		return false;
	}
	m_instance_extensions.clear();
	if (m_window != nullptr) {
		uint32_t    count = 0;
		const auto* names = SDL_Vulkan_GetInstanceExtensions(&count);
		m_instance_extensions.assign(names, names + (names != nullptr ? count : 0));
	}
	for (const auto& name: m_wish.instance) {
		m_instance_extensions.push_back(name.c_str());
	}
	if (m_window != nullptr) { // else no driver says that a window can have HDR
		uint32_t count = 0;
		vkEnumerateInstanceExtensionProperties(nullptr, &count, nullptr);
		std::vector<VkExtensionProperties> there(count);
		vkEnumerateInstanceExtensionProperties(nullptr, &count, there.data());
		there.resize(count);
		if (Has(there, VK_EXT_SWAPCHAIN_COLOR_SPACE_EXTENSION_NAME)) {
			m_instance_extensions.push_back(VK_EXT_SWAPCHAIN_COLOR_SPACE_EXTENSION_NAME);
		}
		const bool asked = std::any_of(m_instance_extensions.begin(), m_instance_extensions.end(),
		                               [](const char* name) { return std::strcmp(name, VK_KHR_GET_SURFACE_CAPABILITIES_2_EXTENSION_NAME) == 0; });
		if (AsksWhenSeen() && !asked && Has(there, VK_KHR_GET_SURFACE_CAPABILITIES_2_EXTENSION_NAME)) { // else none says when a picture was seen
			m_instance_extensions.push_back(VK_KHR_GET_SURFACE_CAPABILITIES_2_EXTENSION_NAME);
		}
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
		SayResult(error, "Vulkan failed", r);
		return false;
	}
	volkLoadInstance(m_instance); // for whichever device: a lost one is made anew
	if (m_window != nullptr && !SDL_Vulkan_CreateSurface(m_window, m_instance, nullptr, &m_surface)) {
		m_surface = VK_NULL_HANDLE;
		error.Set("No surface");
		return false;
	}
	return true;
}

// Takes this one when it has all that is needed.
bool Gpu::Try(VkPhysicalDevice card) {
	VkPhysicalDeviceProperties properties;
	vkGetPhysicalDeviceProperties(card, &properties);
	if (properties.apiVersion < VK_API_VERSION_1_3 || (m_surface != VK_NULL_HANDLE && !Has(ExtensionsOf(card), VK_KHR_SWAPCHAIN_EXTENSION_NAME))) {
		return false;
	}
	uint32_t count = 0;
	vkGetPhysicalDeviceQueueFamilyProperties(card, &count, nullptr);
	std::vector<VkQueueFamilyProperties> families(count);
	vkGetPhysicalDeviceQueueFamilyProperties(card, &count, families.data());
	constexpr VkQueueFlags NEED = VK_QUEUE_GRAPHICS_BIT | VK_QUEUE_COMPUTE_BIT;
	for (uint32_t i = 0; i < count; i++) {
		VkBool32 shows = VK_TRUE;
		if (m_surface != VK_NULL_HANDLE && vkGetPhysicalDeviceSurfaceSupportKHR(card, i, m_surface, &shows) != VK_SUCCESS) {
			shows = VK_FALSE;
		}
		if ((families[i].queueFlags & NEED) == NEED && shows == VK_TRUE) {
			m_physical   = card;
			m_family     = i;
			m_properties = properties;
			m_can_mark   = families[i].timestampValidBits != 0;
			return true;
		}
	}
	return false;
}

bool Gpu::PickCard(Error& error) {
	if (m_wish.card) {
		auto* const card = m_wish.card(m_instance);
		if (card == VK_NULL_HANDLE) {
			error.Set("No headset GPU");
			return false;
		}
		m_physical = card; // (so that a report can say what it is)
		vkGetPhysicalDeviceProperties(card, &m_properties);
		Describe();
		if (!Try(card)) {
			error.Set("No Vulkan 1.3");
			return false;
		}
		vkGetPhysicalDeviceMemoryProperties(m_physical, &m_memory);
		return true;
	}
	uint32_t count = 0;
	vkEnumeratePhysicalDevices(m_instance, &count, nullptr);
	std::vector<VkPhysicalDevice> cards(count);
	vkEnumeratePhysicalDevices(m_instance, &count, cards.data());
	cards.resize(count);
	int best = -1;
	for (auto* const card: cards) {
		VkPhysicalDeviceProperties properties;
		vkGetPhysicalDeviceProperties(card, &properties);
		const int rank = properties.deviceType == VK_PHYSICAL_DEVICE_TYPE_DISCRETE_GPU     ? 3
		                 : properties.deviceType == VK_PHYSICAL_DEVICE_TYPE_INTEGRATED_GPU ? 2
		                 : properties.deviceType == VK_PHYSICAL_DEVICE_TYPE_CPU            ? 0
		                                                                                   : 1;
		if (rank > best && Try(card)) {
			best = rank;
		}
	}
	if (m_physical == VK_NULL_HANDLE) {
		error.Set("No Vulkan 1.3");
		return false;
	}
	vkGetPhysicalDeviceMemoryProperties(m_physical, &m_memory);
	return true;
}

void Gpu::Describe() {
	VkPhysicalDeviceDriverProperties driver {VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_DRIVER_PROPERTIES};
	VkPhysicalDeviceProperties2      all {VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_PROPERTIES_2, &driver};
	vkGetPhysicalDeviceProperties2(m_physical, &all);
	std::array<char, 600> text;
	std::snprintf(text.data(), text.size(), "%s %s (%08x), Vulkan %u.%u.%u", driver.driverName, driver.driverInfo, m_properties.driverVersion, VK_API_VERSION_MAJOR(m_properties.apiVersion),
	              VK_API_VERSION_MINOR(m_properties.apiVersion), VK_API_VERSION_PATCH(m_properties.apiVersion));
	m_driver = text.data();
	for (char& c: m_driver) { // it is one line in a file
		c = c == '\n' || c == '\r' ? ' ' : c;
	}
}

// The last of the structures in the chain, and the last of the extensions: nothing else is changed when they go.
void Gpu::NoTimes() {
	if (std::exchange(m_says_when_seen, false)) {
		(m_knows_when_shown ? m_present_wait.pNext : m_features_13.pNext) = nullptr;
		m_device_extensions.resize(m_device_extensions.size() - TIMES.size());
	}
}

// Only what PyroWave's shaders and Granite are built on, and what is used here.
void Gpu::AskForLittle() {
	NoTimes();
	const auto only = [](auto& features, auto... wanted) {
		auto few  = std::remove_reference_t<decltype(features)> {};
		few.sType = features.sType;
		few.pNext = features.pNext;
		((few.*wanted = features.*wanted), ...);
		features = few;
	};
	VkPhysicalDeviceFeatures few {};
	few.shaderInt16                          = m_features.features.shaderInt16;
	few.shaderStorageImageWriteWithoutFormat = m_features.features.shaderStorageImageWriteWithoutFormat;
	m_features.features                      = few;
	only(m_features_11, &VkPhysicalDeviceVulkan11Features::storageBuffer16BitAccess);
	only(m_features_12, &VkPhysicalDeviceVulkan12Features::storageBuffer8BitAccess, &VkPhysicalDeviceVulkan12Features::shaderFloat16, &VkPhysicalDeviceVulkan12Features::scalarBlockLayout,
	     &VkPhysicalDeviceVulkan12Features::timelineSemaphore, &VkPhysicalDeviceVulkan12Features::hostQueryReset, &VkPhysicalDeviceVulkan12Features::descriptorBindingPartiallyBound);
	only(m_features_13, &VkPhysicalDeviceVulkan13Features::subgroupSizeControl, &VkPhysicalDeviceVulkan13Features::computeFullSubgroups, &VkPhysicalDeviceVulkan13Features::synchronization2,
	     &VkPhysicalDeviceVulkan13Features::dynamicRendering);
}

bool Gpu::MakeDevice(Error& error) {
	Describe();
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
	m_present_id_2       = {VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_PRESENT_ID_2_FEATURES_KHR, &m_present_timing};
	m_present_timing     = {VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_PRESENT_TIMING_FEATURES_EXT};
	const bool may_say   = AsksWhenSeen() && m_surface != VK_NULL_HANDLE && vkGetPhysicalDeviceSurfaceCapabilities2KHR != nullptr &&
	                       std::all_of(TIMES.begin(), TIMES.end(), [&](const char* name) { return Has(there, name); });
	if (may_say) {
		(may_know ? m_present_wait.pNext : m_features_13.pNext) = &m_present_id_2;
	}
	vkGetPhysicalDeviceFeatures2(m_physical, &m_features); // all that it has: PyroWave takes from them what it can use. Without what only costs:
	m_features.features.robustBufferAccess = VK_FALSE;
	m_features_11.protectedMemory          = VK_FALSE;
	m_features_13.robustImageAccess        = VK_FALSE;
	if (m_features_13.dynamicRendering == VK_FALSE || m_features_13.synchronization2 == VK_FALSE || m_features_12.descriptorBindingPartiallyBound == VK_FALSE) {
		error.Set("Old driver");
		return false;
	}
	m_knows_when_shown = may_know && m_present_id.presentId == VK_TRUE && m_present_wait.presentWait == VK_TRUE;
	if (m_surface != VK_NULL_HANDLE) {
		m_device_extensions.push_back(VK_KHR_SWAPCHAIN_EXTENSION_NAME);
		if (m_tells_light = Has(there, VK_EXT_HDR_METADATA_EXTENSION_NAME); m_tells_light) {
			m_device_extensions.push_back(VK_EXT_HDR_METADATA_EXTENSION_NAME);
		}
	}
	if (m_knows_when_shown) {
		m_device_extensions.push_back(VK_KHR_PRESENT_ID_EXTENSION_NAME);
		m_device_extensions.push_back(VK_KHR_PRESENT_WAIT_EXTENSION_NAME);
	} else {
		m_features_13.pNext = nullptr;
	}
	for (const auto& name: m_wish.device) {
		m_device_extensions.push_back(name.c_str());
	}
	m_says_when_seen = may_say && m_present_id_2.presentId2 == VK_TRUE && m_present_timing.presentTiming == VK_TRUE;
	(m_knows_when_shown ? m_present_wait.pNext : m_features_13.pNext) = m_says_when_seen ? &m_present_id_2 : nullptr;
	if (m_says_when_seen) {
		m_present_timing.presentAtAbsoluteTime = m_present_timing.presentAtRelativeTime = VK_FALSE;
		m_device_extensions.insert(m_device_extensions.end(), TIMES.begin(), TIMES.end());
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
	VkResult r                            = std::exchange(m_pretend_refuses, false) ? VK_ERROR_INITIALIZATION_FAILED : vkCreateDevice(m_physical, &m_device_info, nullptr, &m_device);
	if (r != VK_SUCCESS && r != VK_ERROR_DEVICE_LOST) { // some drivers cannot do all at once that they say they can
		AskForLittle();
		r = vkCreateDevice(m_physical, &m_device_info, nullptr, &m_device);
	}
	if (r != VK_SUCCESS) {
		m_device = VK_NULL_HANDLE;
		SayResult(error, "GPU failed", r);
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
		SayResult(error, "No GPU memory", r);
		return false;
	}
	const VkCommandBufferAllocateInfo commands {VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO, nullptr, m_pool, VK_COMMAND_BUFFER_LEVEL_PRIMARY, 1};
	if ((r = vkAllocateCommandBuffers(m_device, &commands, &m_commands)) != VK_SUCCESS) {
		SayResult(error, "No GPU memory", r);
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
		error.Set("GPU unsuited");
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
	m_says_when_seen   = false;
	m_tells_light      = false;
	m_pretend_lost     = false;
	m_wish             = {};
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
