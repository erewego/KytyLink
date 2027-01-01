#ifdef _WIN32
#define _CRT_SECURE_NO_WARNINGS // for strcpy
#endif
#include "made-up-headset.h"

#include "made-up-model.h"
#include "openxr-places.h"
#include "transport/sleeper.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <deque>
#include <map>
#include <mutex>
#include <set>
#include <utility>

using namespace KytyLink;

namespace {

Pose FromXr(const XrPosef& p) {
	return {{p.orientation.x, p.orientation.y, p.orientation.z, p.orientation.w}, {p.position.x, p.position.y, p.position.z}};
}

XrPosef ToXr(const Pose& p) {
	return {{p.orientation[0], p.orientation[1], p.orientation[2], p.orientation[3]}, {p.position[0], p.position[1], p.position[2]}};
}

constexpr uint32_t IMAGES = 3;

struct Space {
	enum class Kind : uint8_t { Head, Local, Room, Hand, Gaze, Model } kind = Kind::Room;
	size_t   hand   = 0;
	uint64_t model  = 0; // XrRenderModelIdEXT
	XrAction action = XR_NULL_HANDLE; // that it is a hand's by
	Pose     offset;
};

struct Action {
	std::string  name;
	XrActionType type = XR_ACTION_TYPE_BOOLEAN_INPUT;
	bool         hands = false;
};

// XrRenderModelEXT or XrRenderModelAssetEXT.
struct ModelInUse {
	uint64_t             id   = 0;
	size_t               hand = 0;
	bool                 file = false;
	std::vector<uint8_t> bytes;
	bool                 ended = false;
};

struct Chain {
	uint32_t                    width  = 0;
	uint32_t                    height = 0;
	uint32_t                    layers = 0;
	VkFormat                    format = VK_FORMAT_UNDEFINED;
	bool                        pq     = false;
	float                       told   = 0; // nits
	std::vector<VkImage>        images;
	std::vector<VkDeviceMemory> memory;
	uint32_t                    next  = 0;
	int                         given = -1; // the last one that was
	bool                        taken = false;
	bool                        ready = false;
};

struct Shown {
	XrCompositionLayerProjection                    around {};
	std::array<XrCompositionLayerProjectionView, 2> views {};
	XrCompositionLayerQuad                          quad {};
	bool                                            is_quad = false;
};

// Nothing: there are no such controllers.
const OpenXrKind* KindOf(const std::string& profile) {
	const auto& all = OpenXrKinds();
	const auto  at  = std::ranges::find_if(all, [&](const OpenXrKind& k) { return k.profile == profile; });
	return at != all.end() ? &*at : nullptr;
}

float ToLight(float c) {
	return c <= 0.04045f ? c / 12.92f : std::pow((c + 0.055f) / 1.055f, 2.4f);
}

uint8_t ToByte(float light) {
	const float c = std::clamp(light, 0.0f, 1.0f);
	return static_cast<uint8_t>(std::lround(255 * (c <= 0.0031308f ? c * 12.92f : 1.055f * std::pow(c, 1 / 2.4f) - 0.055f)));
}

float FromPq(float pq) { // nits
	const float p = std::pow(std::clamp(pq, 0.0f, 1.0f), 1 / 78.84375f);
	return 10000 * std::pow(std::max(p - 0.8359375f, 0.0f) / (18.8515625f - 18.6875f * p), 1 / 0.1593017578125f);
}

float FromHalf(uint16_t half) {
	const int   exponent = half >> 10u & 31u;
	const float mantissa = static_cast<float>(half & 1023u) / 1024.0f;
	const float value    = exponent == 0 ? std::ldexp(mantissa, -14) : std::ldexp(1 + mantissa, exponent - 15);
	return (half >> 15u) != 0 ? -value : value;
}

using Colour4 = std::array<float, 4>;

struct Pixels {
	uint32_t             width  = 0;
	uint32_t             height = 0;
	std::vector<Colour4> light;

	[[nodiscard]] Colour4 At(float u, float v) const {
		const float x = std::clamp(u * static_cast<float>(width) - 0.5f, 0.0f, static_cast<float>(width - 1));
		const float y = std::clamp(v * static_cast<float>(height) - 0.5f, 0.0f, static_cast<float>(height - 1));
		const auto  x0 = static_cast<uint32_t>(x);
		const auto  y0 = static_cast<uint32_t>(y);
		const auto  x1 = std::min(x0 + 1, width - 1);
		const auto  y1 = std::min(y0 + 1, height - 1);
		const float a  = x - static_cast<float>(x0);
		const float b  = y - static_cast<float>(y0);
		Colour4     c  = {};
		for (size_t i = 0; i < 4; i++) {
			c[i] = (light[size_t {y0} * width + x0][i] * (1 - a) + light[size_t {y0} * width + x1][i] * a) * (1 - b) +
			       (light[size_t {y1} * width + x0][i] * (1 - a) + light[size_t {y1} * width + x1][i] * a) * b;
		}
		return c;
	}
};

} // namespace

struct MadeUpHeadset::Parts {
	Wish                                     wish;
	std::string                              left_ones; // what the left hand has, if that is another kind
	std::vector<std::string>                 broken;
	std::vector<std::string>                 paths = {""}; // XrPath is a place in it
	std::map<std::string, float>             inputs;
	std::map<std::string, float>             synced;
	std::map<std::string, std::vector<XrActionSuggestedBinding>> bindings;
	std::deque<XrEventDataBuffer>            events;
	std::deque<Space>                        spaces; // handles point into these, and nothing is taken out
	std::deque<Action>                       actions;
	std::deque<Chain>                        chains;
	std::set<const void*>                    gone;
	std::vector<Shake>                       shakes;
	std::vector<Shown>                       shown;

	Pose                             head = {{0, 0, 0, 1}, {0, 1.6f, 0}};
	Pose                             local = head;
	std::array<std::optional<Pose>, 2> hands;
	std::optional<Vector3>           gaze;
	std::array<std::optional<XrSpaceLocationFlags>, 2> flags;
	std::array<std::function<Moved(double)>, 3>        moves;

	// The app may ask for models in a thread of its own.
	struct HandModel {
		std::vector<uint8_t> file;
		uint64_t             key = 0; // another file, another key
		uint64_t             id  = 0; // another one each time that the controller comes back
		Pose                 at;
		std::array<XrRenderModelNodeStateEXT, 2> parts {};
	};
	mutable std::recursive_mutex     models_lock;
	std::array<HandModel, 2>         models;
	std::deque<ModelInUse>           models_in_use;
	uint64_t                         last_model  = 100;
	bool                             models_late = false;
	bool                             paths_asked = false;
	size_t                           model_calls = 0;
	size_t                           models_read = 0;

	std::array<Moved, 3>             moved;
	XrExtent2Df                      room       = {3, 2.5f};
	uint32_t                         room_asked = 0;

	bool                             instance = false;
	bool                             session  = false;
	bool                             running  = false;
	bool                             attached = false;
	bool                             lost     = false;
	uint32_t older = 0; // ShowOlder
	uint32_t same  = 0; // GiveSame
	XrSessionState                   state    = XR_SESSION_STATE_UNKNOWN;
	bool                             waited   = false;
	bool                             begun    = false;
	uint32_t                         pictures = 0;
	uint32_t                         sessions = 0;
	uint32_t                         refuse   = 0;
	uint32_t                         fail_spaces = 0;
	uint32_t                         hold     = 0;
	uint64_t                         next_us  = 0;
	uint64_t                         period_us = 11111; // as it says
	uint64_t                         shows_us  = 11111; // and as it is
	std::vector<float>               asked;
	uint32_t                         drawn     = 0;
	uint32_t                         late      = 0;
	float                            rate      = 0;
	int                              colours = -1; // XrColorSpaceFB
	int                              level     = -1;
	std::vector<std::string>         extensions;
	VkPhysicalDevice                 card   = VK_NULL_HANDLE;
	VkDevice                         device = VK_NULL_HANDLE;
	uint32_t                         family = 0;
	Sleeper                          sleeper;

	void Runs(float hz) {
		period_us      = static_cast<uint64_t>(1000000 / hz);
		const auto all = static_cast<size_t>(std::ranges::count_if(asked, [](float r) { return r != 0; }));
		shows_us       = wish.stuck_at != 0 && (wish.obeys_from == 0 || all < wish.obeys_from) ? static_cast<uint64_t>(1000000 / wish.stuck_at) : period_us;
	}
	void Rule(bool kept, const std::string& what) {
		if (!kept) {
			const std::scoped_lock lock(models_lock);
			std::printf("against the rules: %s\n", what.c_str());
			std::fflush(stdout);
			broken.push_back(what);
		}
	}
	template <typename T>
	XrEventDataBuffer& Tell(const T& event) {
		auto& to = events.emplace_back();
		static_assert(sizeof(T) <= sizeof(XrEventDataBuffer));
		std::memcpy(&to, &event, sizeof(T));
		return to;
	}
	void TellModels() { // that its list of them is another one
		if (session && wish.models == Wish::Models::Moving) {
			Tell(XrEventDataInteractionRenderModelsChangedEXT {XR_TYPE_EVENT_DATA_INTERACTION_RENDER_MODELS_CHANGED_EXT, nullptr});
		}
	}
	void Become(std::initializer_list<XrSessionState> states) {
		for (const auto s: states) {
			XrEventDataSessionStateChanged event {XR_TYPE_EVENT_DATA_SESSION_STATE_CHANGED};
			event.session = reinterpret_cast<XrSession>(&session);
			event.state   = s;
			Tell(event);
			state = s;
		}
	}
	void Worn(bool is) {
		wish.worn = is;
		if (wish.knows_worn && session) {
			XrEventDataUserPresenceChangedEXT event {XR_TYPE_EVENT_DATA_USER_PRESENCE_CHANGED_EXT};
			event.session       = reinterpret_cast<XrSession>(&session);
			event.isUserPresent = is ? XR_TRUE : XR_FALSE;
			Tell(event);
		}
	}
	[[nodiscard]] bool IsSeen() const { return state == XR_SESSION_STATE_VISIBLE || state == XR_SESSION_STATE_FOCUSED; }
	[[nodiscard]] std::optional<Pose> InRoom(const Space& space) const {
		switch (space.kind) {
			case Space::Kind::Head: return Joined(head, space.offset);
			case Space::Kind::Local: return Joined(local, space.offset);
			case Space::Kind::Room: return space.offset;
			case Space::Kind::Hand: return hands[space.hand] ? std::optional(Joined(*hands[space.hand], space.offset)) : std::nullopt;
			case Space::Kind::Model:
				return hands[space.hand] && models[space.hand].id == space.model ? std::optional(Joined(*hands[space.hand], models[space.hand].at)) : std::nullopt;
			case Space::Kind::Gaze: break;
		}
		if (!gaze) {
			return std::nullopt;
		}
		const auto& g   = *gaze; // turned from straight ahead to there
		const float w   = 1 - g[2];
		const float len = std::sqrt(g[1] * g[1] + g[0] * g[0] + w * w);
		return Joined(head, {{g[1] / len, -g[0] / len, 0, w / len}, {}});
	}
	[[nodiscard]] Pose EyeInRoom(size_t eye) const { return Joined(head, Upright(eye == 0 ? wish.turned_out : -wish.turned_out, {(eye == 0 ? -0.5f : 0.5f) * wish.eyes_apart, 0, 0})); }
	[[nodiscard]] XrFovf Fov(size_t eye) const {
		return eye == 0 ? wish.left : XrFovf {-wish.left.angleRight, -wish.left.angleLeft, wish.left.angleUp, wish.left.angleDown};
	}
	template <typename T, typename Handle>
	T* Of(std::deque<T>& all, Handle handle, const char* what) {
		auto*      p     = reinterpret_cast<T*>(handle);
		const bool there = std::any_of(all.begin(), all.end(), [&](const T& t) { return &t == p; }) && !gone.contains(p);
		Rule(there, std::string("no such ") + what);
		return there ? p : nullptr;
	}
	[[nodiscard]] const std::string& In(size_t hand) const { return hand == 0 && !left_ones.empty() ? left_ones : wish.controllers; }
	std::string BoundTo(XrAction action, size_t hand);
	Pixels      Read(const Chain& chain, uint32_t image, uint32_t layer, bool nits = false) const;
	void        Forget(Chain& chain);
};

