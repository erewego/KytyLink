#include "app/window/pagesData.h"

#include "app/window/options.h"

#include <algorithm>

namespace KytyLink {

namespace {
constexpr const char* TITLE = "Game";
} // namespace

PagesData::PagesData(Session& session, const SessionSecret& secret): m_session(session), m_secret(secret) {
	m_state.titles       = {{.id = TITLE, .name = TITLE}};
	m_state.titles_known = true;
	m_state.may_start    = false;
	m_state.has_service  = false;
	m_state.sound_moves  = false; // the protocol has no word for it yet
}

std::string PagesData::AddBox(const std::string& address) {
	Address at;
	if (!ReadHost(address, at)) {
		return {};
	}
	const std::string id = AddressText(at).data();
	if (std::ranges::find(m_state.systems, id, &SystemInfo::id) == m_state.systems.end()) {
		if (m_state.systems.size() == MOST_BOXES) {
			const auto oldest = m_state.systems.front().id == m_state.system ? 1 : 0;
			m_state.systems.erase(m_state.systems.begin() + oldest);
			m_addresses.erase(m_addresses.begin() + oldest);
		}
		m_state.systems.push_back({.id = id, .name = id, .paired = true, .here = true, .used_by = {}, .address = id});
		m_addresses.push_back(at);
	}
	return id;
}

void PagesData::Follow(const SessionStatus& status, const PlayerCan& can, uint64_t now_us) {
	m_can           = can;
	const bool now  = status.link == LinkStep::Connected;
	m_worked_at     = now ? now_us : status.link == LinkStep::None ? 0 : m_worked_at;
	const bool link = now || (m_worked_at != 0 && now_us < m_worked_at + PATIENCE_US);
	m_state.link    = link ? LinkStep::Connected : status.link;
	m_state.step    = !link ? TitleStep::None : status.picture ? TitleStep::Running : TitleStep::Loading;
	m_state.title   = link ? TITLE : "";
	m_state.figures = status.figures;
	m_state.figures.asked = m_asked; // the session's is the screen's size when it is automatic, and that is nobody's wish
	m_state.problem = status.problem != Problem::None ? status.problem : m_not_found;
	m_state.problem_note = status.note.data();
	// Until there is a picture the pages say that it loads: else the window would only be black.
	m_state.show = m_state.step == TitleStep::Loading ? Show::Pages : m_show;
}

void PagesData::FindAt(const std::string& address) {
	// (Whether somebody is there shows when the player picks it.)
	m_not_found = AddBox(address).empty() ? Problem::NotFound : Problem::None;
}

void PagesData::Connect(const std::string& box) {
	const auto at = std::ranges::find(m_state.systems, box, &SystemInfo::id);
	if (at == m_state.systems.end()) {
		return;
	}
	PlayerCan can = m_can;
	m_asked       = m_state.settings.picture;
	if (m_asked.width != 0) {
		can.width  = m_asked.width;
		can.height = m_asked.height;
	}
	m_state.system  = box;
	m_state.link    = LinkStep::Connecting; // (the pages may look before the next Follow)
	m_state.problem = Problem::None;
	m_not_found     = Problem::None;
	m_worked_at     = 0;
	m_show          = Show::Nothing;
	m_session.Connect(m_addresses[static_cast<size_t>(at - m_state.systems.begin())], m_secret, can);
}

void PagesData::Disconnect() {
	m_worked_at = 0;
	m_session.Disconnect();
}

void PagesData::Unpair(const std::string& box) {
	const auto at = std::ranges::find(m_state.systems, box, &SystemInfo::id);
	if (at == m_state.systems.end()) {
		return;
	}
	if (box == m_state.system) {
		Disconnect();
		m_state.system.clear();
	}
	m_addresses.erase(m_addresses.begin() + (at - m_state.systems.begin()));
	m_state.systems.erase(at);
}

void PagesData::DismissProblem() {
	m_state.problem = Problem::None;
	m_not_found     = Problem::None;
	m_session.Disconnect(); // there is no connection any more, and with this its problem goes
}

void PagesData::Continue() {
	m_show = Show::Nothing;
	// Another size counts from the next connection on, so that is made anew. Here and not at once: the player goes through several sizes to get to one.
	if (m_state.link != LinkStep::None && m_state.settings.picture != m_asked) {
		Connect(std::string(m_state.system));
	}
}

} // namespace KytyLink
