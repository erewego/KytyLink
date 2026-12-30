#ifndef KYTYLINK_SESSION_APPLIBRARY_H_
#define KYTYLINK_SESSION_APPLIBRARY_H_

#include "app/library.h"
#include "session/keptArt.h"
#include "session/line.h"
#include "session/meeting.h"
#include "session/thread.h"

#include <atomic>
#include <condition_variable>
#include <cstddef>
#include <cstdint>
#include <deque>
#include <filesystem>
#include <memory>
#include <mutex>
#include <optional>
#include <span>
#include <vector>

namespace KytyLink {

// The app's end of the library (app/library.h says what it is to the app, docs/SERVICE.md the rules).
//
// Of pictures only so many are on their way at once that the one the player looks at never waits for long; which of the others is next is decided when its turn comes. What nobody has
// asked for in the last second is forgotten, but a picture that has come is kept on the disk all the same.
class AppLibrary final: public TitleLibrary {
public:
	static constexpr size_t   MOST_ON_WAY    = 4;                 // pictures that were asked for and are not here; a host keeps 16
	static constexpr uint64_t FORGET_US      = 1000000;           // a picture that was not asked for since then
	static constexpr size_t   MOST_READY     = size_t {48} << 20u; // bytes of pictures that are unpacked and were not taken yet

	AppLibrary();
	~AppLibrary() override; // as Disconnect, and waits for its threads: some hundred ms, two seconds when it is just looking for a host
	AppLibrary(const AppLibrary&)            = delete;
	AppLibrary& operator=(const AppLibrary&) = delete;

	void                           Connect(const Address& to, const Introduction& by, const std::filesystem::path& kept, bool again = false) override;
	void                           Disconnect() override;
	void                           Stay(bool while_a_title_is_seen) override;
	const LibraryStatus&           Status() override;
	const std::vector<TitleFacts>& Titles() override { return m_shown_titles; }
	bool                           Start(const TitleId& title, PlayOn on, uint32_t ends) override;
	bool                           CloseTitle(uint32_t run, bool outside) override;
	bool                           Picture(const TitleId& title, ArtKind kind, int width, int height, TitlePicture& picture) override;
	bool                           Lacks(const TitleId& title, ArtKind kind, int width, int height) override;
	void                           Forget(const std::filesystem::path& kept, const PublicKey& system) override;

	// For a log and for tests. The window's thread.
	Error    LastError();
	uint32_t Asked(); // pictures that the system was asked for since the start

private:
	struct Target {
		uint32_t              number = 0; // of the call of Connect
		Address               to;
		Introduction          by;
		std::filesystem::path kept; // this system's; empty: none
		bool                  again = false;
	};
	// How one try ended.
	struct Outcome {
		bool                 final   = false; // trying again is of no use
		bool                 missing = false; // there is no service, but somebody who knows this device
		bool                 ran     = false; // Now has come
		uint64_t             ran_us  = 0;
		Problem              problem = Problem::NotFound;
		std::array<char, 128> note   = {};
	};
	enum class Step : uint8_t {
		New,     // is to be looked for on the disk
		Asks,    // it is not there
		OnWay,   // the system was asked, or its bytes are here and not unpacked yet
		Works,   // the pictures' thread has it
		Ready,
		None,    // there is no such picture, or it is of no use
		Later    // not while a title runs
	};
	struct Wish {
		ArtName      name;
		Step         step     = Step::New;
		uint64_t     asked_us = 0; // by the window, last
		TitlePicture picture;      // when Ready
	};
	struct OnWay {
		uint32_t number = 0;
		ArtName  name;
	};
	struct Come { // whole, from the network
		uint32_t             target = 0;
		ArtName              name;      // with the stamp that it came with,
		uint64_t             asked = 0; // and the one that it was asked for by
		PictureSize          size;      // as the host has said it
		std::vector<uint8_t> bytes;
	};
	struct Say { // by the window, to be sent
		std::optional<StartAsk> start;
		std::optional<CloseAsk> close;
	};

	// The connection's thread.
	void               Run();
	void               Pursue(const Target& target);
	Outcome            Try(const Target& target);
	Outcome            Talk(const Target& target, Line& line, bool& there);
	bool               Heard(const Target& target, std::span<const uint8_t> message); // false: that cannot be
	bool               HeardArt(const Target& target, const ArtHead& head);
	bool               HeardPiece(const Target& target, const ArtPiece& piece);
	bool               SayAll(Line& line);
	bool               AskForArt(Line& line);
	void               ListMayBeWhole(const Target& target);
	void               TakeTitle(const Target& target, const TitleFacts& facts);
	void               TakeNow(const Target& target, const SystemNow& now, bool first); // `first`: on this connection
	[[nodiscard]] bool Is(const Target& target) const { return m_number == target.number; }
	void               Note(const Error& error);
	template <typename Change>
	void Tell(uint32_t number, Change change);

	void RunArt(); // the pictures' thread

	[[nodiscard]] std::optional<ArtName> NameOfArt(const TitleId& title, ArtKind kind, int width, int height) const; // the window's; none: the title has no such picture

	// With the lock.
	Wish*              Find(const ArtName& name);
	Wish*              Next(Step step, uint64_t now_us); // the one whose turn it is
	void               Sweep(uint64_t now_us);
	void               Set(const ArtName& name, Step step, TitlePicture* picture = nullptr);
	[[nodiscard]] bool IsRoom() const;
	bool               Send(Say say);
	void               ListIs(std::vector<TitleFacts> titles);

	const AppInstance     m_instance;
	Thread                m_line_thread;
	Thread                m_art_thread;
	std::atomic<uint32_t> m_number {0}; // of the newest wish: Connect and Disconnect count on

	std::mutex              m_mutex; // for all below, but where it says whose it is
	std::condition_variable m_changed;
	std::condition_variable m_art_changed;
	bool                    m_running = false;
	bool                    m_wanted  = false;
	bool                    m_stay    = false;
	bool                    m_over    = false; // the pictures' thread ends
	Target                  m_target;
	LibraryStatus           m_status;
	std::vector<TitleFacts> m_titles;
	uint32_t                m_lists = 0; // that were whole since the start: LibraryStatus::titles
	std::vector<Say>        m_says;
	uint32_t                m_question = 0; // of the last Start or CloseTitle
	Error                   m_error;
	std::vector<Wish>       m_wishes;
	TitleId                 m_focus = {}; // the title whose background was asked for last: that is the one the player looks at
	std::deque<Come>        m_come;
	uint32_t                m_asked = 0;
	std::vector<std::filesystem::path> m_forget;

	// The window's.
	LibraryStatus           m_shown;
	std::vector<TitleFacts> m_shown_titles;
	std::vector<size_t>     m_shown_order; // of these, by their ids

	// The connection's thread.
	std::vector<uint8_t> m_out;
	uint32_t             m_list      = 0; // the whole one's number; 0: none on this connection
	LibraryHead          m_next_head = {}; // of the one that is on its way
	std::vector<TitleFacts> m_next;
	std::deque<OnWay>    m_on_way; // in the order in which they were asked for
	std::optional<ArtHead> m_head; // of the first of them, when its bytes are coming
	std::vector<uint8_t> m_bytes;

	KeptArt m_kept; // the pictures' thread
};

} // namespace KytyLink

#endif // KYTYLINK_SESSION_APPLIBRARY_H_
