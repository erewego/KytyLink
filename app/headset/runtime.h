#ifndef KYTYLINK_APP_HEADSET_RUNTIME_H_
#define KYTYLINK_APP_HEADSET_RUNTIME_H_

#include "app/headset/xrCalls.h"
#include "app/player/gpu.h"
#include "transport/error.h"

#include <cstdint>
#include <optional>
#include <string>
#include <vector>

namespace KytyLink {

// The headset's runtime on this machine, and what it says about the headset. OpenXR 1.0 is all that has to be there; of the rest each thing is used when
// it is offered.
class Runtime {
public:
	explicit Runtime(XrWay way): m_way(way) {}
	~Runtime() { End(); }
	Runtime(const Runtime&)            = delete;
	Runtime& operator=(const Runtime&) = delete;

	// False: there is no runtime, or no headset (IsAway), or it cannot show what we have.
	bool Begin(Error& error);
	void End();
	[[nodiscard]] bool Is() const { return m_system != XR_NULL_SYSTEM_ID; }
	// After Begin has failed: the runtime is there, the headset is not, and it may come. The next Begin only looks for it.
	[[nodiscard]] bool IsAway() const { return m_away; }

	// What it wants of the graphics card. Good as long as this object.
	GpuWish Wish();

	[[nodiscard]] const XrCalls& Calls() const { return m_calls; }
	[[nodiscard]] XrInstance     Instance() const { return m_instance; }
	[[nodiscard]] XrSystemId     System() const { return m_system; }
	[[nodiscard]] bool           Has(const char* extension) const;

	[[nodiscard]] std::string            Extensions() const;
	[[nodiscard]] const std::vector<std::string>& Offers() const { return m_offers; } // the names of all extensions that it has, of use here or not
	// The colours of the headset's own display, where it says them (XR_FB_color_space).
	[[nodiscard]] std::optional<XrColorSpaceFB> Colours() const { return m_colours; }
	// How it hands out pictures of its controllers: with parts that move (XR_EXT_interaction_render_model), as a whole (XR_FB_render_model), or not at all.
	enum class Models : uint8_t { None, Moving, Whole };
	[[nodiscard]] Models                 GivesModels() const { return m_models; }
	[[nodiscard]] const char*            WhyNoModels() const { return m_no_models; }
	[[nodiscard]] const std::string&     Name() const { return m_name; }       // of the runtime, its version and the headset
	[[nodiscard]] bool                   FollowsEyes() const { return m_eyes; }
	[[nodiscard]] bool                   KnowsWorn() const { return m_worn; }  // it tells whether somebody wears it
	[[nodiscard]] uint32_t               EyeWidth() const { return m_width; }  // in which it wants the picture for one eye
	[[nodiscard]] uint32_t               EyeHeight() const { return m_height; }
	[[nodiscard]] uint32_t               MostWidth() const { return m_most_width; } // of any picture
	[[nodiscard]] uint32_t               MostHeight() const { return m_most_height; }
	[[nodiscard]] XrEnvironmentBlendMode Blend() const { return m_blend; }

	// "what: name of the result".
	void Say(Error& error, const char* what, XrResult result) const;

private:
	bool MakeInstance(Error& error);
	void SeeModels(bool may_load);
	bool FindHeadset(Error& error);

	const XrWay              m_way;
	XrCalls                  m_calls;
	XrInstance               m_instance = XR_NULL_HANDLE;
	XrSystemId               m_system   = XR_NULL_SYSTEM_ID;
	std::vector<std::string> m_extensions;
	std::vector<std::string> m_offers;
	std::optional<XrColorSpaceFB> m_colours;
	std::string              m_name;
	Models                   m_models      = Models::None;
	const char*              m_no_models   = "";
	bool                     m_without_models = false; // it did not start with them
	bool                     m_away        = false;
	bool                     m_eyes        = false;
	bool                     m_worn        = false;
	uint32_t                 m_width       = 0;
	uint32_t                 m_height      = 0;
	uint32_t                 m_most_width  = 0;
	uint32_t                 m_most_height = 0;
	XrEnvironmentBlendMode   m_blend       = XR_ENVIRONMENT_BLEND_MODE_OPAQUE;
};

// The Steam Frame's own controllers. SteamVR has it; the headers do not yet.
inline constexpr char FRAME_CONTROLLERS[] = "XR_VALVE_frame_controller_interaction";

} // namespace KytyLink

#endif // KYTYLINK_APP_HEADSET_RUNTIME_H_