namespace {

MadeUpHeadset::Parts* g = nullptr;

#define RULE(kept, what) g->Rule((kept), (what))

constexpr const char* SIDES[2] = {"/user/hand/left/", "/user/hand/right/"};

uint32_t MemoryFor(uint32_t bits, VkMemoryPropertyFlags need) {
	VkPhysicalDeviceMemoryProperties all;
	vkGetPhysicalDeviceMemoryProperties(g->card, &all);
	for (uint32_t i = 0; i < all.memoryTypeCount; i++) {
		if ((bits >> i & 1u) != 0 && (all.memoryTypes[i].propertyFlags & need) == need) {
			return i;
		}
	}
	return 0;
}

} // namespace

// Where this action is on the controllers that are in the hands; empty: nowhere.
std::string MadeUpHeadset::Parts::BoundTo(XrAction action, size_t hand) {
	for (const auto& b: bindings[In(hand)]) {
		if (b.action == action && paths[b.binding].starts_with(SIDES[hand])) {
			return paths[b.binding];
		}
	}
	return {};
}

void MadeUpHeadset::Parts::Forget(Chain& chain) {
	if (gone.contains(&chain)) {
		return;
	}
	gone.insert(&chain);
	for (uint32_t i = 0; i < chain.images.size(); i++) {
		vkDestroyImage(device, chain.images[i], nullptr);
		vkFreeMemory(device, chain.memory[i], nullptr);
	}
}

// In the queue's own time: the test is in the same thread as the app.
Pixels MadeUpHeadset::Parts::Read(const Chain& chain, uint32_t image, uint32_t layer, bool nits) const {
	VkQueue queue = VK_NULL_HANDLE;
	vkGetDeviceQueue(device, family, 0, &queue);
	vkQueueWaitIdle(queue);
	const bool               large = chain.format == VK_FORMAT_R16G16B16A16_SFLOAT;
	const VkDeviceSize       bytes = VkDeviceSize {chain.width} * chain.height * (large ? 8 : 4);
	VkBufferCreateInfo       info {VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO};
	VkBuffer                 buffer = VK_NULL_HANDLE;
	VkDeviceMemory           memory = VK_NULL_HANDLE;
	VkCommandPool            pool   = VK_NULL_HANDLE;
	VkCommandBuffer          commands = VK_NULL_HANDLE;
	VkMemoryRequirements     needs;
	info.size  = bytes;
	info.usage = VK_BUFFER_USAGE_TRANSFER_DST_BIT;
	vkCreateBuffer(device, &info, nullptr, &buffer);
	vkGetBufferMemoryRequirements(device, buffer, &needs);
	const VkMemoryAllocateInfo allocate {VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO, nullptr, needs.size,
	                                     MemoryFor(needs.memoryTypeBits, VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT | VK_MEMORY_PROPERTY_HOST_CACHED_BIT)};
	vkAllocateMemory(device, &allocate, nullptr, &memory);
	vkBindBufferMemory(device, buffer, memory, 0);
	const VkCommandPoolCreateInfo pools {VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO, nullptr, 0, family};
	vkCreateCommandPool(device, &pools, nullptr, &pool);
	const VkCommandBufferAllocateInfo one {VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO, nullptr, pool, VK_COMMAND_BUFFER_LEVEL_PRIMARY, 1};
	vkAllocateCommandBuffers(device, &one, &commands);
	const VkCommandBufferBeginInfo begin {VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO};
	vkBeginCommandBuffer(commands, &begin);
	VkImageMemoryBarrier turn {VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER, nullptr, VK_ACCESS_MEMORY_WRITE_BIT, VK_ACCESS_MEMORY_READ_BIT | VK_ACCESS_MEMORY_WRITE_BIT,
	                           VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, VK_QUEUE_FAMILY_IGNORED, VK_QUEUE_FAMILY_IGNORED, chain.images[image],
	                           {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, chain.layers}};
	const auto turned = [&] {
		vkCmdPipelineBarrier(commands, VK_PIPELINE_STAGE_ALL_COMMANDS_BIT, VK_PIPELINE_STAGE_ALL_COMMANDS_BIT, 0, 0, nullptr, 0, nullptr, 1, &turn);
		std::swap(turn.oldLayout, turn.newLayout);
	};
	turned();
	VkBufferImageCopy copy {};
	copy.imageSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, layer, 1};
	copy.imageExtent      = {chain.width, chain.height, 1};
	vkCmdCopyImageToBuffer(commands, chain.images[image], VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, buffer, 1, &copy);
	turned();
	vkEndCommandBuffer(commands);
	VkSubmitInfo submit {VK_STRUCTURE_TYPE_SUBMIT_INFO};
	submit.commandBufferCount = 1;
	submit.pCommandBuffers    = &commands;
	vkQueueSubmit(queue, 1, &submit, VK_NULL_HANDLE);
	vkQueueWaitIdle(queue);
	void* mapped = nullptr;
	vkMapMemory(device, memory, 0, VK_WHOLE_SIZE, 0, &mapped);
	Pixels      out {chain.width, chain.height, std::vector<Colour4>(size_t {chain.width} * chain.height)};
	const auto* small = static_cast<const uint8_t*>(mapped);
	const auto* half  = static_cast<const uint16_t*>(mapped);
	std::array<float, 256> light {};
	for (size_t i = 0; i < light.size(); i++) {
		light[i] = ToLight(static_cast<float>(i) / 255);
	}
	const bool blue_first = chain.format == VK_FORMAT_B8G8R8A8_SRGB;
	const auto* const ten = static_cast<const uint32_t*>(mapped);
	const auto        number = [&](size_t i, size_t k) { return large ? FromHalf(half[i * 4 + k]) : static_cast<float>(ten[i] >> (10 * k) & 1023u) / 1023; };
	for (size_t i = 0; chain.pq && i < out.light.size(); i++) {
		const Colour4 n = {FromPq(number(i, 0)), FromPq(number(i, 1)), FromPq(number(i, 2)), 1};
		// As light of BT.709, of which 1 is the brightest that a VR title has: so the eye sees the same as without HDR.
		out.light[i] = nits ? n : Colour4 {(1.660491f * n[0] - 0.587641f * n[1] - 0.072850f * n[2]) / 265, (-0.124550f * n[0] + 1.132900f * n[1] - 0.008349f * n[2]) / 265,
		                                   (-0.018151f * n[0] - 0.100579f * n[1] + 1.118730f * n[2]) / 265, 1};
	}
	for (size_t i = 0; !chain.pq && i < out.light.size(); i++) {
		for (size_t k = 0; k < 4; k++) {
			const size_t from = i * 4 + (blue_first && k < 3 ? 2 - k : k);
			out.light[i][k]   = large ? FromHalf(half[from]) : k == 3 ? static_cast<float>(small[from]) / 255 : light[small[from]];
		}
	}
	vkDestroyCommandPool(device, pool, nullptr);
	vkDestroyBuffer(device, buffer, nullptr);
	vkFreeMemory(device, memory, nullptr);
	return out;
}

// ---- OpenXR's calls

