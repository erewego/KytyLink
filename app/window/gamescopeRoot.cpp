#include "app/window/gamescopeFocus.h"

#include <SDL3/SDL_loadso.h>
#include <SDL3/SDL_stdinc.h>
#include <xcb/xcb.h>
#include <xcb/xcbext.h>

#include <array>
#include <cstdlib>
#include <cstring>
#include <utility>

namespace KytyLink {

namespace {

// XCB and not Xlib, which ends the whole program when a server goes. Loaded when it is wanted, as SDL does it: the package needs nothing more for it.
#define KYTYLINK_XCB(Do)                                                                                                                                                           \
	Do(xcb_connect) Do(xcb_connection_has_error) Do(xcb_disconnect) Do(xcb_get_setup) Do(xcb_setup_roots_iterator) Do(xcb_intern_atom) Do(xcb_intern_atom_reply) Do(xcb_get_property)  \
	Do(xcb_get_property_reply) Do(xcb_poll_for_reply) Do(xcb_get_property_value) Do(xcb_get_property_value_length) Do(xcb_change_window_attributes) Do(xcb_poll_for_event) Do(xcb_flush)

struct Xcb {
#define KYTYLINK_MEMBER(name) decltype(&::name) name = nullptr;
	KYTYLINK_XCB(KYTYLINK_MEMBER)
#undef KYTYLINK_MEMBER

