#include "app/headset/runtime.h"

#include "app/headset/xrStart.h"

#include <algorithm>
#include <array>
#include <cstdio>
#include <cstring>
#include <iterator>

namespace KytyLink {

namespace {

// Those of the list that the runtime has are asked for.
constexpr std::array OF_USE = {XR_EXT_EYE_GAZE_INTERACTION_EXTENSION_NAME, XR_EXT_USER_PRESENCE_EXTENSION_NAME, FRAME_CONTROLLERS,
                               XR_META_TOUCH_CONTROLLER_PLUS_EXTENSION_NAME, XR_EXT_HP_MIXED_REALITY_CONTROLLER_EXTENSION_NAME, XR_BD_CONTROLLER_INTERACTION_EXTENSION_NAME,
                               XR_BD_ULTRA_CONTROLLER_INTERACTION_EXTENSION_NAME, XR_FB_DISPLAY_REFRESH_RATE_EXTENSION_NAME, XR_EXT_PERFORMANCE_SETTINGS_EXTENSION_NAME, XR_FB_COLOR_SPACE_EXTENSION_NAME,
                               XR_SONY_SWAPCHAIN_COLOR_SPACE_EXTENSION_NAME, XR_SONY_HDR_METADATA_EXTENSION_NAME};

// These are for the controllers' looks alone (Runtime::GivesModels), and need each other.
constexpr std::array FOR_MODELS = {XR_EXT_UUID_EXTENSION_NAME, XR_EXT_RENDER_MODEL_EXTENSION_NAME, XR_EXT_INTERACTION_RENDER_MODEL_EXTENSION_NAME, XR_FB_RENDER_MODEL_EXTENSION_NAME};

constexpr uint32_t LEAST_EYE = 256; // a runtime that says less does not mean it

std::vector<std::string> Words(const std::string& text) {
	std::vector<std::string> words(1);
	for (const char c: text) {
		if (c == ' ') {
			words.emplace_back();
		} else if (c != '\0') {
			words.back() += c;
		}
	}
	std::erase(words, "");
	return words;
}

} // namespace

void Runtime::Say(Error& error, const char* what, XrResult result) const {
	std::array<char, 150> text;
	std::snprintf(text.data(), text.size(), "%s: %s", what, m_calls.Name(m_instance, result).c_str());
	error.Set(text.data());
}

bool Runtime::Has(const char* extension) const {
	return std::ranges::find(m_extensions, extension) != m_extensions.end();
}

std::string Runtime::Extensions() const {
	std::string all;
	for (const auto& name: m_extensions) {
		all += (all.empty() ? "" : " ") + name;
	}
	return all;
}

bool Runtime::Begin(Error& error) {
	if (!m_away) {
		End();
		if (!MakeInstance(error)) {
			End();
			return false;
		}
	}
	if (!FindHeadset(error)) {
		m_system = XR_NULL_SYSTEM_ID;
		if (!m_away) {
			End();
		}
		return false;
	}
	return true;
}

void Runtime::End() {
	if (m_instance != XR_NULL_HANDLE) {
		m_calls.DestroyInstance(m_instance);
	}
	m_calls    = {};
	m_instance = XR_NULL_HANDLE;
	m_system   = XR_NULL_SYSTEM_ID;
	m_extensions.clear();
	m_offers.clear();
	m_colours.reset();
	m_name.clear();
	m_away = m_eyes = m_worn = false;
	m_models                 = Models::None;
	m_blend                  = XR_ENVIRONMENT_BLEND_MODE_OPAQUE;
}

bool Runtime::MakeInstance(Error& error) {
	if (!TellLoader(m_way) || !m_calls.Find(m_way)) {
		error.Set("No OpenXR");
		return false;
	}
	uint32_t count = 0;
	XrResult r     = m_calls.EnumerateInstanceExtensionProperties(nullptr, 0, &count, nullptr);
	if (r == XR_ERROR_RUNTIME_UNAVAILABLE) {
		error.Set("No headset software");
		return false;
	}
	if (XR_FAILED(r)) {
		Say(error, "OpenXR silent", r);
		return false;
	}
	std::vector<XrExtensionProperties> offered(count, {XR_TYPE_EXTENSION_PROPERTIES});
	if (XR_FAILED(r = m_calls.EnumerateInstanceExtensionProperties(nullptr, count, &count, offered.data()))) {
		Say(error, "OpenXR silent", r);
		return false;
	}
	offered.resize(std::min<size_t>(count, offered.size()));
	m_offers.clear();
	for (const auto& e: offered) {
		m_offers.emplace_back(e.extensionName);
	}
	const auto is_there = [&](const char* name) {
		return std::ranges::any_of(offered, [&](const auto& e) { return std::strcmp(e.extensionName, name) == 0; });
	};
	if (!is_there(XR_KHR_VULKAN_ENABLE_EXTENSION_NAME)) {
		error.Set("OpenXR without Vulkan");
		return false;
	}
	std::vector<const char*> use {XR_KHR_VULKAN_ENABLE_EXTENSION_NAME};
	std::ranges::copy_if(OF_USE, std::back_inserter(use), is_there);
	XrInstanceCreateInfo info {XR_TYPE_INSTANCE_CREATE_INFO};
	if (const auto place = PlaceOfApp(); place.extension != nullptr && is_there(place.extension)) {
		use.push_back(place.extension);
		info.next = place.next;
	}
	std::snprintf(info.applicationInfo.applicationName, sizeof(info.applicationInfo.applicationName), "KytyLink");
	info.applicationInfo.applicationVersion = 1;
	info.applicationInfo.apiVersion         = XR_API_VERSION_1_0; // every runtime has it
	const size_t needed                     = use.size();
	std::ranges::copy_if(FOR_MODELS, std::back_inserter(use), is_there);
	info.enabledExtensionCount = static_cast<uint32_t>(use.size());
	info.enabledExtensionNames = use.data();
	r                          = m_calls.CreateInstance(&info, &m_instance);
	m_without_models           = XR_FAILED(r) && use.size() != needed;
	if (m_without_models) { // (one that has them and not what they need: how a controller looks is no reason to show nothing at all)
		use.resize(needed);
		info.enabledExtensionCount = static_cast<uint32_t>(needed);
		r                          = m_calls.CreateInstance(&info, &m_instance);
	}
	if (XR_FAILED(r)) {
		m_instance = XR_NULL_HANDLE;
		Say(error, "OpenXR not started", r);
		return false;
	}
	if (!m_calls.Find(m_way, m_instance)) {
		if (m_calls.DestroyInstance == nullptr) {
			m_instance = XR_NULL_HANDLE;
		}
		error.Set("OpenXR incomplete");
		return false;
	}
	m_extensions.assign(use.begin(), use.end());
	return true;
}

bool Runtime::FindHeadset(Error& error) {
	const XrSystemGetInfo wanted {XR_TYPE_SYSTEM_GET_INFO, nullptr, XR_FORM_FACTOR_HEAD_MOUNTED_DISPLAY};
	XrResult              r = m_calls.GetSystem(m_instance, &wanted, &m_system);
	m_away                  = r == XR_ERROR_FORM_FACTOR_UNAVAILABLE;
	if (XR_FAILED(r)) {
		Say(error, "No headset", r);
		return false;
	}
	const bool                              may_gaze = Has(XR_EXT_EYE_GAZE_INTERACTION_EXTENSION_NAME);
	const bool                              may_know = Has(XR_EXT_USER_PRESENCE_EXTENSION_NAME);
	XrSystemUserPresencePropertiesEXT       presence {XR_TYPE_SYSTEM_USER_PRESENCE_PROPERTIES_EXT};
	XrSystemEyeGazeInteractionPropertiesEXT gaze {XR_TYPE_SYSTEM_EYE_GAZE_INTERACTION_PROPERTIES_EXT, may_know ? &presence : nullptr};
	XrSystemProperties                      properties {XR_TYPE_SYSTEM_PROPERTIES};
	properties.next = may_gaze ? static_cast<void*>(&gaze) : may_know ? static_cast<void*>(&presence) : nullptr;
	XrSystemColorSpacePropertiesFB colours {XR_TYPE_SYSTEM_COLOR_SPACE_PROPERTIES_FB, properties.next};
	const bool                     may_colour = Has(XR_FB_COLOR_SPACE_EXTENSION_NAME);
	if (may_colour) {
		properties.next = &colours;
	}
	XrSystemRenderModelPropertiesFB models {XR_TYPE_SYSTEM_RENDER_MODEL_PROPERTIES_FB, properties.next};
	if (Has(XR_FB_RENDER_MODEL_EXTENSION_NAME)) {
		properties.next = &models;
	}
	if (XR_FAILED(r = m_calls.GetSystemProperties(m_instance, m_system, &properties))) {
		Say(error, "Headset unknown", r);
		return false;
	}
	m_colours = may_colour ? std::optional(colours.colorSpace) : std::nullopt;
	m_eyes = may_gaze && gaze.supportsEyeGazeInteraction == XR_TRUE;
	m_worn = may_know && presence.supportsUserPresence == XR_TRUE;
	SeeModels(models.supportsRenderModelLoading == XR_TRUE);

	std::array<XrViewConfigurationView, 2> views = {{{XR_TYPE_VIEW_CONFIGURATION_VIEW}, {XR_TYPE_VIEW_CONFIGURATION_VIEW}}};
	uint32_t                               count = 0;
	r = m_calls.EnumerateViewConfigurationViews(m_instance, m_system, XR_VIEW_CONFIGURATION_TYPE_PRIMARY_STEREO, 2, &count, views.data());
	if (XR_FAILED(r) || count != 2) {
		Say(error, "No two eyes", r);
		return false;
	}
	m_most_width  = std::min(views[0].maxImageRectWidth, properties.graphicsProperties.maxSwapchainImageWidth);
	m_most_height = std::min(views[0].maxImageRectHeight, properties.graphicsProperties.maxSwapchainImageHeight);
	m_width       = std::clamp(views[0].recommendedImageRectWidth, LEAST_EYE, std::max(m_most_width, LEAST_EYE));
	m_height      = std::clamp(views[0].recommendedImageRectHeight, LEAST_EYE, std::max(m_most_height, LEAST_EYE));

	std::array<XrEnvironmentBlendMode, 8> modes = {};
	r = m_calls.EnumerateEnvironmentBlendModes(m_instance, m_system, XR_VIEW_CONFIGURATION_TYPE_PRIMARY_STEREO, static_cast<uint32_t>(modes.size()), &count, modes.data());
	if (XR_SUCCEEDED(r) && count != 0 && std::find(modes.begin(), modes.begin() + count, m_blend) == modes.begin() + count) {
		m_blend = modes[0]; // the headset's favourite: one through which the room is seen
	}

	XrInstanceProperties runtime {XR_TYPE_INSTANCE_PROPERTIES};
	m_calls.GetInstanceProperties(m_instance, &runtime);
	std::array<char, 460> text;
	std::snprintf(text.data(), text.size(), "%s by %s %u.%u.%u", properties.systemName, runtime.runtimeName, static_cast<unsigned>(XR_VERSION_MAJOR(runtime.runtimeVersion)),
	              static_cast<unsigned>(XR_VERSION_MINOR(runtime.runtimeVersion)), static_cast<unsigned>(XR_VERSION_PATCH(runtime.runtimeVersion)));
	m_name = text.data();
	return true;
}

void Runtime::SeeModels(bool may_load) {
	const auto& c      = m_calls;
	const bool  moving = Has(XR_EXT_RENDER_MODEL_EXTENSION_NAME) && Has(XR_EXT_INTERACTION_RENDER_MODEL_EXTENSION_NAME) && c.EnumerateInteractionRenderModelIdsEXT != nullptr &&
	                    c.CreateRenderModelEXT != nullptr && c.DestroyRenderModelEXT != nullptr && c.GetRenderModelPropertiesEXT != nullptr && c.CreateRenderModelSpaceEXT != nullptr &&
	                    c.CreateRenderModelAssetEXT != nullptr && c.DestroyRenderModelAssetEXT != nullptr && c.GetRenderModelAssetDataEXT != nullptr &&
	                    c.GetRenderModelAssetPropertiesEXT != nullptr && c.GetRenderModelStateEXT != nullptr && c.GetRenderModelPoseTopLevelUserPathEXT != nullptr;
	const bool  whole  = may_load && Has(XR_FB_RENDER_MODEL_EXTENSION_NAME) && c.EnumerateRenderModelPathsFB != nullptr && c.GetRenderModelPropertiesFB != nullptr && c.LoadRenderModelFB != nullptr;
	const auto  offers = [this](const char* name) { return std::ranges::find(m_offers, name) != m_offers.end(); };
	const bool  has    = offers(XR_EXT_INTERACTION_RENDER_MODEL_EXTENSION_NAME) || offers(XR_FB_RENDER_MODEL_EXTENSION_NAME);
	m_models           = moving ? Models::Moving : whole ? Models::Whole : Models::None;
	m_no_models        = !has ? "the headset's software has no models of its controllers"
	                   : m_without_models ? "the headset's software has models of its controllers, and does not start for an app that asks for them"
	                                      : "the headset's software has models of its controllers, and does not give them to this app";
}

GpuWish Runtime::Wish() {
	const auto names = [this](auto call) {
		uint32_t    size = 0;
		std::string text;
		if (XR_SUCCEEDED(call(m_instance, m_system, 0, &size, nullptr))) {
			text.resize(size);
			if (XR_FAILED(call(m_instance, m_system, size, &size, text.data()))) {
				text.clear();
			}
		}
		return Words(text);
	};
	// (It has to be asked before a session, whatever it says: what we need is newer than what any of them does.)
	XrGraphicsRequirementsVulkanKHR versions {XR_TYPE_GRAPHICS_REQUIREMENTS_VULKAN_KHR};
	m_calls.GetVulkanGraphicsRequirementsKHR(m_instance, m_system, &versions);
	return {.instance = names(m_calls.GetVulkanInstanceExtensionsKHR),
	        .device   = names(m_calls.GetVulkanDeviceExtensionsKHR),
	        .card     = [this](VkInstance instance) {
		        VkPhysicalDevice card = VK_NULL_HANDLE;
		        return XR_SUCCEEDED(m_calls.GetVulkanGraphicsDeviceKHR(m_instance, m_system, instance, &card)) ? card : VkPhysicalDevice {VK_NULL_HANDLE};
	        }};
}

} // namespace KytyLink
