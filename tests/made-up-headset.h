#ifndef KYTYLINK_TESTS_MADE_UP_HEADSET_H_
#define KYTYLINK_TESTS_MADE_UP_HEADSET_H_

#include "app/headset/poses.h"
#include "app/headset/xrCalls.h"

#include <array>
#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <vector>

// A headset that is not there. It answers OpenXR's calls in this program, so that no real one is ever asked, keeps the pace, hands out real images of the
// graphics card, and writes down what goes against OpenXR's rules. The test is the player who wears it, and can look through its lenses.
//
// There is one at a time, and all of it is one thread's.
class MadeUpHeadset {
public:
	struct Wish {
		bool        runtime      = true; // false: this machine has no software for headsets
		bool        plugged      = true;
		bool        worn         = true;
		bool        menu_open    = false; // at the start of a session its own menu is, until OwnMenu(false)
		bool        stops        = false; // when it is taken off its session ends, as a standalone one's does; else it goes on without being seen
		bool        follows_eyes = true;
		bool        knows_worn   = true;
		bool        knows_room   = true;
		bool        finds_room   = true;  // false: it has one, and does not know where that is
		std::vector<std::string> has_not = {};       // extensions of controllers that it lacks; it has those of all kinds in openxr-places.h
		std::vector<std::string> knows_no_kind = {}; // controllers that it refuses, by their profiles
		std::vector<std::string> knows_not = {}; // places of its controllers that it refuses, by their ends: "/touch"
		uint32_t    eye_width    = 1024;
		uint32_t    eye_height   = 1024;
		uint32_t    rate         = 0; // pictures a second; 0: as fast as it goes
		uint32_t    says         = 90; // and then it says this
		uint32_t    most_room    = 8192; // no image that is wider is made: there is no memory for it
		VkFormat    format       = VK_FORMAT_R8G8B8A8_SRGB;
		XrFovf      left         = {-0.94f, 0.70f, 0.78f, -0.78f}; // the right eye mirrors it
		float       eyes_apart   = 0.064f;
		float       turned_out   = 0;     // each display to its side, in radians
		std::string called       = "Made-up headset"; // its name
		std::string software     = "Made-up runtime"; // and that of its software
		std::string controllers  = "/interaction_profiles/valve/frame_controller_valve";
		std::vector<float> rates = {};    // that the app can ask for, as a standalone one's; it begins with the first, unless it goes as fast as it can. None: it cannot
		float       stuck_at     = 0; // its display has this rate, whatever it says; 0: the one that it says
		uint32_t    obeys_from   = 0; // the how manieth wish for a rate changes that; 0: none does
		bool        names_colours = false; // it asks which colours the pictures are made for, as a Quest does
		// The colour spaces that it says for images of A2B10G10R10 (XR_SONY_swapchain_color_space), and that it has such images. None: it knows nothing of that.
		std::vector<int> spaces = {};
		bool        takes_half = false; // images of half floats, too
		bool        refuses_spaces = false; // but makes no image in any of them
		bool        spaces_of_half = false; // it has them for images of half floats, and none of A2B10G10R10
		// The graphics card, as Vulkan tells it to the whole program from then on: it has no planes of 16 bits a colour, and draws into no image of A2B10G10R10 or of half floats.
		bool        no_fine_planes = false;
		bool        draws_no_fine  = false;
		bool        has_levels   = false; // it takes hints how fast it is to be
		bool        knows_bounds = true;  // it has the call for the size of the room
		bool        knows_speeds = true;  // false: it refuses to say where something is when it is asked for its speeds as well
		// It has models of its controllers: with parts that move, as SteamVR does it (XR_EXT_interaction_render_model), or as a file for each hand, as a Quest does (XR_FB_render_model).
		enum class Models : uint8_t { None, Moving, Whole } models = Models::None;
		bool        starts_with_models = true; // false: it says that it has them, and does not start for an app that wants them
		bool        gives_models       = true; // false: it has them, and says that this app gets none
		KytyLink::Pose aim = {}; // where a controller points from, as its grip sees it
	};

	explicit MadeUpHeadset(const Wish& wish);
	~MadeUpHeadset();
	MadeUpHeadset(const MadeUpHeadset&)            = delete;
	MadeUpHeadset& operator=(const MadeUpHeadset&) = delete;

	static PFN_xrGetInstanceProcAddr Way();

