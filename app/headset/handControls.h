#ifndef KYTYLINK_APP_HEADSET_HANDCONTROLS_H_
#define KYTYLINK_APP_HEADSET_HANDCONTROLS_H_

#include "app/headset/controllersNow.h"
#include "app/headset/gripNotes.h"
#include "app/headset/handDrive.h"
#include "app/headset/handPlaces.h"
#include "app/headset/headsetFacts.h"
#include "app/headset/runtime.h"
#include "protocol/pose.h"

#include <array>
#include <cstdint>
#include <functional>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace KytyLink {

// The controllers and the eyes, by OpenXR's actions.
class HandControls {
public:
	// The actions belong to the session: when that ends they are gone.
	bool Begin(const Runtime& runtime, XrSession session, Error& error);
	void End();

	// While the headset is `focused`; else nothing is held. What the runtime says of them goes to `facts` all the same.
	[[nodiscard]] XrSpace Grip(size_t hand) const { return m_grips[hand]; } // ControllersNow::Hand::grip is where it is
	ControllersNow Read(bool focused, XrSpace seat, XrSpace head, XrTime time, HeadsetFacts& facts);
	void           ProfileChanged() { m_ask = true; }
	// Lines for the report since the last call: what the runtime refused, and what the grips tell.
	std::vector<std::string> TakeNews() { return std::exchange(m_news, {}); }
	// The strongest that was wanted since the last call, each about once a picture.
	void Shake(const std::array<float, 2>& strengths, uint64_t now_us);

private:
	bool                   Make(XrAction& action, const char* name, XrActionType type, bool hands, Error& error);
	[[nodiscard]] XrResult Suggest(const HandProfile& profile, const std::function<bool(HandNeed)>& wants) const;
	void                   Offer(const HandProfile& profile);
	bool                   FollowEyes(Error& error);
	[[nodiscard]] XrAction ActionOf(HandAct act) const { return m_actions[static_cast<size_t>(act)]; }
	// None: it has no such thing.
	[[nodiscard]] std::optional<float> ReadNumber(HandAct act, size_t hand) const;
	[[nodiscard]] std::array<float, 2> ReadStick(HandAct act, size_t hand) const; // right and up are positive
	void                               ReadParts(size_t hand, ControllersNow& now) const;
	void                               ReadTrackpad(size_t hand, XrTime time, ControllersNow& now);
	void                               ReadHand(size_t hand, XrTime time, ControllersNow& now);
	void                               NoteGrip(size_t hand, const ControllersNow::Hand& now);
	[[nodiscard]] std::string          ProfileOf(size_t hand) const; // empty: none
	void                               AskProfile(HeadsetFacts& facts);

	const Runtime*                      m_runtime = nullptr;
	XrSession                           m_session = XR_NULL_HANDLE;
	XrActionSet                         m_set     = XR_NULL_HANDLE;
	std::array<XrAction, HAND_ACTS>     m_actions = {};
	std::array<XrPath, 2>               m_hands   = {};
	std::array<XrSpace, 2>              m_grips   = {};
	std::array<XrSpace, 2>              m_aims    = {};
	XrSpace                             m_gaze    = XR_NULL_HANDLE;
	XrSpace                             m_seat    = XR_NULL_HANDLE; // from which it was read last
	std::string                         m_profile;
	bool                                m_ask     = true;
	uint32_t                            m_seen    = 0; // which hands were there
	// Of each hand: they may be of two kinds.
	std::array<const HandKind*, 2>      m_kinds   = {&KindOf({}, {}), &KindOf({}, {})};
	std::array<Trackpad, 2>             m_trackpads;
	std::array<bool, 2>                 m_pressed = {}; // the grip, by our mark
	std::array<bool, 2>                 m_closed  = {}; // the hand around it
	std::array<GripNotes, 2>            m_notes;
	bool                                m_menu_came = false; // from a kind of which that was not known
	std::vector<std::string>            m_noted; // kinds whose grips were told
	std::vector<std::string>            m_news;
	std::array<HandDrive, 2>            m_drives;
	std::array<float, 2>                m_driven    = {}; // how strong each motor runs, as last sent,
	std::array<uint64_t, 2>             m_driven_at = {}; // and when: it is sent again before it ends
};

// Where `what` is, as `base` sees it, if all of `need` is known. A place that is not is 0.
std::optional<Pose> Locate(const XrCalls& calls, XrSpace what, XrSpace base, XrTime time, XrSpaceLocationFlags need);
// The same, and all that the runtime says about it, with its speeds.
std::optional<Pose> Locate(const XrCalls& calls, XrSpace what, XrSpace base, XrTime time, XrSpaceLocationFlags need, HeadsetFacts& facts, Sight& sight);

inline constexpr XrSpaceLocationFlags TURNED = XR_SPACE_LOCATION_ORIENTATION_VALID_BIT;
inline constexpr XrSpaceLocationFlags PLACED = XR_SPACE_LOCATION_ORIENTATION_VALID_BIT | XR_SPACE_LOCATION_POSITION_VALID_BIT;
inline constexpr XrSpaceLocationFlags TRACKED = XR_SPACE_LOCATION_ORIENTATION_TRACKED_BIT | XR_SPACE_LOCATION_POSITION_TRACKED_BIT;

Pose    FromXr(const XrPosef& pose);
XrPosef ToXr(const Pose& pose);

} // namespace KytyLink

#endif // KYTYLINK_APP_HEADSET_HANDCONTROLS_H_