namespace {

template <typename T>
XrResult FillList(const std::vector<T>& all, uint32_t room, uint32_t* count, T* out) {
	*count = static_cast<uint32_t>(all.size());
	if (room == 0) {
		return XR_SUCCESS;
	}
	if (room < all.size()) {
		return XR_ERROR_SIZE_INSUFFICIENT;
	}
	std::copy(all.begin(), all.end(), out);
	return XR_SUCCESS;
}

std::vector<const char*> Offered() {
	std::vector<const char*> all = {XR_KHR_VULKAN_ENABLE_EXTENSION_NAME, "XR_EXT_of_no_use"};
	for (const auto& kind: OpenXrKinds()) {
		if (kind.extension != nullptr && std::ranges::find(g->wish.has_not, kind.extension) == g->wish.has_not.end() &&
		    std::ranges::none_of(all, [&](const char* name) { return std::strcmp(name, kind.extension) == 0; })) {
			all.push_back(kind.extension);
		}
	}
	if (g->wish.follows_eyes) {
		all.push_back(XR_EXT_EYE_GAZE_INTERACTION_EXTENSION_NAME);
	}
	if (g->wish.knows_worn) {
		all.push_back(XR_EXT_USER_PRESENCE_EXTENSION_NAME);
	}
	if (!g->wish.rates.empty()) {
		all.push_back(XR_FB_DISPLAY_REFRESH_RATE_EXTENSION_NAME);
	}
	if (g->wish.names_colours) {
		all.push_back(XR_FB_COLOR_SPACE_EXTENSION_NAME);
	}
	if (!g->wish.spaces.empty()) {
		all.push_back(XR_SONY_SWAPCHAIN_COLOR_SPACE_EXTENSION_NAME);
		all.push_back(XR_SONY_HDR_METADATA_EXTENSION_NAME);
	}
	if (g->wish.has_levels) {
		all.push_back(XR_EXT_PERFORMANCE_SETTINGS_EXTENSION_NAME);
	}
	if (g->wish.models == MadeUpHeadset::Wish::Models::Moving) {
		all.insert(all.end(), {XR_EXT_UUID_EXTENSION_NAME, XR_EXT_RENDER_MODEL_EXTENSION_NAME, XR_EXT_INTERACTION_RENDER_MODEL_EXTENSION_NAME});
	} else if (g->wish.models == MadeUpHeadset::Wish::Models::Whole) {
		all.push_back(XR_FB_RENDER_MODEL_EXTENSION_NAME);
	}
	return all;
}

XRAPI_ATTR XrResult XRAPI_CALL EnumerateInstanceExtensionProperties(const char*, uint32_t room, uint32_t* count, XrExtensionProperties* out) {
	if (!g->wish.runtime) {
		return XR_ERROR_RUNTIME_UNAVAILABLE;
	}
	std::vector<XrExtensionProperties> all;
	for (const char* name: Offered()) {
		std::strcpy(all.emplace_back(XrExtensionProperties {XR_TYPE_EXTENSION_PROPERTIES}).extensionName, name);
	}
	return FillList(all, room, count, out);
}

XRAPI_ATTR XrResult XRAPI_CALL CreateInstance(const XrInstanceCreateInfo* info, XrInstance* out) {
	if (!g->wish.runtime) {
		return XR_ERROR_RUNTIME_UNAVAILABLE;
	}
	RULE(!g->instance, "a second instance");
	const auto offered = Offered();
	g->extensions.clear();
	for (uint32_t i = 0; i < info->enabledExtensionCount; i++) {
		if (std::ranges::none_of(offered, [&](const char* o) { return std::strcmp(o, info->enabledExtensionNames[i]) == 0; })) {
			RULE(false, "an extension that is not there");
			return XR_ERROR_EXTENSION_NOT_PRESENT;
		}
		g->extensions.emplace_back(info->enabledExtensionNames[i]);
	}
	const auto wants = [](const char* name) { return std::ranges::find(g->extensions, name) != g->extensions.end(); };
	RULE(!wants(XR_EXT_INTERACTION_RENDER_MODEL_EXTENSION_NAME) || wants(XR_EXT_RENDER_MODEL_EXTENSION_NAME), "an extension without the one that it needs");
	RULE(!wants(XR_EXT_RENDER_MODEL_EXTENSION_NAME) || wants(XR_EXT_UUID_EXTENSION_NAME), "an extension without the one that it needs");
	if (!g->wish.starts_with_models && (wants(XR_EXT_RENDER_MODEL_EXTENSION_NAME) || wants(XR_FB_RENDER_MODEL_EXTENSION_NAME))) {
		return XR_ERROR_INITIALIZATION_FAILED;
	}
	RULE(info->applicationInfo.applicationName[0] != '\0', "no name");
	g->instance = true;
	g->lost     = false;
	g->bindings.clear();
	g->events.clear();
	g->state = XR_SESSION_STATE_UNKNOWN;
	*out     = reinterpret_cast<XrInstance>(&g->instance);
	return XR_SUCCESS;
}

XRAPI_ATTR XrResult XRAPI_CALL DestroySession(XrSession) {
	RULE(g->session, "no session to be ended");
	for (auto& chain: g->chains) {
		RULE(g->gone.contains(&chain), "a swapchain outlives its session");
		g->Forget(chain);
	}
	for (const auto& space: g->spaces) {
		g->gone.insert(&space);
	}
	for (const auto& model: g->models_in_use) {
		RULE(model.ended, "a model outlives its session");
	}
	for (auto& model: g->models_in_use) {
		model.ended = true;
	}
	g->paths_asked = false;
	g->shown.clear();
	g->session = g->running = g->attached = g->waited = g->begun = false;
	g->state                                                     = XR_SESSION_STATE_UNKNOWN;
	return XR_SUCCESS;
}

XRAPI_ATTR XrResult XRAPI_CALL DestroyInstance(XrInstance) {
	RULE(g->instance, "no instance to be ended");
	RULE(!g->session, "a session outlives its instance");
	g->instance = false;
	for (const auto& action: g->actions) {
		g->gone.insert(&action);
	}
	return XR_SUCCESS;
}

XRAPI_ATTR XrResult XRAPI_CALL ResultToString(XrInstance, XrResult result, char* text) {
	std::snprintf(text, XR_MAX_RESULT_STRING_SIZE, "XR_RESULT_%d", static_cast<int>(result));
	return XR_SUCCESS;
}

XRAPI_ATTR XrResult XRAPI_CALL GetInstanceProperties(XrInstance, XrInstanceProperties* out) {
	RULE(out->type == XR_TYPE_INSTANCE_PROPERTIES, "type of XrInstanceProperties");
	std::strcpy(out->runtimeName, g->wish.software.c_str());
	out->runtimeVersion = XR_MAKE_VERSION(1, 2, 3);
	return XR_SUCCESS;
}

XRAPI_ATTR XrResult XRAPI_CALL GetSystem(XrInstance, const XrSystemGetInfo* info, XrSystemId* out) {
	RULE(info->type == XR_TYPE_SYSTEM_GET_INFO && info->formFactor == XR_FORM_FACTOR_HEAD_MOUNTED_DISPLAY, "XrSystemGetInfo");
	*out = 7;
	return g->wish.plugged ? XR_SUCCESS : XR_ERROR_FORM_FACTOR_UNAVAILABLE;
}

XRAPI_ATTR XrResult XRAPI_CALL GetSystemProperties(XrInstance, XrSystemId, XrSystemProperties* out) {
	RULE(out->type == XR_TYPE_SYSTEM_PROPERTIES, "type of XrSystemProperties");
	std::strcpy(out->systemName, g->wish.called.c_str());
	out->graphicsProperties = {8192, 8192, 16};
	for (auto* next = static_cast<XrBaseOutStructure*>(out->next); next != nullptr; next = next->next) {
		if (next->type == XR_TYPE_SYSTEM_EYE_GAZE_INTERACTION_PROPERTIES_EXT) {
			reinterpret_cast<XrSystemEyeGazeInteractionPropertiesEXT*>(next)->supportsEyeGazeInteraction = XR_TRUE;
		} else if (next->type == XR_TYPE_SYSTEM_USER_PRESENCE_PROPERTIES_EXT) {
			reinterpret_cast<XrSystemUserPresencePropertiesEXT*>(next)->supportsUserPresence = XR_TRUE;
		} else if (next->type == XR_TYPE_SYSTEM_COLOR_SPACE_PROPERTIES_FB) {
			reinterpret_cast<XrSystemColorSpacePropertiesFB*>(next)->colorSpace = XR_COLOR_SPACE_QUEST_FB;
		} else if (next->type == XR_TYPE_SYSTEM_RENDER_MODEL_PROPERTIES_FB) {
			reinterpret_cast<XrSystemRenderModelPropertiesFB*>(next)->supportsRenderModelLoading = g->wish.gives_models ? XR_TRUE : XR_FALSE;
		} else {
			RULE(false, "an unknown part of XrSystemProperties");
		}
	}
	return XR_SUCCESS;
}

XRAPI_ATTR XrResult XRAPI_CALL EnumerateViewConfigurationViews(XrInstance, XrSystemId, XrViewConfigurationType, uint32_t room, uint32_t* count, XrViewConfigurationView* out) {
	*count = 2;
	for (uint32_t i = 0; i < std::min(room, 2u); i++) {
		RULE(out[i].type == XR_TYPE_VIEW_CONFIGURATION_VIEW, "type of XrViewConfigurationView");
		out[i].recommendedImageRectWidth  = g->wish.eye_width;
		out[i].recommendedImageRectHeight = g->wish.eye_height;
		out[i].maxImageRectWidth = out[i].maxImageRectHeight = 8192;
		out[i].recommendedSwapchainSampleCount = out[i].maxSwapchainSampleCount = 1;
	}
	return XR_SUCCESS;
}

XRAPI_ATTR XrResult XRAPI_CALL EnumerateEnvironmentBlendModes(XrInstance, XrSystemId, XrViewConfigurationType, uint32_t room, uint32_t* count, XrEnvironmentBlendMode* out) {
	return FillList({XR_ENVIRONMENT_BLEND_MODE_ALPHA_BLEND, XR_ENVIRONMENT_BLEND_MODE_OPAQUE}, room, count, out);
}

// ---- Vulkan

XRAPI_ATTR XrResult XRAPI_CALL GetVulkanInstanceExtensionsKHR(XrInstance, XrSystemId, uint32_t room, uint32_t* count, char* out) {
	const std::string names = "VK_KHR_external_memory_capabilities VK_KHR_get_physical_device_properties2";
	return FillList(std::vector<char>(names.c_str(), names.c_str() + names.size() + 1), room, count, out);
}

XRAPI_ATTR XrResult XRAPI_CALL GetVulkanDeviceExtensionsKHR(XrInstance, XrSystemId, uint32_t room, uint32_t* count, char* out) {
	const std::string names = "VK_KHR_external_memory VK_KHR_get_memory_requirements2";
	return FillList(std::vector<char>(names.c_str(), names.c_str() + names.size() + 1), room, count, out);
}

bool g_asked = false; // for the requirements

XRAPI_ATTR XrResult XRAPI_CALL GetVulkanGraphicsRequirementsKHR(XrInstance, XrSystemId, XrGraphicsRequirementsVulkanKHR* out) {
	g_asked                     = true;
	out->minApiVersionSupported = XR_MAKE_VERSION(1, 0, 0);
	out->maxApiVersionSupported = XR_MAKE_VERSION(1, 3, 0);
	return XR_SUCCESS;
}

// Vulkan's functions are the whole program's, and the app loads them anew before it asks for the card.
PFN_vkCreateGraphicsPipelines           g_pipelines = nullptr;
PFN_vkGetPhysicalDeviceFormatProperties g_formats   = nullptr;
VKAPI_ATTR VkResult VKAPI_CALL PipelinesNotFine(VkDevice device, VkPipelineCache cache, uint32_t count, const VkGraphicsPipelineCreateInfo* infos, const VkAllocationCallbacks* by, VkPipeline* out) {
	for (uint32_t i = 0; i < count; i++) {
		const auto* const onto = static_cast<const VkPipelineRenderingCreateInfo*>(infos[i].pNext);
		if (onto != nullptr && onto->sType == VK_STRUCTURE_TYPE_PIPELINE_RENDERING_CREATE_INFO && onto->colorAttachmentCount == 1 &&
		    (onto->pColorAttachmentFormats[0] == VK_FORMAT_A2B10G10R10_UNORM_PACK32 || onto->pColorAttachmentFormats[0] == VK_FORMAT_R16G16B16A16_SFLOAT)) {
			std::fill_n(out, count, static_cast<VkPipeline>(VK_NULL_HANDLE));
			return VK_ERROR_UNKNOWN;
		}
	}
	return g_pipelines(device, cache, count, infos, by, out);
}
VKAPI_ATTR void VKAPI_CALL FormatsNotFine(VkPhysicalDevice card, VkFormat format, VkFormatProperties* out) {
	g_formats(card, format, out);
	if (format == VK_FORMAT_R16_UNORM) {
		*out = {};
	}
}

XRAPI_ATTR XrResult XRAPI_CALL GetVulkanGraphicsDeviceKHR(XrInstance, XrSystemId, VkInstance instance, VkPhysicalDevice* out) {
	uint32_t count = 0;
	vkEnumeratePhysicalDevices(instance, &count, nullptr);
	std::vector<VkPhysicalDevice> cards(count);
	vkEnumeratePhysicalDevices(instance, &count, cards.data());
	int best = -1;
	for (auto* const card: cards) {
		VkPhysicalDeviceProperties p;
		vkGetPhysicalDeviceProperties(card, &p);
		const int rank = p.apiVersion < VK_API_VERSION_1_3 ? -1 : p.deviceType == VK_PHYSICAL_DEVICE_TYPE_DISCRETE_GPU ? 2 : p.deviceType == VK_PHYSICAL_DEVICE_TYPE_CPU ? 0 : 1;
		if (rank > best) {
			best = rank;
			*out = card;
		}
	}
	if (g->wish.draws_no_fine && vkCreateGraphicsPipelines != PipelinesNotFine) {
		g_pipelines = std::exchange(vkCreateGraphicsPipelines, PipelinesNotFine);
	}
	if (g->wish.no_fine_planes && vkGetPhysicalDeviceFormatProperties != FormatsNotFine) {
		g_formats = std::exchange(vkGetPhysicalDeviceFormatProperties, FormatsNotFine);
	}
	return best >= 0 ? XR_SUCCESS : XR_ERROR_RUNTIME_FAILURE;
}

XRAPI_ATTR XrResult XRAPI_CALL CreateSession(XrInstance, const XrSessionCreateInfo* info, XrSession* out) {
	const auto* graphics = static_cast<const XrGraphicsBindingVulkanKHR*>(info->next);
	RULE(graphics != nullptr && graphics->type == XR_TYPE_GRAPHICS_BINDING_VULKAN_KHR && g_asked && !g->session, "xrCreateSession");
	g->card    = graphics->physicalDevice;
	g->device  = graphics->device;
	g->family  = graphics->queueFamilyIndex;
	g->session = true;
	g->local   = Upright(Heading(g->head.orientation), g->head.position);
	g->Become({XR_SESSION_STATE_IDLE});
	if (g->wish.worn || !g->wish.stops) {
		g->Become({XR_SESSION_STATE_READY});
	}
	g->Worn(g->wish.worn);
	*out = reinterpret_cast<XrSession>(&g->session);
	return XR_SUCCESS;
}

// ---- Places

XRAPI_ATTR XrResult XRAPI_CALL CreateReferenceSpace(XrSession, const XrReferenceSpaceCreateInfo* info, XrSpace* out) {
	Space space;
	switch (info->referenceSpaceType) {
		case XR_REFERENCE_SPACE_TYPE_VIEW: space.kind = Space::Kind::Head; break;
		case XR_REFERENCE_SPACE_TYPE_LOCAL: space.kind = Space::Kind::Local; break;
		case XR_REFERENCE_SPACE_TYPE_STAGE: space.kind = Space::Kind::Room; break;
		default: return XR_ERROR_REFERENCE_SPACE_UNSUPPORTED;
	}
	if (space.kind == Space::Kind::Room && !g->wish.knows_room) {
		return XR_ERROR_REFERENCE_SPACE_UNSUPPORTED;
	}
	space.offset = FromXr(info->poseInReferenceSpace);
	RULE(IsRight(space.offset), "a pose that is none");
	*out = reinterpret_cast<XrSpace>(&g->spaces.emplace_back(space));
	return XR_SUCCESS;
}

XRAPI_ATTR XrResult XRAPI_CALL CreateActionSpace(XrSession, const XrActionSpaceCreateInfo* info, XrSpace* out) {
	const Action* action = g->Of(g->actions, info->action, "action");
	RULE(action != nullptr && action->type == XR_ACTION_TYPE_POSE_INPUT, "a space of an action that is no pose");
	Space space;
	space.kind   = action != nullptr && action->hands ? Space::Kind::Hand : Space::Kind::Gaze;
	space.offset = FromXr(info->poseInActionSpace);
	if (space.kind == Space::Kind::Hand) {
		RULE(info->subactionPath != XR_NULL_PATH, "a hand's space without a hand");
		space.hand = g->paths[info->subactionPath] == "/user/hand/left" ? 0 : 1;
		space.action = info->action;
	}
	*out = reinterpret_cast<XrSpace>(&g->spaces.emplace_back(space));
	return XR_SUCCESS;
}

XRAPI_ATTR XrResult XRAPI_CALL DestroySpace(XrSpace space) {
	g->gone.insert(g->Of(g->spaces, space, "space"));
	return XR_SUCCESS;
}

XRAPI_ATTR XrResult XRAPI_CALL LocateSpace(XrSpace what, XrSpace base, XrTime time, XrSpaceLocation* out) {
	if (g->lost) {
		return XR_ERROR_SESSION_LOST;
	}
	const Space* a = g->Of(g->spaces, what, "space");
	const Space* b = g->Of(g->spaces, base, "space");
	auto* const  speeds = static_cast<XrSpaceVelocity*>(out->next);
	RULE(speeds == nullptr || (speeds->type == XR_TYPE_SPACE_VELOCITY && speeds->next == nullptr), "an unknown part of XrSpaceLocation");
	if (speeds != nullptr && !g->wish.knows_speeds) {
		return XR_ERROR_VALIDATION_FAILURE;
	}
	for (size_t i = 0; i < g->moves.size(); i++) {
		if (g->moves[i]) {
			g->moved[i] = g->moves[i](static_cast<double>(time) / 1e9);
			i == MadeUpHeadset::HEAD ? static_cast<void>(g->head = g->moved[i].pose) : static_cast<void>(g->hands[i] = g->moved[i].pose);
		}
	}
	RULE(time > 0 && out->type == XR_TYPE_SPACE_LOCATION, "xrLocateSpace");
	out->locationFlags = 0;
	if (a == nullptr || b == nullptr) {
		return XR_ERROR_HANDLE_INVALID;
	}
	auto       in_room = g->InRoom(*a);
	const auto from    = g->InRoom(*b);
	const bool ours    = (a->kind != Space::Kind::Hand && a->kind != Space::Kind::Gaze) || g->state == XR_SESSION_STATE_FOCUSED;
	const bool bound   = a->kind != Space::Kind::Hand || !g->BoundTo(a->action, a->hand).empty();
	const bool found   = g->wish.finds_room || (a->kind == Space::Kind::Room) == (b->kind == Space::Kind::Room);
	if (in_room && a->kind == Space::Kind::Hand && g->BoundTo(a->action, a->hand).ends_with("aim/pose")) {
		in_room = Joined(*in_room, g->wish.aim);
	}
	if (in_room && from && ours && bound && found) {
		out->locationFlags = XR_SPACE_LOCATION_ORIENTATION_VALID_BIT | XR_SPACE_LOCATION_POSITION_VALID_BIT | XR_SPACE_LOCATION_ORIENTATION_TRACKED_BIT |
		                     XR_SPACE_LOCATION_POSITION_TRACKED_BIT;
		out->pose = ToXr(Joined(Inverse(*from), *in_room));
		if (a->kind == Space::Kind::Hand || a->kind == Space::Kind::Model) {
			out->locationFlags = g->flags[a->hand].value_or(out->locationFlags);
		}
	}
	if (speeds != nullptr) {
		const size_t i        = a->kind == Space::Kind::Head ? MadeUpHeadset::HEAD : a->hand;
		const bool   moves    = (a->kind == Space::Kind::Head || a->kind == Space::Kind::Hand) && g->moves[i] && out->locationFlags != 0;
		speeds->velocityFlags = moves ? g->moved[i].gives : 0;
		if (moves) {
			const auto    back    = g->moved[i].as_is ? Pose {}.orientation : Inverse(*from).orientation;
			const Vector3 speed   = Turned(back, g->moved[i].speed);
			const Vector3 turning = Turned(back, g->moved[i].turning);
			speeds->linearVelocity  = {speed[0], speed[1], speed[2]};
			speeds->angularVelocity = {turning[0], turning[1], turning[2]};
		}
	}
	return XR_SUCCESS;
}

XRAPI_ATTR XrResult XRAPI_CALL GetReferenceSpaceBoundsRect(XrSession, XrReferenceSpaceType type, XrExtent2Df* out) {
	RULE(g->session && type == XR_REFERENCE_SPACE_TYPE_STAGE, "xrGetReferenceSpaceBoundsRect");
	g->room_asked++;
	*out = {};
	if (!g->wish.knows_room) {
		return XR_ERROR_REFERENCE_SPACE_UNSUPPORTED;
	}
	*out = g->room;
	return g->room.width > 0 ? XR_SUCCESS : XR_SPACE_BOUNDS_UNAVAILABLE;
}

XRAPI_ATTR XrResult XRAPI_CALL LocateViews(XrSession, const XrViewLocateInfo* info, XrViewState* state, uint32_t room, uint32_t* count, XrView* out) {
	const Space* base = g->Of(g->spaces, info->space, "space");
	RULE(info->displayTime > 0 && state->type == XR_TYPE_VIEW_STATE && room == 2, "xrLocateViews");
	*count                = 2;
	state->viewStateFlags = XR_VIEW_STATE_ORIENTATION_VALID_BIT | XR_VIEW_STATE_POSITION_VALID_BIT;
	for (size_t i = 0; i < 2 && base != nullptr; i++) {
		out[i].pose = ToXr(Joined(Inverse(*g->InRoom(*base)), g->EyeInRoom(i)));
		out[i].fov  = g->Fov(i);
	}
	return g->lost ? XR_ERROR_SESSION_LOST : XR_SUCCESS;
}

// ---- Controllers

XRAPI_ATTR XrResult XRAPI_CALL StringToPath(XrInstance, const char* text, XrPath* out) {
	const std::scoped_lock lock(g->models_lock);
	auto                   at = std::ranges::find(g->paths, std::string(text));
	if (at == g->paths.end()) {
		g->paths.emplace_back(text);
		at = g->paths.end() - 1;
	}
	*out = static_cast<XrPath>(at - g->paths.begin());
	return XR_SUCCESS;
}

XRAPI_ATTR XrResult XRAPI_CALL PathToString(XrInstance, XrPath path, uint32_t room, uint32_t* count, char* out) {
	const auto& text = g->paths.at(path);
	return FillList(std::vector<char>(text.c_str(), text.c_str() + text.size() + 1), room, count, out);
}

XRAPI_ATTR XrResult XRAPI_CALL CreateActionSet(XrInstance, const XrActionSetCreateInfo* info, XrActionSet* out) {
	RULE(info->actionSetName[0] != '\0' && info->localizedActionSetName[0] != '\0', "an action set without a name");
	*out = reinterpret_cast<XrActionSet>(&g->attached);
	return XR_SUCCESS;
}

XRAPI_ATTR XrResult XRAPI_CALL CreateAction(XrActionSet, const XrActionCreateInfo* info, XrAction* out) {
	const std::string name = info->actionName;
	RULE(!name.empty() && std::ranges::all_of(name, [](char c) { return (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '_' || c == '-' || c == '.'; }), "an action's name");
	RULE(std::ranges::none_of(g->actions, [&](const Action& a) { return !g->gone.contains(&a) && a.name == name; }), "two actions of one name");
	RULE(!g->attached, "an action after its set was attached");
	*out = reinterpret_cast<XrAction>(&g->actions.emplace_back(Action {name, info->actionType, info->countSubactionPaths == 2}));
	return XR_SUCCESS;
}

XRAPI_ATTR XrResult XRAPI_CALL SuggestInteractionProfileBindings(XrInstance, const XrInteractionProfileSuggestedBinding* info) {
	const auto& profile = g->paths.at(info->interactionProfile);
	RULE(!g->attached && info->countSuggestedBindings != 0, "xrSuggestInteractionProfileBindings");
	const std::vector<XrActionSuggestedBinding> all(info->suggestedBindings, info->suggestedBindings + info->countSuggestedBindings);
	if (profile == "/interaction_profiles/ext/eye_gaze_interaction") {
		return g->paths.at(all[0].binding) == "/user/eyes_ext/input/gaze_ext/pose" ? XR_SUCCESS : XR_ERROR_PATH_UNSUPPORTED;
	}
	const auto* const known = KindOf(profile);
	if (known == nullptr || std::ranges::find(g->wish.knows_no_kind, profile) != g->wish.knows_no_kind.end()) {
		return XR_ERROR_PATH_UNSUPPORTED;
	}
	RULE(known->extension == nullptr || std::ranges::find(g->extensions, known->extension) != g->extensions.end(), "controllers without their extension");
	const std::array<std::set<std::string>, 2> places = {known->Of(0), known->Of(1)};
	for (const auto& b: all) {
		const auto&  path = g->paths.at(b.binding);
		const size_t hand = path.starts_with(SIDES[0]) ? 0 : 1;
		const auto   place = path.starts_with(SIDES[hand]) ? path.substr(std::strlen(SIDES[hand])) : "";
		g->Of(g->actions, b.action, "action");
		RULE(places[hand].contains(place), "a place that these controllers do not have: " + path);
		if (std::ranges::any_of(g->wish.knows_not, [&](const std::string& end) { return place.ends_with(end); })) {
			return XR_ERROR_PATH_UNSUPPORTED;
		}
	}
	g->bindings[profile] = all;
	return XR_SUCCESS;
}

XRAPI_ATTR XrResult XRAPI_CALL AttachSessionActionSets(XrSession, const XrSessionActionSetsAttachInfo*) {
	RULE(!g->attached, "action sets attached twice");
	g->attached = true;
	return XR_SUCCESS;
}

XRAPI_ATTR XrResult XRAPI_CALL GetCurrentInteractionProfile(XrSession, XrPath hand, XrInteractionProfileState* out) {
	const size_t i          = g->paths.at(hand) == "/user/hand/left" ? 0 : 1;
	out->interactionProfile = XR_NULL_PATH;
	return g->hands[i] ? StringToPath(XR_NULL_HANDLE, g->In(i).c_str(), &out->interactionProfile) : XR_SUCCESS;
}

XRAPI_ATTR XrResult XRAPI_CALL SyncActions(XrSession, const XrActionsSyncInfo* info) {
	RULE(g->attached && info->countActiveActionSets == 1, "xrSyncActions");
	if (g->state != XR_SESSION_STATE_FOCUSED) {
		g->synced.clear();
		return XR_SESSION_NOT_FOCUSED;
	}
	g->synced = g->inputs;
	return XR_SUCCESS;
}

// Whether something is there for the action now, and its number.
bool Look(const XrActionStateGetInfo* info, XrActionType type, const char* part, float& value) {
	const Action* action = g->Of(g->actions, info->action, "action");
	const size_t  hand   = g->paths.at(info->subactionPath) == "/user/hand/left" ? 0 : 1;
	RULE(action != nullptr && action->type == type && info->type == XR_TYPE_ACTION_STATE_GET_INFO, "an action's state");
	const auto place = g->BoundTo(info->action, hand);
	const auto at    = g->synced.find(place + part);
	value            = at != g->synced.end() ? at->second : 0;
	return !place.empty() && g->hands[hand].has_value() && g->state == XR_SESSION_STATE_FOCUSED;
}

XRAPI_ATTR XrResult XRAPI_CALL GetActionStateBoolean(XrSession, const XrActionStateGetInfo* info, XrActionStateBoolean* out) {
	float value       = 0;
	out->isActive     = Look(info, XR_ACTION_TYPE_BOOLEAN_INPUT, "", value) ? XR_TRUE : XR_FALSE;
	out->currentState = value >= 0.5f && out->isActive == XR_TRUE ? XR_TRUE : XR_FALSE;
	return XR_SUCCESS;
}

XRAPI_ATTR XrResult XRAPI_CALL GetActionStateFloat(XrSession, const XrActionStateGetInfo* info, XrActionStateFloat* out) {
	out->isActive = Look(info, XR_ACTION_TYPE_FLOAT_INPUT, "", out->currentState) ? XR_TRUE : XR_FALSE;
	return XR_SUCCESS;
}

XRAPI_ATTR XrResult XRAPI_CALL GetActionStateVector2f(XrSession, const XrActionStateGetInfo* info, XrActionStateVector2f* out) {
	Look(info, XR_ACTION_TYPE_VECTOR2F_INPUT, "/x", out->currentState.x);
	out->isActive = Look(info, XR_ACTION_TYPE_VECTOR2F_INPUT, "/y", out->currentState.y) ? XR_TRUE : XR_FALSE;
	return XR_SUCCESS;
}

XRAPI_ATTR XrResult XRAPI_CALL GetActionStatePose(XrSession, const XrActionStateGetInfo* info, XrActionStatePose* out) {
	float ignored = 0;
	out->isActive = Look(info, XR_ACTION_TYPE_POSE_INPUT, "", ignored) ? XR_TRUE : XR_FALSE;
	return XR_SUCCESS;
}

size_t HandOf(const XrHapticActionInfo* info) {
	const Action* action = g->Of(g->actions, info->action, "action");
	RULE(action != nullptr && action->type == XR_ACTION_TYPE_VIBRATION_OUTPUT && info->type == XR_TYPE_HAPTIC_ACTION_INFO, "what shakes");
	return g->paths.at(info->subactionPath) == "/user/hand/left" ? 0 : 1;
}

XRAPI_ATTR XrResult XRAPI_CALL ApplyHapticFeedback(XrSession, const XrHapticActionInfo* info, const XrHapticBaseHeader* what) {
	const auto& shake = reinterpret_cast<const XrHapticVibration&>(*what);
	RULE(shake.type == XR_TYPE_HAPTIC_VIBRATION && shake.amplitude >= 0 && shake.amplitude <= 1 && shake.duration > 0, "a shake that cannot be");
	g->shakes.push_back({HandOf(info), shake.amplitude, static_cast<float>(shake.duration) / 1e6f, shake.frequency});
	return XR_SUCCESS;
}

XRAPI_ATTR XrResult XRAPI_CALL StopHapticFeedback(XrSession, const XrHapticActionInfo* info) {
	g->shakes.push_back({HandOf(info), 0, 0});
	return XR_SUCCESS;
}

// ---- Images

VkFormat SpacesFormat() {
	return g->wish.spaces_of_half ? VK_FORMAT_R16G16B16A16_SFLOAT : VK_FORMAT_A2B10G10R10_UNORM_PACK32;
}

XRAPI_ATTR XrResult XRAPI_CALL EnumerateSwapchainFormats(XrSession, uint32_t room, uint32_t* count, int64_t* out) {
	std::vector<int64_t> all = {VK_FORMAT_R8G8B8A8_UNORM, g->wish.format, VK_FORMAT_D32_SFLOAT};
	if (!g->wish.spaces.empty() && !g->wish.spaces_of_half) {
		all.push_back(VK_FORMAT_A2B10G10R10_UNORM_PACK32);
	}
	if (g->wish.takes_half || g->wish.spaces_of_half) {
		all.push_back(VK_FORMAT_R16G16B16A16_SFLOAT);
	}
	return FillList(all, room, count, out);
}

XRAPI_ATTR XrResult XRAPI_CALL EnumerateColorSpacesSONY(XrSession, const XrColorSpacesEnumerateInfoSONY* info, uint32_t room, uint32_t* count, XrColorSpaceSONY* out) {
	RULE(info->type == XR_TYPE_COLOR_SPACES_ENUMERATE_INFO_SONY, "a question about colour spaces of another type");
	std::vector<XrColorSpaceSONY> all;
	if (info->format == SpacesFormat()) {
		for (const int space: g->wish.spaces) {
			all.push_back(static_cast<XrColorSpaceSONY>(space));
		}
	} else if (info->format == g->wish.format) {
		all.push_back(XR_COLOR_SPACE_SRGB_NONLINEAR_SONY);
	}
	return FillList(all, room, count, out);
}

XRAPI_ATTR XrResult XRAPI_CALL SetHdrMetadataSONY(XrSwapchain handle, const XrHdrMetadataSONY* about) {
	Chain* const chain = g->Of(g->chains, handle, "swapchain");
	RULE(chain != nullptr && chain->pq && about->type == XR_TYPE_HDR_METADATA_SONY && about->maxLuminance >= 0 && about->maxLuminance <= 10000 && about->minLuminance >= 0, "HDR metadata that cannot be");
	chain->told = about->maxContentLightLevel;
	return XR_SUCCESS;
}

XRAPI_ATTR XrResult XRAPI_CALL SetColorSpaceFB(XrSession, const XrColorSpaceFB space) {
	g->colours = space;
	return XR_SUCCESS;
}

XRAPI_ATTR XrResult XRAPI_CALL CreateSwapchain(XrSession, const XrSwapchainCreateInfo* info, XrSwapchain* out) {
	const auto* const as    = static_cast<const XrSwapchainCreateInfoColorSpaceSONY*>(info->next);
	const bool        known = as != nullptr && as->type == XR_TYPE_SWAPCHAIN_CREATE_INFO_COLOR_SPACE_SONY && info->format == SpacesFormat() &&
	                   std::ranges::find(g->wish.spaces, static_cast<int>(as->colorSpace)) != g->wish.spaces.end() &&
	                   std::ranges::find(g->extensions, XR_SONY_SWAPCHAIN_COLOR_SPACE_EXTENSION_NAME) != g->extensions.end();
	RULE(as == nullptr || known, "a colour space that was not offered");
	if (known && g->wish.refuses_spaces) {
		return XR_ERROR_VALIDATION_FAILURE;
	}
	if (known && g->fail_spaces != 0) {
		g->fail_spaces--;
		return XR_ERROR_RUNTIME_FAILURE;
	}
	RULE((known || info->format == g->wish.format || (g->wish.takes_half && info->format == VK_FORMAT_R16G16B16A16_SFLOAT)) && info->sampleCount == 1 && info->faceCount == 1 && info->mipCount == 1 && info->arraySize >= 1 && info->width >= 1 && info->height >= 1 &&
	         info->width <= 8192 && info->height <= 8192,
	     "a swapchain that cannot be");
	if (info->width > g->wish.most_room) {
		return XR_ERROR_OUT_OF_MEMORY;
	}
	auto& chain  = g->chains.emplace_back();
	chain.width  = info->width;
	chain.height = info->height;
	chain.layers = info->arraySize;
	chain.format = static_cast<VkFormat>(info->format);
	chain.pq     = known && as->colorSpace == XR_COLOR_SPACE_BT2020_PQ_SONY;
	for (uint32_t i = 0; i < IMAGES; i++) {
		VkImageCreateInfo image {VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO};
		image.imageType   = VK_IMAGE_TYPE_2D;
		image.format      = chain.format;
		image.extent      = {info->width, info->height, 1};
		image.mipLevels   = 1;
		image.arrayLayers = info->arraySize;
		image.samples     = VK_SAMPLE_COUNT_1_BIT;
		image.usage       = VK_IMAGE_USAGE_TRANSFER_SRC_BIT;
		image.usage |= (info->usageFlags & XR_SWAPCHAIN_USAGE_COLOR_ATTACHMENT_BIT) != 0 ? VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT : 0;
		image.usage |= (info->usageFlags & XR_SWAPCHAIN_USAGE_SAMPLED_BIT) != 0 ? VK_IMAGE_USAGE_SAMPLED_BIT : 0;
		VkMemoryRequirements needs;
		if (vkCreateImage(g->device, &image, nullptr, &chain.images.emplace_back()) != VK_SUCCESS) {
			return XR_ERROR_OUT_OF_MEMORY;
		}
		vkGetImageMemoryRequirements(g->device, chain.images[i], &needs);
		const VkMemoryAllocateInfo allocate {VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO, nullptr, needs.size, MemoryFor(needs.memoryTypeBits, VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT)};
		vkAllocateMemory(g->device, &allocate, nullptr, &chain.memory.emplace_back());
		vkBindImageMemory(g->device, chain.images[i], chain.memory[i], 0);
	}
	*out = reinterpret_cast<XrSwapchain>(&chain);
	return XR_SUCCESS;
}

XRAPI_ATTR XrResult XRAPI_CALL DestroySwapchain(XrSwapchain handle) {
	if (Chain* chain = g->Of(g->chains, handle, "swapchain"); chain != nullptr) {
		g->Forget(*chain);
		std::erase_if(g->shown, [&](const Shown& s) { return (s.is_quad ? s.quad.subImage.swapchain : s.views[0].subImage.swapchain) == handle; });
	}
	return XR_SUCCESS;
}

XRAPI_ATTR XrResult XRAPI_CALL EnumerateSwapchainImages(XrSwapchain handle, uint32_t room, uint32_t* count, XrSwapchainImageBaseHeader* out) {
	const Chain* chain = g->Of(g->chains, handle, "swapchain");
	*count             = IMAGES;
	for (uint32_t i = 0; i < room; i++) {
		RULE(reinterpret_cast<XrSwapchainImageVulkanKHR*>(out)[i].type == XR_TYPE_SWAPCHAIN_IMAGE_VULKAN_KHR, "type of the images");
		reinterpret_cast<XrSwapchainImageVulkanKHR*>(out)[i].image = chain->images[i];
	}
	return XR_SUCCESS;
}

XRAPI_ATTR XrResult XRAPI_CALL AcquireSwapchainImage(XrSwapchain handle, const XrSwapchainImageAcquireInfo*, uint32_t* out) {
	if (g->lost) {
		return XR_ERROR_SESSION_LOST;
	}
	Chain* chain = g->Of(g->chains, handle, "swapchain");
	RULE(chain != nullptr && !chain->taken, "an image is taken twice");
	chain->taken = true;
	chain->ready = false;
	*out         = chain->next;
	return XR_SUCCESS;
}

XRAPI_ATTR XrResult XRAPI_CALL WaitSwapchainImage(XrSwapchain handle, const XrSwapchainImageWaitInfo* info) {
	Chain* chain = g->Of(g->chains, handle, "swapchain");
	RULE(chain != nullptr && chain->taken && !chain->ready && info->timeout > 0, "xrWaitSwapchainImage");
	if (g->hold != 0) {
		g->hold--;
		return XR_TIMEOUT_EXPIRED;
	}
	chain->ready = true;
	return XR_SUCCESS;
}

XRAPI_ATTR XrResult XRAPI_CALL ReleaseSwapchainImage(XrSwapchain handle, const XrSwapchainImageReleaseInfo*) {
	Chain* chain = g->Of(g->chains, handle, "swapchain");
	RULE(chain != nullptr && chain->taken && chain->ready, "an image is given that was not waited for");
	chain->taken = chain->ready = false;
	chain->given                = static_cast<int>(chain->next);
	chain->next                 = (chain->next + (g->same != 0 ? 0 : 1)) % IMAGES;
	g->same -= g->same != 0 ? 1 : 0;
	g->drawn++;
	return XR_SUCCESS;
}

// ---- Pictures

XRAPI_ATTR XrResult XRAPI_CALL PollEvent(XrInstance, XrEventDataBuffer* out) {
	RULE(out->type == XR_TYPE_EVENT_DATA_BUFFER, "type of XrEventDataBuffer");
	if (g->events.empty()) {
		return g->lost ? XR_ERROR_INSTANCE_LOST : XR_EVENT_UNAVAILABLE;
	}
	*out = g->events.front();
	g->events.pop_front();
	return XR_SUCCESS;
}

XRAPI_ATTR XrResult XRAPI_CALL BeginSession(XrSession, const XrSessionBeginInfo* info) {
	RULE(!g->running && info->primaryViewConfigurationType == XR_VIEW_CONFIGURATION_TYPE_PRIMARY_STEREO, "xrBeginSession");
	g->running = true;
	g->sessions++;
	g->next_us = NowUs();
	g->Become({XR_SESSION_STATE_SYNCHRONIZED});
	if (g->wish.worn && g->wish.menu_open) {
		g->Become({XR_SESSION_STATE_VISIBLE});
	} else if (g->wish.worn) {
		g->Become({XR_SESSION_STATE_VISIBLE, XR_SESSION_STATE_FOCUSED});
	}
	return XR_SUCCESS;
}

XRAPI_ATTR XrResult XRAPI_CALL EndSession(XrSession) {
	RULE(g->running && (g->state == XR_SESSION_STATE_STOPPING || g->state == XR_SESSION_STATE_EXITING), "xrEndSession");
	g->running = g->waited = g->begun = false;
	g->shown.clear();
	if (g->state == XR_SESSION_STATE_STOPPING) {
		g->Become({XR_SESSION_STATE_IDLE});
	}
	return XR_SUCCESS;
}

XRAPI_ATTR XrResult XRAPI_CALL WaitFrame(XrSession, const XrFrameWaitInfo*, XrFrameState* out) {
	if (g->lost) {
		return XR_ERROR_SESSION_LOST;
	}
	RULE(g->running && !g->waited && out->type == XR_TYPE_FRAME_STATE, "xrWaitFrame");
	if (g->wish.rate != 0) {
		const uint64_t now = NowUs();
		g->next_us += g->shows_us;
		g->next_us = g->next_us < now ? now : g->next_us;
		g->sleeper.Until(g->next_us);
	}
	g->waited                   = true;
	out->predictedDisplayTime   = static_cast<XrTime>(NowUs() + (2 + std::exchange(g->late, 0)) * g->period_us) * 1000;
	out->predictedDisplayPeriod = static_cast<XrDuration>(g->period_us) * 1000;
	out->shouldRender           = g->IsSeen() ? XR_TRUE : XR_FALSE;
	return XR_SUCCESS;
}

XRAPI_ATTR XrResult XRAPI_CALL BeginFrame(XrSession, const XrFrameBeginInfo*) {
	RULE(g->waited && !g->begun, "xrBeginFrame");
	g->waited = false;
	g->begun  = true;
	return g->lost ? XR_ERROR_SESSION_LOST : XR_SUCCESS;
}

bool IsImage(const XrSwapchainSubImage& part) {
	const Chain* chain = g->Of(g->chains, part.swapchain, "swapchain");
	if (chain == nullptr) {
		return false;
	}
	RULE(chain->given >= 0, "a layer whose image was never given");
	const auto& r = part.imageRect;
	RULE(r.offset.x >= 0 && r.offset.y >= 0 && r.extent.width > 0 && r.extent.height > 0 && static_cast<uint32_t>(r.offset.x + r.extent.width) <= chain->width &&
	         static_cast<uint32_t>(r.offset.y + r.extent.height) <= chain->height && part.imageArrayIndex < chain->layers,
	     "a part outside of its image");
	return chain->given >= 0;
}

XRAPI_ATTR XrResult XRAPI_CALL EndFrame(XrSession, const XrFrameEndInfo* info) {
	RULE(g->begun && info->type == XR_TYPE_FRAME_END_INFO && info->displayTime > 0, "xrEndFrame");
	RULE(info->environmentBlendMode == XR_ENVIRONMENT_BLEND_MODE_OPAQUE, "the room shines through");
	if (g->lost) {
		return XR_ERROR_SESSION_LOST;
	}
	if (g->refuse != 0 && info->layerCount != 0) {
		g->refuse--;
		return XR_ERROR_LAYER_INVALID;
	}
	g->begun = false;
	RULE(info->layerCount == 0 || g->IsSeen(), "layers for nobody");
	RULE(info->layerCount <= 16, "too many layers");
	g->shown.clear();
	for (uint32_t i = 0; i < info->layerCount; i++) {
		Shown one;
		if (info->layers[i]->type == XR_TYPE_COMPOSITION_LAYER_QUAD) {
			one.is_quad = true;
			one.quad    = reinterpret_cast<const XrCompositionLayerQuad&>(*info->layers[i]);
			RULE(one.quad.size.width > 0 && one.quad.size.height > 0 && IsRight(FromXr(one.quad.pose)), "a plane that cannot be");
			g->Of(g->spaces, one.quad.space, "space");
			if (!IsImage(one.quad.subImage)) {
				continue;
			}
		} else {
			RULE(info->layers[i]->type == XR_TYPE_COMPOSITION_LAYER_PROJECTION, "an unknown layer");
			one.around = reinterpret_cast<const XrCompositionLayerProjection&>(*info->layers[i]);
			RULE(one.around.viewCount == 2, "not two views");
			g->Of(g->spaces, one.around.space, "space");
			bool all = true;
			for (uint32_t v = 0; v < 2; v++) {
				one.views[v] = one.around.views[v];
				const auto& f = one.views[v].fov;
				RULE(one.views[v].type == XR_TYPE_COMPOSITION_LAYER_PROJECTION_VIEW && IsRight(FromXr(one.views[v].pose)) && f.angleRight > f.angleLeft && f.angleUp > f.angleDown, "a view that cannot be");
				all = IsImage(one.views[v].subImage) && all;
			}
			if (!all) {
				continue;
			}
		}
		g->shown.push_back(one);
	}
	g->pictures++;
	return XR_SUCCESS;
}

bool Enabled(const char* extension) {
	return std::ranges::find(g->extensions, extension) != g->extensions.end();
}

XRAPI_ATTR XrResult XRAPI_CALL EnumerateDisplayRefreshRatesFB(XrSession, uint32_t room, uint32_t* count, float* out) {
	RULE(g->session && Enabled(XR_FB_DISPLAY_REFRESH_RATE_EXTENSION_NAME), "xrEnumerateDisplayRefreshRatesFB");
	return FillList(g->wish.rates, room, count, out);
}

XRAPI_ATTR XrResult XRAPI_CALL GetDisplayRefreshRateFB(XrSession, float* out) {
	RULE(g->session && Enabled(XR_FB_DISPLAY_REFRESH_RATE_EXTENSION_NAME), "xrGetDisplayRefreshRateFB");
	*out = g->rate;
	return XR_SUCCESS;
}

XRAPI_ATTR XrResult XRAPI_CALL RequestDisplayRefreshRateFB(XrSession, float rate) {
	RULE(g->session && Enabled(XR_FB_DISPLAY_REFRESH_RATE_EXTENSION_NAME) && (rate == 0 || std::ranges::find(g->wish.rates, rate) != g->wish.rates.end()), "xrRequestDisplayRefreshRateFB");
	g->asked.push_back(rate);
	if (rate != 0) {
		g->rate = rate;
		g->wish.rate != 0 ? g->Runs(rate) : void();
	}
	return XR_SUCCESS;
}

XRAPI_ATTR XrResult XRAPI_CALL PerfSettingsSetPerformanceLevelEXT(XrSession, XrPerfSettingsDomainEXT domain, XrPerfSettingsLevelEXT level) {
	RULE(g->session && Enabled(XR_EXT_PERFORMANCE_SETTINGS_EXTENSION_NAME), "xrPerfSettingsSetPerformanceLevelEXT");
	g->level = domain == XR_PERF_SETTINGS_DOMAIN_GPU_EXT ? static_cast<int>(level) : g->level;
	return XR_SUCCESS;
}

// ---- What its controllers look like

using ModelsLock = std::scoped_lock<std::recursive_mutex>;

void SaysModels(const char* extension, const char* call) {
	g->model_calls++;
	RULE(g->session && Enabled(extension), call);
}

XRAPI_ATTR XrResult XRAPI_CALL EnumerateInteractionRenderModelIdsEXT(XrSession, const XrInteractionRenderModelIdsEnumerateInfoEXT* info, uint32_t room, uint32_t* count, XrRenderModelIdEXT* out) {
	const ModelsLock lock(g->models_lock);
	SaysModels(XR_EXT_INTERACTION_RENDER_MODEL_EXTENSION_NAME, "xrEnumerateInteractionRenderModelIdsEXT");
	RULE(info->type == XR_TYPE_INTERACTION_RENDER_MODEL_IDS_ENUMERATE_INFO_EXT, "xrEnumerateInteractionRenderModelIdsEXT");
	std::vector<XrRenderModelIdEXT> all;
	for (size_t i = 0; i < 2; i++) {
		if (g->hands[i] && !g->models[i].file.empty()) {
			all.push_back(g->models[i].id);
		}
	}
	return FillList(all, room, count, out);
}

XRAPI_ATTR XrResult XRAPI_CALL CreateRenderModelEXT(XrSession, const XrRenderModelCreateInfoEXT* info, XrRenderModelEXT* out) {
	const ModelsLock lock(g->models_lock);
	SaysModels(XR_EXT_RENDER_MODEL_EXTENSION_NAME, "xrCreateRenderModelEXT");
	RULE(info->type == XR_TYPE_RENDER_MODEL_CREATE_INFO_EXT, "xrCreateRenderModelEXT");
	for (size_t i = 0; i < 2; i++) {
		if (g->models[i].id == info->renderModelId) {
			*out = reinterpret_cast<XrRenderModelEXT>(&g->models_in_use.emplace_back(ModelInUse {info->renderModelId, i, false, {}}));
			return XR_SUCCESS;
		}
	}
	return XR_ERROR_RENDER_MODEL_ID_INVALID_EXT; // (it was there when the app asked, and the controller has gone since)
}

template <typename Handle>
ModelInUse* InUse(Handle handle, bool file) {
	auto* const of = reinterpret_cast<ModelInUse*>(handle);
	RULE(std::ranges::any_of(g->models_in_use, [&](const ModelInUse& m) { return &m == of && !m.ended && m.file == file; }), "no such model");
	return of;
}

XRAPI_ATTR XrResult XRAPI_CALL DestroyRenderModelEXT(XrRenderModelEXT model) {
	const ModelsLock lock(g->models_lock);
	InUse(model, false)->ended = true;
	return XR_SUCCESS;
}

XRAPI_ATTR XrResult XRAPI_CALL GetRenderModelPropertiesEXT(XrRenderModelEXT model, const XrRenderModelPropertiesGetInfoEXT* info, XrRenderModelPropertiesEXT* out) {
	const ModelsLock lock(g->models_lock);
	SaysModels(XR_EXT_RENDER_MODEL_EXTENSION_NAME, "xrGetRenderModelPropertiesEXT");
	RULE(info->type == XR_TYPE_RENDER_MODEL_PROPERTIES_GET_INFO_EXT && out->type == XR_TYPE_RENDER_MODEL_PROPERTIES_EXT, "xrGetRenderModelPropertiesEXT");
	const auto* of = InUse(model, false);
	out->cacheId   = {};
	std::memcpy(out->cacheId.data, &g->models[of->hand].key, sizeof(uint64_t));
	out->animatableNodeCount = static_cast<uint32_t>(MadeUpModel::MOVED.size());
	return XR_SUCCESS;
}

XRAPI_ATTR XrResult XRAPI_CALL CreateRenderModelSpaceEXT(XrSession, const XrRenderModelSpaceCreateInfoEXT* info, XrSpace* out) {
	const ModelsLock lock(g->models_lock);
	SaysModels(XR_EXT_RENDER_MODEL_EXTENSION_NAME, "xrCreateRenderModelSpaceEXT");
	RULE(info->type == XR_TYPE_RENDER_MODEL_SPACE_CREATE_INFO_EXT, "xrCreateRenderModelSpaceEXT");
	const auto* of = InUse(info->renderModel, false);
	*out           = reinterpret_cast<XrSpace>(&g->spaces.emplace_back(Space {.kind = Space::Kind::Model, .hand = of->hand, .model = of->id}));
	return XR_SUCCESS;
}

XRAPI_ATTR XrResult XRAPI_CALL CreateRenderModelAssetEXT(XrSession, const XrRenderModelAssetCreateInfoEXT* info, XrRenderModelAssetEXT* out) {
	const ModelsLock lock(g->models_lock);
	SaysModels(XR_EXT_RENDER_MODEL_EXTENSION_NAME, "xrCreateRenderModelAssetEXT");
	RULE(info->type == XR_TYPE_RENDER_MODEL_ASSET_CREATE_INFO_EXT, "xrCreateRenderModelAssetEXT");
	uint64_t key = 0;
	std::memcpy(&key, info->cacheId.data, sizeof(key));
	for (size_t i = 0; i < 2 && !g->models_late; i++) {
		if (g->models[i].key == key) {
			*out = reinterpret_cast<XrRenderModelAssetEXT>(&g->models_in_use.emplace_back(ModelInUse {g->models[i].id, i, true, g->models[i].file}));
			return XR_SUCCESS;
		}
	}
	return XR_ERROR_RENDER_MODEL_ASSET_UNAVAILABLE_EXT;
}

XRAPI_ATTR XrResult XRAPI_CALL DestroyRenderModelAssetEXT(XrRenderModelAssetEXT asset) {
	const ModelsLock lock(g->models_lock);
	InUse(asset, true)->ended = true;
	return XR_SUCCESS;
}

XRAPI_ATTR XrResult XRAPI_CALL GetRenderModelAssetDataEXT(XrRenderModelAssetEXT asset, const XrRenderModelAssetDataGetInfoEXT* info, XrRenderModelAssetDataEXT* out) {
	const ModelsLock lock(g->models_lock);
	SaysModels(XR_EXT_RENDER_MODEL_EXTENSION_NAME, "xrGetRenderModelAssetDataEXT");
	RULE(info->type == XR_TYPE_RENDER_MODEL_ASSET_DATA_GET_INFO_EXT && out->type == XR_TYPE_RENDER_MODEL_ASSET_DATA_EXT, "xrGetRenderModelAssetDataEXT");
	g->models_read += out->bufferCapacityInput != 0 ? 1 : 0;
	return FillList(InUse(asset, true)->bytes, out->bufferCapacityInput, &out->bufferCountOutput, out->buffer);
}

XRAPI_ATTR XrResult XRAPI_CALL GetRenderModelAssetPropertiesEXT(XrRenderModelAssetEXT asset, const XrRenderModelAssetPropertiesGetInfoEXT* info, XrRenderModelAssetPropertiesEXT* out) {
	const ModelsLock lock(g->models_lock);
	SaysModels(XR_EXT_RENDER_MODEL_EXTENSION_NAME, "xrGetRenderModelAssetPropertiesEXT");
	InUse(asset, true);
	RULE(info->type == XR_TYPE_RENDER_MODEL_ASSET_PROPERTIES_GET_INFO_EXT && out->type == XR_TYPE_RENDER_MODEL_ASSET_PROPERTIES_EXT && out->nodePropertyCount == MadeUpModel::MOVED.size(),
	     "xrGetRenderModelAssetPropertiesEXT");
	for (uint32_t i = 0; i < out->nodePropertyCount; i++) {
		std::snprintf(out->nodeProperties[i].uniqueName, sizeof(out->nodeProperties[i].uniqueName), "%s", MadeUpModel::MOVED[i].c_str());
	}
	return XR_SUCCESS;
}

XRAPI_ATTR XrResult XRAPI_CALL GetRenderModelStateEXT(XrRenderModelEXT model, const XrRenderModelStateGetInfoEXT* info, XrRenderModelStateEXT* out) {
	const ModelsLock lock(g->models_lock);
	SaysModels(XR_EXT_RENDER_MODEL_EXTENSION_NAME, "xrGetRenderModelStateEXT");
	RULE(info->type == XR_TYPE_RENDER_MODEL_STATE_GET_INFO_EXT && out->type == XR_TYPE_RENDER_MODEL_STATE_EXT && info->displayTime > 0 && out->nodeStateCount == MadeUpModel::MOVED.size(),
	     "xrGetRenderModelStateEXT");
	const auto* of = InUse(model, false);
	std::copy_n(g->models[of->hand].parts.begin(), std::min<size_t>(out->nodeStateCount, 2), out->nodeStates);
	return XR_SUCCESS;
}

XRAPI_ATTR XrResult XRAPI_CALL GetRenderModelPoseTopLevelUserPathEXT(XrRenderModelEXT model, const XrInteractionRenderModelTopLevelUserPathGetInfoEXT* info, XrPath* out) {
	const ModelsLock lock(g->models_lock);
	SaysModels(XR_EXT_INTERACTION_RENDER_MODEL_EXTENSION_NAME, "xrGetRenderModelPoseTopLevelUserPathEXT");
	const auto* of = InUse(model, false);
	*out           = XR_NULL_PATH;
	for (uint32_t i = 0; i < info->topLevelUserPathCount; i++) {
		*out = g->paths.at(info->topLevelUserPaths[i]) == (of->hand == 0 ? "/user/hand/left" : "/user/hand/right") ? info->topLevelUserPaths[i] : *out;
	}
	return XR_SUCCESS;
}

XRAPI_ATTR XrResult XRAPI_CALL EnumerateRenderModelPathsFB(XrSession, uint32_t room, uint32_t* count, XrRenderModelPathInfoFB* out) {
	const ModelsLock lock(g->models_lock);
	SaysModels(XR_FB_RENDER_MODEL_EXTENSION_NAME, "xrEnumerateRenderModelPathsFB");
	g->paths_asked = true;
	return FillList(std::vector<XrRenderModelPathInfoFB>(2, {XR_TYPE_RENDER_MODEL_PATH_INFO_FB}), room, count, out);
}

XRAPI_ATTR XrResult XRAPI_CALL GetRenderModelPropertiesFB(XrSession, XrPath path, XrRenderModelPropertiesFB* out) {
	const ModelsLock lock(g->models_lock);
	SaysModels(XR_FB_RENDER_MODEL_EXTENSION_NAME, "xrGetRenderModelPropertiesFB");
	const auto* can = static_cast<const XrRenderModelCapabilitiesRequestFB*>(out->next);
	RULE(g->paths_asked && out->type == XR_TYPE_RENDER_MODEL_PROPERTIES_FB && can != nullptr && can->type == XR_TYPE_RENDER_MODEL_CAPABILITIES_REQUEST_FB && can->flags != 0, "xrGetRenderModelPropertiesFB");
	const auto&  text = g->paths.at(path);
	const size_t hand = text == "/model_fb/controller/left" ? 0 : 1;
	RULE(hand == 0 || text == "/model_fb/controller/right", "a model of something else");
	const bool there = g->hands[hand] && !g->models_late && !g->models[hand].file.empty();
	out->modelKey    = there ? g->models[hand].key : XR_NULL_RENDER_MODEL_KEY_FB;
	return there ? XR_SUCCESS : XR_RENDER_MODEL_UNAVAILABLE_FB;
}

XRAPI_ATTR XrResult XRAPI_CALL LoadRenderModelFB(XrSession, const XrRenderModelLoadInfoFB* info, XrRenderModelBufferFB* out) {
	const ModelsLock lock(g->models_lock);
	SaysModels(XR_FB_RENDER_MODEL_EXTENSION_NAME, "xrLoadRenderModelFB");
	RULE(info->type == XR_TYPE_RENDER_MODEL_LOAD_INFO_FB && out->type == XR_TYPE_RENDER_MODEL_BUFFER_FB, "xrLoadRenderModelFB");
	for (const auto& model: g->models) {
		if (model.key == info->modelKey) {
			g->models_read += out->bufferCapacityInput != 0 ? 1 : 0;
			return FillList(model.file, out->bufferCapacityInput, &out->bufferCountOutput, out->buffer);
		}
	}
	return XR_ERROR_RENDER_MODEL_KEY_INVALID_FB;
}

XRAPI_ATTR XrResult XRAPI_CALL GetInstanceProcAddr(XrInstance, const char* name, PFN_xrVoidFunction* out) {
	static const std::map<std::string, PFN_xrVoidFunction> ALL = {
#define CALL(name) {"xr" #name, reinterpret_cast<PFN_xrVoidFunction>(name)},
	    CALL(EnumerateInstanceExtensionProperties) CALL(CreateInstance) KYTYLINK_XR_CALLS(CALL) KYTYLINK_XR_MAY_CALL(CALL)
#undef CALL
	};
	const auto at = g != nullptr && !g->wish.knows_bounds && std::strcmp(name, "xrGetReferenceSpaceBoundsRect") == 0 ? ALL.end() : ALL.find(name);
	*out          = at != ALL.end() ? at->second : nullptr;
	return at != ALL.end() ? XR_SUCCESS : XR_ERROR_FUNCTION_UNSUPPORTED;
}

} // namespace

// ---- For the test

MadeUpHeadset::MadeUpHeadset(const Wish& wish): m(std::make_unique<Parts>()) {
	m->wish      = wish;
	m->rate      = wish.rates.empty() ? 0 : wish.rates[0];
	m->Runs(wish.rate == 0 ? static_cast<float>(wish.says) : wish.rates.empty() ? static_cast<float>(wish.rate) : m->rate);
	g            = m.get();
	for (size_t i = 0; i < 2 && wish.models != Wish::Models::None; i++) {
		auto& model = m->models[i];
		model.file  = MadeUpModel::Controller({.left = i == 0});
		model.key   = ++m->last_model;
		model.id    = ++m->last_model;
		model.parts = {{{{{0, 0, 0, 1}, {MadeUpModel::BUTTON_AT[0], MadeUpModel::BUTTON_AT[1], MadeUpModel::BUTTON_AT[2]}}, XR_TRUE},
		                {{{0, 0, 0, 1}, {MadeUpModel::TRIGGER_AT[0], MadeUpModel::TRIGGER_AT[1], MadeUpModel::TRIGGER_AT[2]}}, XR_TRUE}}};
	}
}

MadeUpHeadset::~MadeUpHeadset() {
	m->Rule(!m->instance && !m->session, "the app has left without ending it");
	g = nullptr;
}

PFN_xrGetInstanceProcAddr MadeUpHeadset::Way() {
	return GetInstanceProcAddr;
}

void MadeUpHeadset::PutOn() {
	if (m->session && !m->running) {
		m->Become({XR_SESSION_STATE_READY});
	} else if (m->running) {
		m->Become({XR_SESSION_STATE_VISIBLE, XR_SESSION_STATE_FOCUSED});
	}
	m->Worn(true);
}

void MadeUpHeadset::TakeOff() {
	if (m->running) {
		m->Become({XR_SESSION_STATE_VISIBLE, XR_SESSION_STATE_SYNCHRONIZED});
		if (m->wish.stops) {
			m->Become({XR_SESSION_STATE_STOPPING});
		}
	}
	m->Worn(false);
}

void MadeUpHeadset::Plug(bool plugged) {
	m->wish.plugged = plugged;
}

void MadeUpHeadset::OwnMenu(bool open) {
	m->Become({open ? XR_SESSION_STATE_VISIBLE : XR_SESSION_STATE_FOCUSED});
}

void MadeUpHeadset::Quit() {
	m->Become({XR_SESSION_STATE_VISIBLE, XR_SESSION_STATE_SYNCHRONIZED, XR_SESSION_STATE_STOPPING, XR_SESSION_STATE_EXITING});
}

void MadeUpHeadset::ShowOlder(uint32_t by) {
	m->older = by;
}

void MadeUpHeadset::GiveSame(uint32_t times) {
	m->same = times;
}

void MadeUpHeadset::Lose() {
	m->lost = true;
}

void MadeUpHeadset::Head(const Pose& pose) {
	m->head = pose;
}

void MadeUpHeadset::FindRoom(bool finds) {
	m->wish.finds_room = finds;
}

void MadeUpHeadset::Recentre() {
	m->local = Upright(Heading(m->head.orientation), m->head.position);
	XrEventDataReferenceSpaceChangePending event {XR_TYPE_EVENT_DATA_REFERENCE_SPACE_CHANGE_PENDING};
	event.session            = reinterpret_cast<XrSession>(&m->session);
	event.referenceSpaceType = XR_REFERENCE_SPACE_TYPE_LOCAL;
	event.changeTime         = 1;
	m->Tell(event);
}

void MadeUpHeadset::RecentreRoom() {
	const Pose back = Inverse(Upright(Heading(m->head.orientation), {m->head.position[0], 0, m->head.position[2]}));
	m->head         = Joined(back, m->head);
	m->local        = Joined(back, m->local);
	for (auto& hand: m->hands) {
		hand = hand ? std::optional(Joined(back, *hand)) : std::nullopt;
	}
	SpaceMoves(XR_REFERENCE_SPACE_TYPE_STAGE, {}, 0);
}

void MadeUpHeadset::Hold(size_t hand, const std::optional<Pose>& pose) {
	const std::scoped_lock lock(m->models_lock);
	const bool             other = pose.has_value() != m->hands[hand].has_value();
	m->hands[hand]               = pose;
	if (other) {
		m->models[hand].id = pose ? ++m->last_model : 0;
		m->TellModels();
	}
	if (other && m->session) {
		m->Tell(XrEventDataInteractionProfileChanged {XR_TYPE_EVENT_DATA_INTERACTION_PROFILE_CHANGED, nullptr, reinterpret_cast<XrSession>(&m->session)});
	}
}

void MadeUpHeadset::Set(const std::string& input, float value) {
	m->inputs["/user/hand/" + input] = value;
}

void MadeUpHeadset::Stick(size_t hand, float x, float y) {
	m->inputs[std::string(SIDES[hand]) + "input/thumbstick/x"] = x;
	m->inputs[std::string(SIDES[hand]) + "input/thumbstick/y"] = y;
}

void MadeUpHeadset::Finger(size_t hand, float x, float y) {
	m->inputs[std::string(SIDES[hand]) + "input/trackpad/x"] = x;
	m->inputs[std::string(SIDES[hand]) + "input/trackpad/y"] = y;
}

void MadeUpHeadset::Controllers(const std::string& profile, const std::string& left) {
	m->wish.controllers = profile;
	m->left_ones        = left;
	m->Tell(XrEventDataInteractionProfileChanged {XR_TYPE_EVENT_DATA_INTERACTION_PROFILE_CHANGED, nullptr, reinterpret_cast<XrSession>(&m->session)});
}

void MadeUpHeadset::Gaze(const std::optional<Vector3>& direction) {
	m->gaze = direction;
}

void MadeUpHeadset::Model(size_t hand, std::vector<uint8_t> file, const Pose& at) {
	const std::scoped_lock lock(m->models_lock);
	auto&                  model = m->models[hand];
	model.file                   = std::move(file);
	model.at                     = at;
	model.key                    = ++m->last_model;
	model.id                     = ++m->last_model;
	m->TellModels();
	if (m->session && m->wish.models == Wish::Models::Whole) { // (there is no event for this alone)
		m->Tell(XrEventDataInteractionProfileChanged {XR_TYPE_EVENT_DATA_INTERACTION_PROFILE_CHANGED, nullptr, reinterpret_cast<XrSession>(&m->session)});
	}
}

void MadeUpHeadset::ModelsLate(bool late) {
	const std::scoped_lock lock(m->models_lock);
	m->models_late = late;
}

void MadeUpHeadset::MovePart(size_t hand, size_t part, const Pose& pose, bool visible) {
	const std::scoped_lock lock(m->models_lock);
	m->models[hand].parts.at(part) = {ToXr(pose), static_cast<XrBool32>(visible ? XR_TRUE : XR_FALSE)};
}

size_t MadeUpHeadset::ModelCalls() const {
	const std::scoped_lock lock(m->models_lock);
	return m->model_calls;
}

size_t MadeUpHeadset::ModelsRead() const {
	const std::scoped_lock lock(m->models_lock);
	return m->models_read;
}

void MadeUpHeadset::Flags(size_t hand, const std::optional<XrSpaceLocationFlags>& flags) {
	m->flags[hand] = flags;
}

void MadeUpHeadset::Moves(size_t what, const std::function<Moved(double)>& how) {
	m->moves[what] = how;
}

void MadeUpHeadset::RoomIs(float width, float depth) {
	m->room = {width, depth};
}

void MadeUpHeadset::SpaceMoves(XrReferenceSpaceType type, const std::optional<Pose>& pose, uint64_t in_us) {
	XrEventDataReferenceSpaceChangePending event {XR_TYPE_EVENT_DATA_REFERENCE_SPACE_CHANGE_PENDING};
	event.session             = reinterpret_cast<XrSession>(&m->session);
	event.referenceSpaceType  = type;
	event.changeTime          = static_cast<XrTime>(NowUs() + in_us) * 1000;
	event.poseValid           = pose ? XR_TRUE : XR_FALSE;
	event.poseInPreviousSpace = ToXr(pose.value_or(Pose {}));
	m->Tell(event);
}

void MadeUpHeadset::FailSpaces(uint32_t count) {
	m->fail_spaces = count;
}

void MadeUpHeadset::RefusePictures(uint32_t count) {
	m->refuse = count;
}

void MadeUpHeadset::HoldBackImages(uint32_t count) {
	m->hold = count;
}

const uint8_t* MadeUpHeadset::Seen::At(float across, float down) const {
	const auto x = std::min(static_cast<uint32_t>(across * static_cast<float>(width)), width - 1);
	const auto y = std::min(static_cast<uint32_t>(down * static_cast<float>(height)), height - 1);
	return &rgba[(size_t {y} * width + x) * 4];
}

namespace {

Pixels Part(const Pixels& all, const XrRect2Di& rect) {
	const auto at_x = static_cast<uint32_t>(rect.offset.x), at_y = static_cast<uint32_t>(rect.offset.y);
	Pixels     part {static_cast<uint32_t>(rect.extent.width), static_cast<uint32_t>(rect.extent.height), {}};
	part.light.reserve(size_t {part.width} * part.height);
	for (uint32_t y = 0; y < part.height; y++) {
		const auto from = all.light.begin() + static_cast<std::ptrdiff_t>(size_t {at_y + y} * all.width + at_x);
		part.light.insert(part.light.end(), from, from + part.width);
	}
	return part;
}

} // namespace

MadeUpHeadset::Seen MadeUpHeadset::See(size_t eye, uint32_t width, uint32_t height) {
	Seen seen {width, height, std::vector<uint8_t>(size_t {width} * height * 4)};
	struct Ready {
		const Shown* shown = nullptr;
		Pixels       pixels; // the part of the image that the layer has
		Pose         pose; // of the plane, or of the eye that the layer was drawn for: in the room
	};
	std::vector<Ready> layers;
	for (const auto& one: m->shown) {
		const auto&  part  = one.is_quad ? one.quad.subImage : one.views[eye].subImage;
		const auto&  chain = *reinterpret_cast<const Chain*>(part.swapchain);
		const auto&  space = *reinterpret_cast<const Space*>(one.is_quad ? one.quad.space : one.around.space);
		const auto   count = static_cast<uint32_t>(chain.images.size());
		const auto   image = (static_cast<uint32_t>(chain.given) + count - (one.is_quad ? m->older % count : 0)) % count;
		layers.push_back({&one, Part(m->Read(chain, image, part.imageArrayIndex), part.imageRect),
		                  Joined(*m->InRoom(space), FromXr(one.is_quad ? one.quad.pose : one.views[eye].pose))});
	}
	const Pose   from = m->EyeInRoom(eye);
	const XrFovf fov  = m->Fov(eye);
	const float  left = std::tan(fov.angleLeft), right = std::tan(fov.angleRight), up = std::tan(fov.angleUp), down = std::tan(fov.angleDown);
	for (uint32_t y = 0; y < height; y++) {
		for (uint32_t x = 0; x < width; x++) {
			const Vector3 look = Turned(from.orientation, {left + (right - left) * (static_cast<float>(x) + 0.5f) / static_cast<float>(width),
			                                               up + (down - up) * (static_cast<float>(y) + 0.5f) / static_cast<float>(height), -1});
			Colour4       sum  = {0, 0, 0, 1};
			for (const auto& layer: layers) {
				const Pose    back = Inverse(layer.pose);
				const Vector3 to   = Turned(back.orientation, look);
				float         u    = -1;
				float         v    = -1;
				if (layer.shown->is_quad) {
					const Vector3 at = Joined(back, from).position;
					if (at[2] > 0 && to[2] < 0) {
						const float far = at[2] / -to[2];
						u               = 0.5f + (at[0] + far * to[0]) / layer.shown->quad.size.width;
						v               = 0.5f - (at[1] + far * to[1]) / layer.shown->quad.size.height;
					}
				} else if (to[2] < 0) { // as if all of it were far away
					const auto& f = layer.shown->views[eye].fov;
					u             = (to[0] / -to[2] - std::tan(f.angleLeft)) / (std::tan(f.angleRight) - std::tan(f.angleLeft));
					v             = (std::tan(f.angleUp) - to[1] / -to[2]) / (std::tan(f.angleUp) - std::tan(f.angleDown));
				}
				if (u < 0 || u > 1 || v < 0 || v > 1) {
					continue;
				}
				const auto  c     = layer.pixels.At(u, v);
				const auto  flags = layer.shown->is_quad ? layer.shown->quad.layerFlags : layer.shown->around.layerFlags;
				const float over  = (flags & XR_COMPOSITION_LAYER_BLEND_TEXTURE_SOURCE_ALPHA_BIT) != 0 ? 1 - c[3] : 0;
				for (size_t i = 0; i < 3; i++) {
					sum[i] = c[i] + over * sum[i];
				}
			}
			uint8_t* out = &seen.rgba[(size_t {y} * width + x) * 4];
			for (size_t i = 0; i < 3; i++) {
				out[i] = ToByte(sum[i]);
			}
			out[3] = 255;
		}
	}
	return seen;
}

std::array<float, 2> MadeUpHeadset::Find(size_t eye, const Vector3& place) const {
	const Vector3 at  = Joined(Inverse(m->EyeInRoom(eye)), {{0, 0, 0, 1}, place}).position;
	const XrFovf  fov = m->Fov(eye);
	return {(at[0] / -at[2] - std::tan(fov.angleLeft)) / (std::tan(fov.angleRight) - std::tan(fov.angleLeft)),
	        (std::tan(fov.angleUp) - at[1] / -at[2]) / (std::tan(fov.angleUp) - std::tan(fov.angleDown))};
}

Vector3 MadeUpHeadset::InFront(float away) const {
	return Joined(m->head, {{0, 0, 0, 1}, {0, 0, -away}}).position;
}

std::vector<MadeUpHeadset::Layer> MadeUpHeadset::Layers() const {
	std::vector<Layer> all;
	for (const auto& one: m->shown) {
		const auto& part  = (one.is_quad ? one.quad.subImage : one.views[0].subImage).imageRect.extent;
		auto&       layer = all.emplace_back(Layer {.around = !one.is_quad, .width = static_cast<uint32_t>(part.width), .height = static_cast<uint32_t>(part.height)});
		if (one.is_quad) {
			layer.pose = Joined(*m->InRoom(*reinterpret_cast<const Space*>(one.quad.space)), FromXr(one.quad.pose));
			layer.size = {one.quad.size.width, one.quad.size.height};
		}
	}
	return all;
}

uint32_t MadeUpHeadset::Pictures() const {
	return m->pictures;
}

uint32_t MadeUpHeadset::RoomAsked() const {
	return m->room_asked;
}

uint32_t MadeUpHeadset::Sessions() const {
	return m->sessions;
}

uint32_t MadeUpHeadset::Chains() const {
	return static_cast<uint32_t>(m->chains.size());
}

uint32_t MadeUpHeadset::Drawn() const {
	return m->drawn;
}

float MadeUpHeadset::Rate() const {
	return m->rate;
}

const std::vector<float>& MadeUpHeadset::Asked() const {
	return m->asked;
}

void MadeUpHeadset::Offers(const std::vector<int>& spaces) {
	m->wish.spaces = spaces;
}

std::optional<std::array<float, 3>> MadeUpHeadset::Nits(size_t eye, float across, float down) {
	if (m->shown.empty()) {
		return std::nullopt;
	}
	const auto& one   = m->shown.front();
	const auto& part  = one.is_quad ? one.quad.subImage : one.views[eye].subImage;
	const auto& chain = *reinterpret_cast<const Chain*>(part.swapchain);
	if (!chain.pq) {
		return std::nullopt;
	}
	const auto c = Part(m->Read(chain, static_cast<uint32_t>(chain.given), part.imageArrayIndex, true), part.imageRect).At(across, down);
	return std::array {c[0], c[1], c[2]};
}

float MadeUpHeadset::ToldNits() const {
	return m->shown.empty() ? 0 : reinterpret_cast<const Chain*>((m->shown.front().is_quad ? m->shown.front().quad.subImage : m->shown.front().views[0].subImage).swapchain)->told;
}

int MadeUpHeadset::Colours() const {
	return m->colours;
}

int MadeUpHeadset::Level() const {
	return m->level;
}

void MadeUpHeadset::Says(uint32_t hz) {
	m->Runs(static_cast<float>(hz));
}

void MadeUpHeadset::PassOver(uint32_t refreshes) {
	m->late = refreshes;
}

bool MadeUpHeadset::IsRunning() const {
	return m->running;
}

std::vector<MadeUpHeadset::Shake> MadeUpHeadset::TakeShakes() {
	return std::exchange(m->shakes, {});
}

const std::vector<std::string>& MadeUpHeadset::Broken() const {
	return m->broken;
}