	// What the player does. Places are in the room, whose middle is on the floor.
	void PutOn();
	void TakeOff();
	void Plug(bool plugged);
	void OwnMenu(bool open); // the headset's own
	void Quit();             // from there
	void Lose();             // its software ends without a word
	void Head(const KytyLink::Pose& pose);
	void FindRoom(bool finds);
	void Recentre(); // straight ahead is now where the head looks
	void RecentreRoom(); // the same, by the room's middle, as SteamVR does it: all other places in it are others then
	void Hold(size_t hand, const std::optional<KytyLink::Pose>& pose); // none: that controller is off
	void Set(const std::string& input, float value);                   // as in "right/input/a/click"
	void Stick(size_t hand, float x, float y);
	void Finger(size_t hand, float x, float y); // on the trackpad; it does not say that it is felt there
	void Controllers(const std::string& profile, const std::string& left = {}); // others are in the hands now; `left`: and another kind there
	void Gaze(const std::optional<KytyLink::Vector3>& direction); // as the head sees it
	// The models of its controllers. At first each hand has one of made-up-model.h, whose origin is at the grip.
	void   Model(size_t hand, std::vector<uint8_t> file, const KytyLink::Pose& at = {}); // another file from now on, and where its origin is, as the grip sees it. Empty: it has none
	void   ModelsLate(bool late);                                   // the files are not to be had yet
	void   MovePart(size_t hand, size_t part, const KytyLink::Pose& pose, bool visible = true); // of MadeUpModel::MOVED
	size_t ModelCalls() const;                                      // about models, of any kind, so far
	size_t ModelsRead() const;                                      // files that were handed out so far
	// What is said of a hand's place from now on, whatever it is: 0 is a controller that is on and nowhere. None: all of it again.
	void Flags(size_t hand, const std::optional<XrSpaceLocationFlags>& flags);
	// How something moves in the room, by the time that it is asked for in seconds, and the speeds that are given for it.
	struct Moved {
		KytyLink::Pose       pose;
		KytyLink::Vector3    speed   = {};
		KytyLink::Vector3    turning = {};
		XrSpaceVelocityFlags gives   = XR_SPACE_VELOCITY_LINEAR_VALID_BIT | XR_SPACE_VELOCITY_ANGULAR_VALID_BIT;
		bool                 as_is   = false; // against the rules: they are given as they stand here, and not along the axes of what it is seen from
	};
	static constexpr size_t HEAD = 2;
	void                    Moves(size_t what, const std::function<Moved(double)>& how); // a hand, or HEAD. None: it rests, and no speeds are given
	void                    RoomIs(float width, float depth);                            // 0: nobody has drawn one
	void                    SpaceMoves(XrReferenceSpaceType type, const std::optional<KytyLink::Pose>& pose, uint64_t in_us); // the event alone
	// The next so many pictures are refused, or the images for them come too late.
	void RefusePictures(uint32_t count);
	// The next so many images in a colour space cannot be made: an error that may pass.
	void FailSpaces(uint32_t count);
	void HoldBackImages(uint32_t count);
	// See gives of each layer that is a plane the image before the last one, or so many before: as some runtime does.
	void ShowOlder(uint32_t by);
	// It gives the same image out again so many times, before the next one.
	void GiveSame(uint32_t times);

	// What an eye sees of the last picture, red, green, blue and alpha.
	struct Seen {
		uint32_t             width  = 0;
		uint32_t             height = 0;
		std::vector<uint8_t> rgba;

		[[nodiscard]] const uint8_t* At(float across, float down) const;
	};
	Seen See(size_t eye, uint32_t width, uint32_t height);
	// Where in it a place in the room is, from 0 to 1.
	std::array<float, 2> Find(size_t eye, const KytyLink::Vector3& place) const;
	KytyLink::Vector3    InFront(float away) const; // of the head, in the room

	struct Layer {
		bool                 around = false; // both eyes, and not a plane
		uint32_t             width  = 0;     // of its image, or the part of it that is shown
		uint32_t             height = 0;
		KytyLink::Pose       pose; // of a plane, in the room
		std::array<float, 2> size = {};
	};
	[[nodiscard]] std::vector<Layer> Layers() const; // of the last picture
	[[nodiscard]] uint32_t           Pictures() const;
	[[nodiscard]] uint32_t           RoomAsked() const; // how often its size was
	[[nodiscard]] uint32_t           Sessions() const; // that were begun so far
	[[nodiscard]] bool               IsRunning() const;
	[[nodiscard]] uint32_t           Chains() const; // of images that were made so far
	[[nodiscard]] uint32_t           Drawn() const; // images that were given to it so far
	[[nodiscard]] float              Rate() const;  // that was asked for last, or the first
	[[nodiscard]] const std::vector<float>& Asked() const; // all wishes for a rate; 0: it is to have the one that it likes
	void                             Offers(const std::vector<int>& spaces); // Wish::spaces, from its next start on
	// Of the title's picture, at a place in it from 0 to 1: nits, by BT.2020. Nothing: it is not in PQ.
	std::optional<std::array<float, 3>> Nits(size_t eye, float across, float down);
	[[nodiscard]] float              ToldNits() const; // how bright the title's picture was said to go; 0: nobody said it
	[[nodiscard]] int                Colours() const; // that the pictures were said to be made for; -1: nobody did
	[[nodiscard]] int                Level() const; // the last hint for the graphics card; -1: none came
	void                             Says(uint32_t hz); // from now on its display is as fast as that
	void                             PassOver(uint32_t refreshes); // the next picture comes so much later

	struct Shake {
		size_t hand     = 0;
		float  strength = 0; // 0: it was stopped
		float  ms       = 0;
		float  hz       = 0; // 0: as the runtime likes
	};
	std::vector<Shake> TakeShakes(); // since the last call

	// What was done against the rules.
	[[nodiscard]] const std::vector<std::string>& Broken() const;

	struct Parts;

private:
	std::unique_ptr<Parts> m;
};

#endif // KYTYLINK_TESTS_MADE_UP_HEADSET_H_
