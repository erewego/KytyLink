#ifndef KYTYLINK_APP_HEADSET_HEADSET_H_
#define KYTYLINK_APP_HEADSET_HEADSET_H_

#include "app/headset/handControls.h"
#include "app/headset/headsetFacts.h"
#include "app/headset/poses.h"
#include "app/headset/runtime.h"
#include "app/headset/trueRate.h"
#include "protocol/wishes.h"
#include "protocol/headsetState.h"

#include <array>
#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <utility>
#include <vector>

namespace KytyLink {

inline constexpr float PAGES_AWAY_M = 2.4f; // the pages hang so far ahead of the seat, unless a title is all around

// A session with the headset: whether it is worn, where the head is, when the next picture is due, and what goes into it.
class Headset {
public:
	Headset() = default;
	~Headset() { End(); }
	Headset(const Headset&)            = delete;
	Headset& operator=(const Headset&) = delete;

	// `gpu` was begun with the runtime's wish. After End, or when it is Lost, the runtime has to begin anew as well.
	bool Begin(const Runtime& runtime, const Gpu& gpu, Error& error);
	void End();

	[[nodiscard]] XrSession Session() const { return m_session; }

	enum class State : uint8_t {
		Rests, // no pictures are wanted: it was taken off, or it is not ready yet
		Runs,
		Over,  // the player has ended the app from within the headset
		Lost
	};
	// What the runtime has said since the last call. Not only while it runs.
	State Listen();

	// While it runs. Waits until it is time for the next picture. False: lost.
	bool Wait();
	// Then, each once: the beginning, and the layers from the farthest to the nearest. A picture that was waited for has to be ended.
	bool BeginPicture();
	bool EndPicture(std::span<const XrCompositionLayerBaseHeader* const> layers);

	// Of the picture that was waited for:
	[[nodiscard]] bool     Shows() const { return m_shows; } // somebody will see it
	[[nodiscard]] XrTime   Time() const { return m_time; }
	// Pictures in 1000 s, 0: not known yet. As the display runs, once that was measured, and what the runtime says about it.
	[[nodiscard]] uint32_t Rate() const;
	[[nodiscard]] uint32_t SaidRate() const { return m_said; }
	[[nodiscard]] uint64_t Missed() const { return m_missed; } // refreshes that were passed over since the program began

	// So many pictures the title gives in 1000 s; 0: no title is shown. The headset is asked for a rate of which that is a whole part, so that each picture
	// is seen equally long, and to spend no more than it takes. `works`: it has to be quick all the same. To be called with every picture: only a change is told.
	void                                 Pace(uint32_t title, bool works);
	[[nodiscard]] uint32_t               MostRate() const; // of those that can be asked for and are given; 0: it is not to be chosen
	[[nodiscard]] std::span<const float> Rates() const { return m_rates; }
	std::string                          TakeRateNews() { return std::exchange(m_rate_news, {}); } // for the report; empty: none

	// Where the player is and looks, and what the controllers do. Also while it rests: then it is not worn.
	HeadsetState Read(ControllersNow& controllers);
	// The buttons are for this app: false while the headset's own menu is open.
	[[nodiscard]] bool Focused() const { return m_focused; }
	// The player wants to look straight ahead from where the head is now, and has said so to the title. It counts with the next Read, or not at all: when that does not know where the head is.
	void Recentre() { m_to_head = true; }
	// The player has looked straight ahead anew. Once each time.
	// The player had the title in hand and has not now: the headset's own menu is open, or nobody wears it any more. After each Read, with what it says of that.
	bool          Covered(bool worn, uint64_t now_us);
	void          NewPlayer() { m_had_focus = false; } // nobody had it in hand yet. It lasts beyond End
	bool          TakeRecentred() { return std::exchange(m_recentred, false); }
	// Other controllers may be there, or look otherwise. Once each time.
	bool          TakeOtherHands() { return std::exchange(m_other_hands, false); }
	HandControls& Hands() { return m_controllers; }
	HeadsetFacts& Facts() { return m_facts; } // for the report
	[[nodiscard]] RoomSize Room() const { return m_room; } // as the headset's software has it now

	// While no title counts on the seat it goes after the player who sits down somewhere else, or who cannot see the pages any more. False at the beginning.
	void MayFollow(bool may) { m_may_follow = may; }
	// Where the player sits: everything is placed from here. The room's middle and forward at the head's height, if the pages can be seen from where the
	// player is, else that place and where the head looks; or what the player has chosen since.
	[[nodiscard]] XrSpace Seat() const { return m_seat != XR_NULL_HANDLE ? m_seat : m_local; }
	// What the title drew the eyes for, as layers: the pose from the seat that counted when it was told where the head is.
	XrSpace PlaceEyes(uint64_t state, const std::optional<Pose>& head, const Lenses& drawn_for, std::array<XrPosef, 2>& poses, std::array<XrFovf, 2>& views) const;
	[[nodiscard]] const Lenses& Glasses() const { return m_lenses; } // all 0: not known yet
	// Where the eyes are, from the seat, and what each sees. False: that is not known now.
	bool EyesFromSeat(std::array<XrView, 2>& eyes) const { return Eyes(eyes, Seat()); }

private:
	bool MakeSpace(XrReferenceSpaceType type, XrSpace& space) const;
	bool Eyes(std::array<XrView, 2>& eyes, XrSpace from) const;
	void SpaceChanges(const XrEventDataReferenceSpaceChangePending& change);
	void Sit(uint64_t now_us);
	bool HasMoved(const Pose& head, const Pose& seat, uint64_t now_us);
	void Changed(XrSessionState state);
	void AskRates();
	void AskRate(float rate);
	void AskAgain();
	void FollowRate();
	void LeaveOutTooHigh();
	void Tell(const std::string& news);
	void MeasureLenses();
	void AskRoom();

