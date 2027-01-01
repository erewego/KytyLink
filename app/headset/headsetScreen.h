#ifndef KYTYLINK_APP_HEADSET_HEADSETSCREEN_H_
#define KYTYLINK_APP_HEADSET_HEADSETSCREEN_H_

#include "app/headset/controllersNow.h"
#include "app/headset/poses.h"
#include "app/player/player.h"
#include "app/ui/data.h"
#include "app/ui/ray.h"
#include "protocol/headsetState.h"

#ifndef XR_NO_PROTOTYPES
#define XR_NO_PROTOTYPES
#endif
#include <openxr/openxr.h>

#include <array>
#include <cstdint>
#include <memory>
#include <optional>
#include <string>

namespace KytyLink {

// What came from the headset for one refresh.
struct HeadsetLook {
	HeadsetState   state;
	ControllersNow controllers;
	bool           focused   = false; // they are for this app, and not for the headset's own menu
	bool           covered   = false; // the player had them, and has not now: the headset's own menu is open, or it was taken off
	bool           recentred = false; // the player looks straight ahead from here on
	bool           over      = false; // and wants to leave the app
	std::optional<FigurePlaces> figures = {}; // the player has just put the emulator's figures there (FiguresAt)
	bool           lost      = false; // the headset, its software or the graphics card is. The next calls look for it again, and Draw does nothing meanwhile
};

struct Ray {
	Vector3 from    = {};
	Vector3 to      = {};
	size_t  hand    = RIGHT; // that points
	bool    meets   = false; // it ends on the page, and not somewhere past it
	bool    pressed = false;
};

// A screen that is a headset. The title's flat picture hangs in the room and its eyes are all around; the emulator's menu hangs in front of both, and the
// pages in front of all. Everything is placed from where the player sits.
//
// A refresh begins with Look, which waits for its turn, and ends with Draw. Nothing here knows of windows: Begin takes none.
class HeadsetScreen: public PlayerScreen {
public:
	// Whether there is a headset. Before Begin; what it finds is used there.
	enum class Found : uint8_t { Yes, NotNow, No }; // (not now: there is the software for one)
	virtual Found Find(Error& error) = 0;
	// Until a headset is there it is looked for again and again, and Begin does not fail for want of one.
	virtual void WaitForOne() = 0;
	// For a test: the size of the eyes' images goes by these times (EyeSize), and not by what the graphics card took.
	virtual void PretendTook(uint32_t unpack_us, uint32_t draw_us) = 0;

	// False: it is lost for good.
	virtual bool Look(HeadsetLook& look, Error& error) = 0;
	// How strong each controller is to shake, left and right, 0 to 1: the strongest since the last call. Once a refresh.
	virtual void Shake(const std::array<float, 2>& strengths) = 0;
	// From now on, with the pages: the ray, and the two controllers as they are now. `hands`: the player works the pages; over a title alone there is nothing of ours to be seen.
	virtual void Show(const std::optional<Ray>& ray, bool hands) = 0;
	virtual void Pace(uint32_t title)                         = 0; // Headset::Pace
	virtual void MayFollow(bool may)                          = 0; // Headset::MayFollow
	virtual void Recentre()                                   = 0; // Headset::Recentre
	virtual void FiguresAt(const FigurePlaces& places)        = 0; // as the player has put them before. Before Look
	// Another screen shows the app while nobody wears the headset. All that this one has for drawing is let go, and only the session stays, to hear when somebody puts it on (`worn`). To be called every now
	// and then. Begin goes on from there, and End ends it as always. False: there is no session any more, and End is due.
	virtual bool Rest(bool& worn) = 0;

	[[nodiscard]] virtual PictureSize PagesSize() const   = 0; // in which they are to be made
	[[nodiscard]] virtual Plane       PagesPlane() const  = 0; // where they hang, from the seat
	[[nodiscard]] virtual bool        FollowsEyes() const = 0;
	[[nodiscard]] virtual std::string Name() const        = 0; // empty: there is none yet
};
// `way`: to the headset's software, from which come all of OpenXR's calls: the loader's, or a made-up one in a test.
std::unique_ptr<HeadsetScreen> MakeHeadsetScreen(PFN_xrGetInstanceProcAddr way);
// OpenXR's own loader, built in.
PFN_xrGetInstanceProcAddr XrLoader();

} // namespace KytyLink

#endif // KYTYLINK_APP_HEADSET_HEADSETSCREEN_H_
