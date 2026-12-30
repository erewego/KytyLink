#ifndef KYTYLINK_TESTS_OPENXR_PLACES_H_
#define KYTYLINK_TESTS_OPENXR_PLACES_H_

#include <set>
#include <string>
#include <vector>

// The places that each kind of controller has: the list that the app's tables are held against. Taken by a script from OpenXR's registry (xr.xml, 1.1.63), whose lists are those of the specification's chapter "Interaction
// Profile Paths" and of the extensions; `section` is where it stands there. Only the first one is not in it: that is from Valve's description of the Steam Frame's controllers.
struct OpenXrKind {
	const char*              profile;
	const char*              section;
	const char*              extension; // that an app which asks for OpenXR 1.0 needs for it; null: none
	std::vector<std::string> both, left, right;

	[[nodiscard]] std::set<std::string> Of(size_t hand) const {
		std::set<std::string> all(both.begin(), both.end());
		const auto&           own = hand == 0 ? left : right;
		all.insert(own.begin(), own.end());
		return all;
	}
};

inline const std::vector<OpenXrKind>& OpenXrKinds() {
	static const std::vector<OpenXrKind> ALL = {
	    {"/interaction_profiles/valve/frame_controller_valve", "Steam Frame controllers (Steamworks)", "XR_VALVE_frame_controller_interaction",
	     {"input/trigger/value", "input/squeeze/value", "input/thumbstick", "input/grip/pose", "input/aim/pose", "output/haptic", "input/trigger/click",
	      "input/trigger/touch", "input/squeeze/click", "input/squeeze/touch", "input/bumper/click", "input/bumper/touch", "input/thumbstick/click", "input/thumbstick/touch"},
	     {"input/view/click", "input/view/touch", "input/dpad_up/click", "input/dpad_up/touch", "input/dpad_down/click", "input/dpad_down/touch", "input/dpad_left/click",
	      "input/dpad_left/touch", "input/dpad_right/click", "input/dpad_right/touch"},
	     {"input/menu/click", "input/menu/touch", "input/a/click", "input/a/touch", "input/b/click", "input/b/touch", "input/x/click", "input/x/touch", "input/y/click",
	      "input/y/touch"}},
	    {"/interaction_profiles/oculus/touch_controller", "Oculus Touch Controller Profile", nullptr,
	     {"input/squeeze/value", "input/trigger/value", "input/trigger/touch", "input/thumbstick", "input/thumbstick/x", "input/thumbstick/y", "input/thumbstick/click",
	      "input/thumbstick/touch", "input/thumbrest/touch", "input/grip/pose", "input/aim/pose", "output/haptic"},
	     {"input/x/click", "input/x/touch", "input/y/click", "input/y/touch", "input/menu/click"},
	     {"input/a/click", "input/a/touch", "input/b/click", "input/b/touch", "input/system/click"}},
	    {"/interaction_profiles/meta/touch_controller_plus", "XR_META_touch_controller_plus", "XR_META_touch_controller_plus",
	     {"input/squeeze/value", "input/trigger/value", "input/trigger/touch", "input/thumbstick", "input/thumbstick/x", "input/thumbstick/y", "input/thumbstick/click",
	      "input/thumbstick/touch", "input/thumbrest/touch", "input/grip/pose", "input/aim/pose", "output/haptic", "input/thumb_meta/proximity_meta",
	      "input/trigger/proximity_meta", "input/trigger/curl_meta", "input/trigger/slide_meta", "input/trigger/force"},
	     {"input/x/click", "input/x/touch", "input/y/click", "input/y/touch", "input/menu/click"},
	     {"input/a/click", "input/a/touch", "input/b/click", "input/b/touch", "input/system/click"}},
	    {"/interaction_profiles/htc/vive_controller", "HTC Vive Controller Profile", nullptr,
	     {"input/system/click", "input/squeeze/click", "input/menu/click", "input/trigger/click", "input/trigger/value", "input/trackpad", "input/trackpad/x",
	      "input/trackpad/y", "input/trackpad/click", "input/trackpad/touch", "input/grip/pose", "input/aim/pose", "output/haptic"},
	     {},
	     {}},
	    {"/interaction_profiles/valve/index_controller", "Valve Index Controller Profile", nullptr,
	     {"input/system/click", "input/system/touch", "input/a/click", "input/a/touch", "input/b/click", "input/b/touch", "input/squeeze/value", "input/squeeze/force",
	      "input/trigger/click", "input/trigger/value", "input/trigger/touch", "input/thumbstick", "input/thumbstick/x", "input/thumbstick/y", "input/thumbstick/click",
	      "input/thumbstick/touch", "input/trackpad", "input/trackpad/x", "input/trackpad/y", "input/trackpad/force", "input/trackpad/touch", "input/grip/pose",
	      "input/aim/pose", "output/haptic"},
	     {},
	     {}},
	    {"/interaction_profiles/microsoft/motion_controller", "Microsoft Mixed Reality Motion Controller Profile", nullptr,
	     {"input/menu/click", "input/squeeze/click", "input/trigger/value", "input/thumbstick", "input/thumbstick/x", "input/thumbstick/y", "input/thumbstick/click",
	      "input/trackpad", "input/trackpad/x", "input/trackpad/y", "input/trackpad/click", "input/trackpad/touch", "input/grip/pose", "input/aim/pose", "output/haptic"},
	     {},
	     {}},
	    {"/interaction_profiles/hp/mixed_reality_controller", "HP Mixed Reality Motion Controller Profile", "XR_EXT_hp_mixed_reality_controller",
	     {"input/menu/click", "input/squeeze/value", "input/trigger/value", "input/thumbstick", "input/thumbstick/x", "input/thumbstick/y", "input/thumbstick/click",
	      "input/grip/pose", "input/aim/pose", "output/haptic"},
	     {"input/x/click", "input/y/click"},
	     {"input/a/click", "input/b/click"}},
	    {"/interaction_profiles/bytedance/pico_neo3_controller", "ByteDance PICO Neo 3 controller Profile", "XR_BD_controller_interaction",
	     {"input/system/click", "input/menu/click", "input/squeeze/click", "input/squeeze/value", "input/trigger/click", "input/trigger/touch", "input/trigger/value",
	      "input/thumbstick", "input/thumbstick/x", "input/thumbstick/y", "input/thumbstick/click", "input/thumbstick/touch", "input/grip/pose", "input/aim/pose",
	      "output/haptic"},
	     {"input/x/click", "input/x/touch", "input/y/click", "input/y/touch"},
	     {"input/a/click", "input/a/touch", "input/b/click", "input/b/touch"}},
	    {"/interaction_profiles/bytedance/pico4_controller", "ByteDance PICO 4 controller Profile", "XR_BD_controller_interaction",
	     {"input/system/click", "input/squeeze/click", "input/squeeze/value", "input/trigger/click", "input/trigger/touch", "input/trigger/value", "input/thumbstick",
	      "input/thumbstick/x", "input/thumbstick/y", "input/thumbstick/click", "input/thumbstick/touch", "input/grip/pose", "input/aim/pose", "output/haptic"},
	     {"input/x/click", "input/x/touch", "input/y/click", "input/menu/click", "input/y/touch"},
	     {"input/a/click", "input/a/touch", "input/b/click", "input/b/touch"}},
	    {"/interaction_profiles/bytedance/pico_ultra_controller_bd", "XR_BD_ultra_controller_interaction", "XR_BD_ultra_controller_interaction",
	     {"input/system/click", "input/squeeze/click", "input/squeeze/value", "input/trigger/click", "input/trigger/touch", "input/trigger/value", "input/thumbstick",
	      "input/thumbstick/x", "input/thumbstick/y", "input/thumbstick/click", "input/thumbstick/touch", "input/aim/pose", "input/grip/pose", "input/grip_surface/pose",
	      "output/haptic"},
	     {"input/x/click", "input/x/touch", "input/y/click", "input/menu/click", "input/y/touch"},
	     {"input/a/click", "input/a/touch", "input/b/click", "input/b/touch"}},
	    {"/interaction_profiles/khr/simple_controller", "Khronos Simple Controller Profile", nullptr,
	     {"input/select/click", "input/menu/click", "input/grip/pose", "input/aim/pose", "output/haptic"},
	     {},
	     {}},
	};
	return ALL;
}

#endif // KYTYLINK_TESTS_OPENXR_PLACES_H_