	bool Load(SDL_SharedObject* from) {
		bool all = from != nullptr;
#define KYTYLINK_LOAD(name) all = all && (name = reinterpret_cast<decltype(name)>(SDL_LoadFunction(from, #name))) != nullptr;
		KYTYLINK_XCB(KYTYLINK_LOAD)
#undef KYTYLINK_LOAD
		return all;
	}
};

enum class Said : uint8_t { InputApp, ShownApp, Window, Display, Server, Count };
constexpr std::array<const char*, static_cast<size_t>(Said::Count)> NAMES = {"GAMESCOPE_FOCUSED_APP", "GAMESCOPE_FOCUSED_APP_GFX", "GAMESCOPE_FOCUSED_WINDOW", "GAMESCOPE_FOCUS_DISPLAY",
                                                                             "GAMESCOPE_XWAYLAND_SERVER_ID"};

constexpr uint32_t MOST_WORDS = 4; // of 32 bits, of one of them

class XcbRoot final: public GamescopeRoot {
public:
	~XcbRoot() override {
		if (m_to != nullptr) {
			m_x.xcb_disconnect(m_to);
		}
		SDL_UnloadObject(m_library);
	}
	// Whether this server is gamescope's first one.
	bool Begin(const char* display) {
		m_library = SDL_LoadObject("libxcb.so.1");
		if (!m_x.Load(m_library)) {
			return false;
		}
		m_to = m_x.xcb_connect(display, nullptr); // (never null)
		if (m_x.xcb_connection_has_error(m_to) != 0) {
			return false;
		}
		const auto screens = m_x.xcb_setup_roots_iterator(m_x.xcb_get_setup(m_to));
		if (screens.rem == 0) {
			return false;
		}
		m_root = screens.data->root;
		std::array<xcb_intern_atom_cookie_t, NAMES.size()> asked;
		for (size_t i = 0; i < NAMES.size(); i++) {
			asked[i] = m_x.xcb_intern_atom(m_to, 0, static_cast<uint16_t>(std::strlen(NAMES[i])), NAMES[i]);
		}
		for (size_t i = 0; i < NAMES.size(); i++) {
			auto* const reply = m_x.xcb_intern_atom_reply(m_to, asked[i], nullptr);
			m_names[i]        = reply != nullptr ? reply->atom : xcb_atom_t {XCB_ATOM_NONE};
			std::free(reply);
		}
		std::array<uint32_t, MOST_WORDS> words;
		if (Take(m_x.xcb_get_property_reply(m_to, Ask(Said::Server), nullptr), words) != 1 || words[0] != 0) {
			return false;
		}
		const uint32_t wants = XCB_EVENT_MASK_PROPERTY_CHANGE;
		m_x.xcb_change_window_attributes(m_to, m_root, XCB_CW_EVENT_MASK, &wants);
		m_x.xcb_flush(m_to);
		return true;
	}
	bool Read(GamescopeSays& says) override {
		for (xcb_generic_event_t* e = nullptr; (e = m_x.xcb_poll_for_event(m_to)) != nullptr;) {
			if ((e->response_type & 0x7f) == XCB_PROPERTY_NOTIFY) {
				const xcb_atom_t which = reinterpret_cast<const xcb_property_notify_event_t*>(e)->atom;
				for (const xcb_atom_t name: m_names) {
					m_changed = m_changed || name == which;
				}
			}
			std::free(e);
		}
		// (gamescope writes them again several times a second, mostly as they were. Steam's own pages are drawn through the same server: so nobody waits for it here, and the answers count when all are there.)
		if (m_came == m_asked.size() && std::exchange(m_changed, false)) {
			for (size_t i = 0; i < m_asked.size(); i++) {
				m_asked[i] = Ask(static_cast<Said>(i));
			}
			m_words = {};
			m_came  = 0;
			m_x.xcb_flush(m_to);
		}
		const size_t came = m_came;
		for (void* reply = nullptr; m_came < m_asked.size() && m_x.xcb_poll_for_reply(m_to, m_asked[m_came].sequence, &reply, nullptr) != 0; reply = nullptr) {
			Take(static_cast<xcb_get_property_reply_t*>(reply), m_words[m_came++]);
		}
		if (came != m_asked.size() && m_came == m_asked.size()) {
			const auto one = [this](Said what) { return m_words[static_cast<size_t>(what)][0]; };
			says.input_app = one(Said::InputApp);
			says.shown_app = one(Said::ShownApp);
			says.window    = one(Said::Window);
			// (It hands over its text as if it were an array of long: only the first four letters of every eight get here, and behind the end is whatever lay there. ":0" to ":999" are whole.)
			std::array<char, 5> text = {};
			std::memcpy(text.data(), m_words[static_cast<size_t>(Said::Display)].data(), 4);
			says.display = text.data();
		}
		return m_x.xcb_connection_has_error(m_to) == 0;
	}

private:
	xcb_get_property_cookie_t Ask(Said what) { return m_x.xcb_get_property(m_to, 0, m_root, m_names[static_cast<size_t>(what)], XCB_ATOM_CARDINAL, 0, MOST_WORDS); }
	// How many it has; the others stay as they are. The reply is gone then.
	uint32_t Take(xcb_get_property_reply_t* reply, std::array<uint32_t, MOST_WORDS>& words) {
		const uint32_t count = reply != nullptr && reply->format == 32 ? static_cast<uint32_t>(m_x.xcb_get_property_value_length(reply)) / 4 : 0;
		if (count != 0) {
			std::memcpy(words.data(), m_x.xcb_get_property_value(reply), size_t {count} * 4);
		}
		std::free(reply);
		return count;
	}

	Xcb                                  m_x;
	SDL_SharedObject*                    m_library = nullptr;
	xcb_connection_t*                    m_to      = nullptr;
	xcb_window_t                         m_root    = 0;
	std::array<xcb_atom_t, NAMES.size()> m_names   = {};
	bool                                 m_changed = true;
	std::array<xcb_get_property_cookie_t, 4>            m_asked = {}; // for the first of them,
	std::array<std::array<uint32_t, MOST_WORDS>, 4>     m_words = {}; // what they are,
	size_t                                              m_came  = 4;  // and how many answers are there
};

} // namespace

// Nothing tells a program where the first one is, but each of them has its number on it. gamescope starts the first one first, so its display is not behind the app's.
std::unique_ptr<GamescopeRoot> FindGamescopeRoot(const std::string& display) {
	if (display.size() < 2 || display[0] != ':') {
		return nullptr;
	}
	for (long at = std::strtol(display.c_str() + 1, nullptr, 10); at >= 0; at--) {
		auto root = std::make_unique<XcbRoot>();
		if (root->Begin((":" + std::to_string(at)).c_str())) {
			return root;
		}
	}
	return nullptr;
}

} // namespace KytyLink
