#include "app/window/pagesData.h"

#include "app/window/options.h"

#include <algorithm>

namespace KytyLink {

namespace {
constexpr const char* TITLE = "Game";
} // namespace

PagesData::PagesData(Session& session, SystemList& systems): PagesData(session) {
	m_systems        = &systems;
	m_state.may_pair = true;
}

PagesData::PagesData(Session& session, const SessionSecret& secret): PagesData(session) {
	m_secret = &secret;
}

PagesData::PagesData(Session& session): m_session(session) {
	m_state.titles       = {{.id = TITLE, .name = TITLE}};
	m_state.titles_known = true;
	m_state.may_start    = false;
	m_state.has_service  = false;
	m_state.may_pair     = false;
	m_state.sound_moves  = false; // the protocol has no word for it yet
}

std::string PagesData::AddSystem(const std::string& address) {
	Address at;
	if (!ReadHost(address, at)) {
		return {};
	}
	if (m_systems != nullptr) {
		return m_systems->FindAt(at);
	}
	const std::string id = AddressText(at).data();
	if (std::ranges::find(m_state.systems, id, &SystemInfo::id) == m_state.systems.end()) {
		if (m_state.systems.size() == MOST_SYSTEMS) {
			const auto oldest = m_state.systems.front().id == m_state.system ? 1 : 0;
			m_state.systems.erase(m_state.systems.begin() + oldest);
			m_addresses.erase(m_addresses.begin() + oldest);
		}
		const std::string shown = ShortAddressText(at).data();
		m_state.systems.push_back({.id = id, .name = shown, .paired = true, .here = true, .used_by = {}, .address = shown});
		m_addresses.push_back(at);
	}
	return id;
}

void PagesData::Follow(const SessionStatus& status, const PlayerCan& can, uint64_t now_us) {
	m_can              = can;
	m_state.screen_hdr = can.hdr;
	if (const bool hdr = can.hdr && m_state.settings.hdr; hdr != m_hdr && status.link != LinkStep::None) { // another screen, or another wish of the player's
		m_hdr = hdr;
		m_session.Hdr(hdr);
	}
	const bool now  = status.link == LinkStep::Connected;
	m_worked_at     = now ? now_us : status.link == LinkStep::None ? 0 : m_worked_at;
	const bool link = now || (m_worked_at != 0 && now_us < m_worked_at + PATIENCE_US);
	m_state.link    = link ? LinkStep::Connected : status.link;
	m_state.step    = !link ? TitleStep::None : status.picture ? TitleStep::Running : TitleStep::Loading;
	m_state.title   = link ? TITLE : "";
	m_state.figures = status.figures;
	m_state.figures.asked = m_asked; // the session's is the screen's size when it is automatic, and that is nobody's wish
	Problem problem       = status.problem;
	if (m_systems != nullptr) {
		if (problem == Problem::OtherKey || problem == Problem::Unpaired) {
			m_refused = m_refused != Problem::None ? m_refused : m_systems->Refused(m_state.system, m_at, problem);
			problem   = m_refused;
		}
		if (auto trouble = m_systems->Follow(m_state); trouble.problem != Problem::None) {
			m_trouble = std::move(trouble);
		}
		if (now && !m_kept) {
			m_systems->Worked(m_state.system, m_at);
		}
		m_kept = now;
	}
	m_state.problem      = problem != Problem::None ? problem : m_trouble.problem;
	m_state.problem_note = problem != Problem::None ? status.note.data() : m_trouble.note;
	// Until there is a picture the pages say that it loads: else the window would only be black.
	m_state.show = m_state.step == TitleStep::Loading ? Show::Pages : m_show;
}

void PagesData::FindAt(const std::string& address) {
	// (Whether somebody is there shows when the player picks it.)
	m_trouble = {AddSystem(address).empty() ? Problem::NotFound : Problem::None, {}};
}

void PagesData::AskForCode(const std::string& system) {
	if (m_systems == nullptr) {
		return;
	}
	m_trouble           = {};
	m_state.pairing     = PairingStep::None; // (the pages may look before the next Follow)
	m_state.wrong_codes = 0;
	m_systems->AskForCode(system);
	if (m_state.link == LinkStep::None) {
		m_state.system = system; // what may be said now is about this one
	}
}

void PagesData::SendCode(const std::string& code) {
	if (m_systems != nullptr) {
		m_systems->SendCode(code);
		m_state.pairing = PairingStep::Checking;
	}
}

void PagesData::StopPairing() {
	if (m_systems != nullptr) {
		m_systems->StopPairing();
	}
}

void PagesData::Connect(const std::string& system) {
	Connect(system, false);
}

void PagesData::Connect(const std::string& system, bool again) {
	if (m_systems != nullptr) {
		Address      at;
		Introduction by;
		if (m_systems->WayTo(system, at, by)) {
			Connect(system, at, by, again);
		} else if (!again) {
			AskForCode(system); // once more: it is what the player wanted of one that is not paired
		}
		return;
	}
	const auto at = std::ranges::find(m_state.systems, system, &SystemInfo::id);
	if (at != m_state.systems.end()) {
		Connect(system, m_addresses[static_cast<size_t>(at - m_state.systems.begin())], *m_secret, again);
	}
}

void PagesData::Connect(const std::string& system, const Address& at, const Introduction& by, bool again) {
	PlayerCan can = m_can;
	can.hdr = m_hdr = m_can.hdr && m_state.settings.hdr;
	m_asked       = m_state.settings.picture;
	if (m_asked.width != 0) {
		can.width  = m_asked.width;
		can.height = m_asked.height;
	}
	m_state.system  = system;
	m_state.link    = LinkStep::Connecting; // (the pages may look before the next Follow)
	m_state.problem = Problem::None;
	m_trouble       = {};
	m_worked_at     = 0;
	m_show          = Show::Nothing;
	m_at            = at;
	m_kept          = false;
	m_refused       = Problem::None;
	m_session.Connect(at, by, can, again);
}

void PagesData::Disconnect() {
	m_worked_at = 0;
	m_session.Disconnect();
}

void PagesData::Rest() {
	if (m_systems != nullptr) {
		m_systems->Rest(true);
	}
	if (m_state.link != LinkStep::None) {
		m_rested = m_state.system;
		Disconnect();
	}
}

void PagesData::WakeUp() {
	if (m_systems != nullptr) {
		m_systems->Rest(false);
	}
	if (const std::string system = std::exchange(m_rested, {}); !system.empty()) {
		Connect(system, true);
	}
}

void PagesData::Unpair(const std::string& system) {
	const auto at = std::ranges::find(m_state.systems, system, &SystemInfo::id);
	if (at == m_state.systems.end()) {
		return;
	}
	if (system == m_state.system) {
		Disconnect();
		m_state.system.clear();
	}
	if (m_systems != nullptr) {
		m_systems->Unpair(system); // the list follows
		return;
	}
	m_addresses.erase(m_addresses.begin() + (at - m_state.systems.begin()));
	m_state.systems.erase(at);
}

void PagesData::DismissProblem() {
	m_state.problem = Problem::None;
	m_trouble       = {};
	if (m_state.link == LinkStep::None) {
		m_session.Disconnect(); // there is no connection any more, and with this its problem goes
	}
}

void PagesData::Continue() {
	m_show = Show::Nothing;
	// Another size counts from the next connection on, so that is made anew. Here and not at once: the player goes through several sizes to get to one.
	if (m_state.link != LinkStep::None && m_state.settings.picture != m_asked) {
		Connect(std::string(m_state.system));
	}
}

} // namespace KytyLink