	static constexpr uint64_t LINGERS_US   = 1000000; // a short moment without pictures is not taking it off
	static constexpr uint64_t COVERS_US    = 300000;  // a runtime may take the controllers away for a picture or two, and nobody has opened anything
	static constexpr uint64_t SETTLES_US   = 2000000; // some runtimes say at the start that the player has recentred
	static constexpr uint64_t AGAIN_US     = 500000;  // and may say each time more than once that he has
	static constexpr uint64_t STILL_US     = 1500000; // whoever has kept still for so long has arrived
	static constexpr uint64_t AWAY_US      = 3000000; // and whoever has not seen the pages for so long does not know where they are
	static constexpr uint32_t MOST_REFUSED = 20;      // pictures in a row, and then it is taken for lost

	const Runtime* m_runtime     = nullptr;
	XrSession      m_session     = XR_NULL_HANDLE;
	XrSpace        m_head        = XR_NULL_HANDLE;
	XrSpace        m_local       = XR_NULL_HANDLE;
	XrSpace        m_stage       = XR_NULL_HANDLE; // the room; null: the runtime does not know it
	XrSpace        m_seat        = XR_NULL_HANDLE; // null: nobody has sat down yet
	XrSpace        m_seat_before = XR_NULL_HANDLE; // for the pictures that were drawn before
	uint64_t       m_seat_from   = 0;              // the first state that counts from m_seat
	uint64_t       m_sat_at      = 0;
	// The player has recentred in the headset's own software, which moves one of its two spaces: SteamVR the room, whose middle is then where the player was, a Quest the other one. Or in the title.
	enum class Move : uint8_t { No, ToLocal, ToRoom, ToHead };
	Move           m_move        = Move::No; // from
	XrTime         m_move_from   = 0;        // this time on
	uint32_t       m_looks       = 0;        // whether the player is at the room's middle, since a runtime said that it moves
	bool           m_jumped      = false;    // and it has
	bool           m_repeats     = false;    // or a runtime said so just before, too
	uint64_t       m_moved_at    = 0;        // by the headset's own software, the last time
	uint64_t       m_seen_at     = 0;        // since then it is worn and knows where the head is; 0: not now
	std::optional<Pose> m_in_room_before;    // where the head was in the room at the last Read
	bool           m_in_room     = false;    // m_seat is a place in the room, and goes with it
	bool           m_to_head     = false;    // Recentre
	bool           m_recentred   = false;
	bool           m_other_hands = false;
	bool           m_may_follow  = false;
	Vector3        m_still       = {};     // where the head is, but for a little, since
	uint64_t       m_still_at    = 0;      // 0: it was not seen yet
	uint64_t       m_unseen_at   = 0;      // since then the pages are out of sight; 0: they are not

	HandControls m_controllers;
	HeadsetFacts m_facts;
	RoomSize     m_room;
	bool         m_ask_room      = false; // how large it is, now, and
	XrTime       m_ask_room_from = 0;     // once more from this time on; 0: no
	State        m_state       = State::Rests;
	bool         m_focused     = false;
	bool         m_had_focus   = false; // once since NewPlayer: every session begins without it, also one after the software was lost
	uint64_t     m_away_at     = 0;     // since then the player cannot play; 0: he can, or nobody has yet
	bool         m_begun       = false; // a picture was
	uint32_t     m_refused_now = 0;     // in a row
	bool         m_present     = true;
	uint64_t     m_worn_at     = 0; // last
	uint64_t     m_number      = 0; // of the last state
	XrTime       m_time        = 0;
	bool         m_shows       = false;
	uint32_t     m_said        = 0;
	uint64_t     m_let_at      = 0; // when the last picture was let through; 0: there is none that counts
	TrueRate     m_true;
	uint32_t     m_told        = 0; // the rate that the news were about
	std::string  m_rate_news;
	uint64_t     m_missed      = 0;
	std::vector<float>      m_rates;     // that can be asked for, from the lowest
	float                   m_usual = 0; // what it had before anything was
	bool                    m_asked = false; // it has another one now
	float                   m_wanted = 0;    // what it was asked for last; 0: nothing yet
	bool                    m_twice  = false; // and once more, because it did not give it
	// These stay from one session to the next, as long as the runtime is the same.
	std::string             m_found_with;     // Runtime::Name
	uint32_t                m_held       = 0; // so fast ran the display when it was measured last; 0: as is said
	uint32_t                m_gives_most = 0; // and more it has not given though it was asked for it; 0: nothing is known
	std::optional<std::pair<uint32_t, bool>> m_paced; // for what it was asked the last time
	Lenses       m_lenses;
};

} // namespace KytyLink

#endif // KYTYLINK_APP_HEADSET_HEADSET_H_
