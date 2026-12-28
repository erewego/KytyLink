#ifndef KYTYLINK_APP_HEADSET_HANDCONTROLS_H_
#define KYTYLINK_APP_HEADSET_HANDCONTROLS_H_

#include "app/headset/controllersNow.h"
#include "app/headset/handDrive.h"
#include "app/headset/runtime.h"
#include "protocol/pose.h"

#include <array>
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

namespace KytyLink {

// The controllers and the eyes, by OpenXR's actions.
class HandControls {
public:
	// The actions belong to the session: when that ends they are gone.
	bool Begin(const Runtime& runtime, XrSession session, Error& error);
	void End();

	// While the headset is `focused`; else nothing is held.
	ControllersNow Read(bool focused, XrSpace seat, XrSpace head, XrTime time);
	void           ProfileChanged() { m_ask = true; }
	// The strongest that was wanted since the last call, each about once a picture.
	void Shake(const std::array<float, 2>& strengths, uint64_t now_us);

private:
	enum Action : size_t { TRIGGER, SQUEEZE, STICK, GRIP, AIM, SHAKE, BUTTONS }; // from BUTTONS on one for each button
	struct Place;
	struct Profile;

	static constexpr size_t MOST_ACTIONS = 24;

	bool               Make(XrAction& action, const char* name, XrActionType type, bool hands, Error& error);
	bool               Suggest(const Profile& profile, bool aim);
	bool               FollowEyes(Error& error);
	[[nodiscard]] float ReadNumber(Action action, size_t hand) const;
	void               AskProfile();

	const Runtime*                      m_runtime = nullptr;
	XrSession                           m_session = XR_NULL_HANDLE;
	XrActionSet                         m_set     = XR_NULL_HANDLE;
	std::array<XrAction, MOST_ACTIONS>  m_actions = {};
	std::array<XrPath, 2>               m_hands   = {};
	std::array<XrSpace, 2>              m_grips   = {};
	std::array<XrSpace, 2>              m_aims    = {};
	XrSpace                             m_gaze    = XR_NULL_HANDLE;
	std::string                         m_profile;
	bool                                m_ask     = true;
	uint32_t                            m_seen    = 0; // which hands were there
	std::array<HandDrive, 2>            m_drives;
	std::array<float, 2>                m_driven    = {}; // how strong each motor runs, as last sent,
	std::array<uint64_t, 2>             m_driven_at = {}; // and when: it is sent again before it ends
};

// Where `what` is, as `base` sees it, if all of `need` is known. A place that is not is 0.
std::optional<Pose> Locate(const XrCalls& calls, XrSpace what, XrSpace base, XrTime time, XrSpaceLocationFlags need);

inline constexpr XrSpaceLocationFlags TURNED = XR_SPACE_LOCATION_ORIENTATION_VALID_BIT;
inline constexpr XrSpaceLocationFlags PLACED = XR_SPACE_LOCATION_ORIENTATION_VALID_BIT | XR_SPACE_LOCATION_POSITION_VALID_BIT;

Pose    FromXr(const XrPosef& pose);
XrPosef ToXr(const Pose& pose);

} // namespace KytyLink

#endif // KYTYLINK_APP_HEADSET_HANDCONTROLS_H_
