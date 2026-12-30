#ifndef KYTYLINK_APP_HEADSET_HANDMODELS_H_
#define KYTYLINK_APP_HEADSET_HANDMODELS_H_

#include "app/headset/controllersNow.h"
#include "app/headset/handModel.h"
#include "app/headset/runtime.h"
#include "protocol/room.h"
#include "session/thread.h"

#include <array>
#include <cstdint>
#include <deque>
#include <memory>
#include <mutex>
#include <span>
#include <string>
#include <utility>
#include <vector>

namespace KytyLink {

// What the controllers look like and where all their parts are: the headset's own models, or the app's plain shape where it has none.
//
// The headset hands a model out as a file, which takes its time: a thread fetches and reads it, and is there only as long as there is one to be read. All else is the drawing thread's. Nothing is asked for
// before Follow is called, which is to be done only while controllers are to be seen.
class HandModels {
public:
	enum class Wish : uint8_t { Own, Plain }; // the headset's, or always the app's
	void Begin(const Runtime& runtime, XrSession session, Wish wish);
	void End(); // before the session does. It waits for what the thread has begun

	// Other controllers may be there now, or look otherwise.
	void Others() { m_others = true; }
	// For the picture at `time`.
	void Follow(const ControllersNow& now, XrSpace seat, XrTime time, uint64_t now_us);

	struct Placed {
		std::shared_ptr<const HandModel> model;
		size_t                           hand = LEFT;
		std::vector<Matrix>              places; // of its joints, from the seat
		std::vector<uint8_t>             hidden;
	};
	[[nodiscard]] std::span<const Placed> All() const { return std::span(m_placed).first(m_count); }
	enum class Hand : uint8_t {
		Away,  // it is off, or the headset does not see where it is
		Waits, // its model is on its way
		Seen
	};
	[[nodiscard]] Hand Of(size_t hand) const { return m_hands[hand]; }

	// Lines for the report since the last call: what each hand looks like, and why.
	std::vector<std::string> TakeNews() { return std::exchange(m_news, {}); }

	static constexpr uint64_t PATIENCE_US = 1000000; // so long nothing is seen where a model is awaited, and then the plain shape
	static constexpr size_t   MOST_MODELS = 4;       // that are kept, seen or not

private:
	using Key = std::array<uint8_t, XR_UUID_SIZE_EXT>; // by which the headset names a file

	struct Entry { // a controller of the headset's list
		uint64_t                         id      = 0; // XrRenderModelIdEXT, or the hand
		int                              hand    = -1; // not known
		bool                             pending = false;
		bool                             twice   = false; // the headset has said meanwhile that there may be another one
		bool                             gone    = false;
		std::shared_ptr<const HandModel> model;
		std::string                      why; // there is none
		Key                              key       = {};
		uint32_t                         took_ms   = 0;
		XrRenderModelEXT                 handle    = XR_NULL_HANDLE;
		XrSpace                          space     = XR_NULL_HANDLE;
		uint32_t                         nodes     = 0;
		uint64_t                         again_at  = 0; // when it is asked for once more; 0: not
		uint64_t                         again_in  = 0;
	};
	struct Job {
		uint64_t id   = 0;
		XrPath   path = XR_NULL_PATH;
	};
	struct Done {
		uint64_t                         id     = 0;
		XrRenderModelEXT                 handle = XR_NULL_HANDLE;
		uint32_t                         nodes  = 0;
		Key                              key    = {};
		std::shared_ptr<const HandModel> model;
		std::string                      why;
		bool                             later = false; // it may have one after all
		uint32_t                         took_ms = 0;
	};

	// The thread's:
	void Run();
	void LoadMoving(const Job& job, Done& done);
	void LoadWhole(const Job& job, Done& done);
	bool Fetch(XrRenderModelAssetEXT asset, std::vector<std::string>& names, uint32_t nodes, Done& done);
	bool Known(Done& done);
	void Understand(size_t bytes, std::span<const std::string> names, Done& done);
	[[nodiscard]] std::string Failed(const char* call, XrResult result) const;

	void Load(Entry& entry);
	void TakeDone(uint64_t now_us);
	void Ask(const ControllersNow& now, uint64_t now_us);
	void AskMoving(uint64_t now_us);
	void FindHand(Entry& entry) const;
	void Drop(Entry& entry);
	bool Place(Entry& entry, const ControllersNow& now, XrSpace seat, XrTime time);
	void PlacePlain(size_t hand, const ControllersNow::Hand& now);
	Placed& Next(size_t hand, const std::shared_ptr<const HandModel>& model);
	void Say(size_t hand, const std::string& text);
	[[nodiscard]] std::string WhyPlain(size_t hand) const;
	[[nodiscard]] bool        HasModel(size_t hand) const;
	[[nodiscard]] bool        MayCome(size_t hand) const;

	const Runtime*                m_runtime = nullptr;
	XrSession                     m_session = XR_NULL_HANDLE;
	Runtime::Models               m_way     = Runtime::Models::None;
	std::string                   m_none;       // why the headset is not asked
	std::array<XrPath, 2>         m_paths = {}; // of the hands
	std::array<XrPath, 2>         m_files = {}; // of XR_FB_render_model
	std::vector<Entry>            m_entries;
	std::shared_ptr<const HandModel> m_plain;
	bool                          m_others  = true;
	uint64_t                      m_list_at = 0; // when the list is looked at again
	std::string                   m_list_why;
	std::array<uint64_t, 2>       m_since   = {}; // that hand is there without a model; 0: it is not
	std::array<Hand, 2>           m_hands   = {};
	std::vector<Placed>           m_placed;
	size_t                        m_count = 0;
	std::vector<Movement>         m_moved;
	std::vector<XrRenderModelNodeStateEXT> m_states;
	std::array<std::string, 2>    m_said;
	std::vector<std::string>      m_news;

	Thread           m_thread;
	std::mutex       m_lock; // for these four
	std::deque<Job>  m_jobs;
	std::deque<Done> m_done;
	bool             m_works = false;
	bool             m_stop  = false;
	// The thread's own, and nobody's while there is none:
	std::vector<std::pair<Key, std::shared_ptr<const HandModel>>> m_known; // the one that was asked for last is the last
	Room<uint8_t>                                                 m_file;
};

} // namespace KytyLink

#endif // KYTYLINK_APP_HEADSET_HANDMODELS_H_
