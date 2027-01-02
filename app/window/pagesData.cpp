#include "app/window/pagesData.h"

#include "app/ui/sizes.h"
#include "app/window/options.h"

#include <algorithm>
#include <cmath>
#include <cstdlib>

namespace KytyLink {

namespace {

constexpr const char* TITLE = "Game"; // the one that runs, when nobody tells its name

TitleStep StepOf(RunStep step) {
	switch (step) {
		case RunStep::Nothing: return TitleStep::None;
		case RunStep::Starting: return TitleStep::Starting;
		case RunStep::Loading: return TitleStep::Loading;
		case RunStep::Running: return TitleStep::Running;
		case RunStep::Closing: return TitleStep::Closing;
		case RunStep::NoAnswer: return TitleStep::NoAnswer;
	}
	return TitleStep::Loading;
}

SecondPlace SecondOf(PlaceTwo second) {
	switch (second) {
		case PlaceTwo::NotOffered: break;
		case PlaceTwo::Free: return SecondPlace::Free;
		case PlaceTwo::Taken: return SecondPlace::Taken;
		case PlaceTwo::InVr: return SecondPlace::VrGame;
	}
	return SecondPlace::None;
}

// Why not, in the host's own words if it has any.
std::string WordsOf(const RunReply& reply) {
	if (reply.text[0] != '\0') {
		return reply.text.data();
	}
	switch (reply.what) {
		case RunAnswer::Accepted: break;
		case RunAnswer::NotAllowed: return "Not allowed";
		case RunAnswer::NotListed: return "Not listed";
		case RunAnswer::OtherRun: return "Another game runs";
		case RunAnswer::NotYet: return "Not yet";
		case RunAnswer::NoFiles: return "Files missing";
		case RunAnswer::NoScreen: return "Nobody signed in";
		case RunAnswer::Failed: break;
	}
	return {};
}

ArtKind KindOf(Art kind) {
	switch (kind) {
		case Art::Icon: return ArtKind::Icon;
		case Art::Background: return ArtKind::Background;
		case Art::Logo: return ArtKind::Logo;
		case Art::Start: return ArtKind::Start;
	}
	return ArtKind::Icon;
}

TitleId IdOf(const std::string& title) {
	TitleId id = {};
	std::copy_n(title.begin(), std::min(title.size(), id.size() - 1), id.begin());
	return title.size() < id.size() && IsTitleId(id) ? id : TitleId {};
}

uint32_t NewestOf(const SystemNow& now) {
	return std::max(now.run, now.last ? now.last->run : 0);
}

} // namespace

PagesData::PagesData(Session& session, TitleLibrary& library, SystemList& systems, const std::filesystem::path& art): PagesData(session, library) {
	m_systems        = &systems;
	m_art            = art;
	m_state.may_pair = true;
}

PagesData::PagesData(Session& session, TitleLibrary& library, const SessionSecret& secret): PagesData(session, library) {
	m_secret = &secret;
}

PagesData::PagesData(Session& session, TitleLibrary& library): m_session(session), m_library(library) {
	m_state.version      = KYTYLINK_VERSION;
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

void PagesData::Follow(const SessionStatus& told, const PlayerCan& can, uint64_t now_us) {
	SessionStatus        status  = told; // what is done here is in it at once
	m_now_us                     = now_us;
	const LibraryStatus& library = m_library.Status();
	m_can                        = can;
	m_state.screen_hdr           = can.hdr;
	m_state.screen_rate          = can.rate;
	// What the TV shows is the system's setting: it counts as often as it says it, and in between what the player chooses here. A choice goes first: the system answers it, and may just have said something else.
	const uint32_t said   = status.link == LinkStep::Connected ? status.tv_said : 0;
	const TvShows  chosen = m_state.settings.tv == TvPicture::OneEye ? TvShows::OneEye : m_state.settings.tv == TvPicture::BothEyes ? TvShows::BothEyes : TvShows::Black;
	if (said != 0 && m_tv != TvShows::NotSaid && m_tv != chosen) { // (the TV is none of the headset's: also while the window has the pages)
		m_tv           = chosen;
		PlayerCan once = m_said;
		once.tv        = chosen;
		m_session.Wish(once);
	} else if (said != m_tv_said || said == 0) {
		m_tv                = said != 0 ? status.tv : TvShows::NotSaid;
		m_state.settings.tv = m_tv == TvShows::BothEyes ? TvPicture::BothEyes : m_tv == TvShows::Black ? TvPicture::Off : TvPicture::OneEye;
	}
	m_tv_said = said;
	// (A headset may say another rate with each refresh, by a hair. That its display is a slower one than it had said turns out later.)
	const auto other_rate = [this](uint32_t rate) { return m_state.headset ? std::max(rate, m_said.rate) - std::min(rate, m_said.rate) > m_said.rate / 50 : rate != m_said.rate; };
	// (While the window has the pages, what the host was told of the headset stays: the title goes on in there.)
	const bool other_screen = m_may_headset && status.link == LinkStep::Connected && status.headset != m_state.headset;
	if (const PlayerCan wish = Wish(); status.link != LinkStep::None && !other_screen && (wish.hdr != m_said.hdr || wish.full_colour != m_said.full_colour || other_rate(wish.rate) || wish.ceiling_kbit != m_said.ceiling_kbit || wish.look != m_said.look || wish.light != m_said.light || wish.player != m_said.player || wish.fine != m_said.fine || wish.due_times != m_said.due_times || wish.choice != m_said.choice || wish.room != m_said.room)) {
		m_said = wish; // another screen, or another wish of the player's
		m_session.Wish(wish);
	}
	if (m_way == Way::Asks && library.service == ServiceIs::Missing) {
		m_way                = Way::Alone;
		m_goes_to.reset(); // it does all the same
		m_state.titles       = {{.id = TITLE, .name = TITLE}};
		m_state.titles_known = true;
		See(status, m_again);
	} else if (m_way == Way::Asks && library.service == ServiceIs::There) {
		m_way               = Way::Served;
		m_state.has_service = true;
	}
	if (m_way == Way::Served) {
		FollowLibrary(library, status, now_us);
	}
	FollowHeadset(library, status);

	// A host that does not say what the title's picture is does not know these wishes either.
	const auto& agreed = status.agreed;
	const bool  seen   = status.link == LinkStep::Connected;
	m_state.pacing_compares = m_pacing == Pacing::Compare;
	m_state.pacing_said     = !m_pacing || m_state.pacing_compares ? std::nullopt : std::optional(*m_pacing == Pacing::Off ? FramePacing::Off : *m_pacing == Pacing::Even ? FramePacing::Even : FramePacing::Automatic);
	m_state.makes_sdr  = !seen || !status.picture || (agreed.title_hdr.value_or(false) && agreed.colour == Colour::Sdr709);
	m_state.brightens_here = seen && status.picture && m_state.headset && agreed.eyes;
	m_state.whitens_here   = seen && status.picture && m_state.headset && !agreed.eyes && agreed.colour == Colour::Hdr10 && !status.figures.hdr;
	m_seen_at          = seen ? now_us : status.link == LinkStep::None ? 0 : m_seen_at;
	m_here             = status.picture && m_seen_at != 0 && now_us < m_seen_at + PATIENCE_US;
	const auto beside  = m_way == Way::Alone ? LinkStep::None : library.link;
	const bool now     = seen || beside == LinkStep::Connected;
	m_worked_at        = now ? now_us : status.link == LinkStep::None && beside == LinkStep::None ? 0 : m_worked_at;
	const bool link    = now || (m_worked_at != 0 && now_us < m_worked_at + PATIENCE_US);
	m_state.link       = link ? LinkStep::Connected : status.link != LinkStep::None ? status.link : beside;
	if (m_way == Way::Served) {
		ShowStep(library, status);
	} else {
		m_state.step       = !link ? TitleStep::None : m_here ? TitleStep::Running : TitleStep::Loading;
		m_state.title      = link ? TITLE : "";
		m_state.title_seen = true;
		m_state.second     = SecondPlace::None; // (nobody says it)
		m_state.watch      = false;
	}
	m_state.player              = status.link != LinkStep::None ? status.player.value_or(m_player) : m_player; // (a pad may have joined or been made to leave since he chose)
	m_state.second_is_ours      = m_state.player == 2 && status.link != LinkStep::None;
	const bool vr               = m_state.second == SecondPlace::VrGame || agreed.eyes;
	m_state.told_player         = status.link != LinkStep::None && !vr ? status.player : std::nullopt;
	m_state.figures             = status.figures;
	m_state.tv_row              = seen && status.headset && vr;
	m_state.tv_known            = m_tv != TvShows::NotSaid;
	m_state.figures.full_colour = seen && IsFullColour(agreed.codec);
	m_state.figures.asked       = m_asked; // the session's is the screen's size when it is automatic, and that is nobody's wish

	const bool  by_library = m_way != Way::Alone && library.problem != Problem::None && (status.link == LinkStep::None || library.problem == Problem::Unpaired);
	Problem     problem    = by_library ? library.problem : status.problem;
	std::string note       = by_library ? library.note.data() : status.note.data();
	if (m_systems != nullptr) {
		if ((problem == Problem::OtherKey || problem == Problem::Unpaired) && m_refused == Problem::None) {
			m_refused = m_systems->Refused(m_state.system, m_at, problem);
			m_session.Disconnect(); // neither is of any more use
			m_library.Disconnect();
		}
		if (m_refused != Problem::None) {
			problem      = m_refused;
			note         = {};
			m_state.link = LinkStep::None;
			m_state.step = TitleStep::None;
			m_here       = false;
		}
		if (auto trouble = m_systems->Follow(m_state); trouble.problem != Problem::None) {
			m_trouble = {trouble.problem, std::move(trouble.note), {}};
		}
		if (now && !m_kept) {
			m_systems->Worked(m_state.system, m_at);
		}
		m_kept = now;
	}
	m_state.problem       = problem != Problem::None ? problem : m_trouble.problem;
	m_state.problem_note  = problem != Problem::None ? note : m_trouble.note;
	m_state.problem_title = problem == Problem::None ? m_trouble.title : m_way == Way::Served ? m_run_name : std::string();
	// Until there is a picture the pages say that it loads: else the window would only be black.
	m_state.show = m_here ? m_show : Show::Pages;
	FollowWatched(status);
}

void PagesData::FollowWatched(const SessionStatus& status) {
	if (m_goes_to) {
		m_watched = m_goes_to;
	} else if (m_starts) {
		m_watched = m_starts->title;
	} else if (m_show != Show::Pages && (status.link != LinkStep::None || m_may_go || m_ended_at != 0)) {
		m_watched = m_run_title;
	} else if (m_state.problem == Problem::None && m_rested.empty()) {
		m_watched.reset();
	}
}

// ---- With a service

void PagesData::FollowLibrary(const LibraryStatus& library, SessionStatus& status, uint64_t now_us) {
	const SystemNow& now = library.now;
	if (status.problem == Problem::Ended) { // only that connection has: what became of the title the service says
		m_ended_at   = now_us;
		m_ended_note = status.note.data();
		SendOff(status);
	}
	FollowOver(library, status);
	FollowStart(library, status, now_us);
	FollowAnswer(library);
	FollowEnd(library, status, now_us);
	if (library.link == LinkStep::Connected && now.run != 0) {
		if (m_goes_to && !now.other_app && (*m_goes_to == TitleId {} || *m_goes_to == now.title)) {
			m_run    = now.run;
			m_may_go = true;
		} else if (now.run != m_run && status.link != LinkStep::None && now.title == m_run_title) { // it is seen all the time: the service was started anew, and counts anew
			m_closed = m_closed == m_run ? now.run : m_closed;
			m_run = m_seen_run = now.run;
		}
		if (now.run == m_run) {
			m_run_title = now.title;
			m_run_name  = NameOf(now.title);
		}
		if (now.run == m_run && now.alone) { // it runs, and nothing of it comes here: from now on it is one of the system's, to be closed from the library
			SendOff(status);
			m_trouble = m_closed == m_run ? m_trouble : Trouble {Problem::TvOnly, {}, m_run_name};
			m_watched.reset();
			m_screen.reset();
			m_run      = 0;
			m_ended_at = 0;
			m_may_go   = false;
			m_show     = Show::Pages;
		} else if (now.run == m_run) {
			m_may_go    = m_may_go || !now.takes_app; // it starts itself again, perhaps
			if (m_may_go && now.takes_app && !now.other_app && status.link == LinkStep::None && status.problem == Problem::None && !HeadsetFirst(now)) {
				See(status, m_again || m_seen_run == m_run);
				m_seen_run = m_run;
			}
		} else if (status.link != LinkStep::None) { // another title runs, and nobody has asked to see that one
			m_ended_at = m_ended_at != 0 ? m_ended_at : now_us;
			SendOff(status);
		}
	}
	if (library.link == LinkStep::Connected) {
		m_goes_to.reset();
	}
	m_library.Stay(status.link != LinkStep::None);
	FollowTitles(library);
}

bool PagesData::HeadsetFirst(const SystemNow& now) const {
	return m_may_headset && now.headset && !m_no_headset && !m_state.headset && m_show != Show::Pages;
}

// Whether the title that the player sees, or is on his way to, belongs into the headset. The service says so before there is a picture, else a picture for both eyes does. Then it stays there until it
// has ended or the player has left it, also while it is flat for a while or starts itself again.
void PagesData::FollowHeadset(const LibraryStatus& library, SessionStatus& status) {
	if (!m_may_headset) {
		return;
	}
	const SystemNow& now    = library.now;
	const bool       served = m_way == Way::Served;
	const bool       there  = status.link != LinkStep::None;
	const uint32_t   run    = served ? m_run : there ? ANY_RUN : 0;
	const bool       is     = (status.link == LinkStep::Connected && status.agreed.eyes) || (served && now.run == run && now.headset);
	m_headset_run           = run == 0 ? 0 : is ? run : m_headset_run;
	const bool enters       = there || (served && library.link == LinkStep::Connected && m_may_go && now.run == run && now.takes_app && !now.other_app);
	const bool stays        = there || m_may_go || m_ended_at != 0;
	m_wants_headset         = run != 0 && m_headset_run == run && !m_no_headset && m_show != Show::Pages && (m_state.headset ? stays : enters);
	// The host is told of a headset only when an app comes. So a connection from before is made anew, but not while it is not known yet which it is to be, and not for the pages.
	if (status.link == LinkStep::Connected && status.headset != m_state.headset && m_wants_headset == m_state.headset && m_show != Show::Pages) {
		See(status, true);
	}
}

bool PagesData::IsScreen(const TitleId& title) const {
	const auto at = std::ranges::find(m_library.Titles(), title, &TitleFacts::id);
	return at != m_library.Titles().end() && at->screen;
}

// A title was started on the system's own screen and takes its place: whoever looks goes over to it. He has started it there himself, and nothing has ended.
void PagesData::FollowOver(const LibraryStatus& library, SessionStatus& status) {
	const SystemNow& now = library.now;
	if (library.link != LinkStep::Connected || m_starts || m_run == 0 || now.run <= m_run || now.last || !IsScreen(m_run_title) || IsScreen(now.title)) {
		return;
	}
	const bool looks = m_show != Show::Pages;
	m_screen         = looks ? std::optional(m_run_title) : std::nullopt;
	m_back           = false;
	SendOff(status);
	m_ended_at  = 0;
	m_run       = looks ? now.run : 0; // from the pages nobody is taken anywhere
	m_run_title = now.title;
	m_run_name  = NameOf(now.title);
	m_may_go    = looks;
	m_player    = 1;
}

void PagesData::GoBack(uint64_t now_us) {
	m_back = false;
	if (!m_screen || m_starts || !m_library.Status().now.may_start) {
		m_screen.reset();
		return;
	}
	m_starts = Starting {.title = *m_screen, .before = NewestOf(m_library.Status().now), .back_us = now_us + COMES_BACK_US};
	m_screen.reset();
	if (!m_library.Start(m_starts->title, PlayOn::AsSet, 0)) {
		m_starts.reset(); // (the connection is lost, and says so itself)
	}
}

// Which run came of the start, or that none did.
void PagesData::FollowStart(const LibraryStatus& library, SessionStatus& status, uint64_t now_us) {
	if (!m_starts) {
		return;
	}
	auto&            s   = *m_starts;
	const SystemNow& now = library.now;
	s.until_us           = s.until_us != 0 ? s.until_us : now_us + ANSWERS_US;
	if (library.link != LinkStep::Connected) {
		s.cut = true;
		return;
	}
	if (s.ask_at != 0) {
		if (now_us < s.ask_at) {
			return;
		}
		s.ask_at   = 0;
		s.until_us = now_us + ANSWERS_US;
		(void)m_library.Start(s.title, PlayOn::AsSet, 0);
		return;
	}
	if (library.reply && !s.accepted) {
		if (library.reply->what == RunAnswer::NotYet && now_us < s.back_us) { // the title is just being put away
			s.ask_at = now_us + ASKS_US;
			return;
		}
		if (library.reply->what != RunAnswer::Accepted) {
			NotStarted(WordsOf(*library.reply));
			return;
		}
		s.accepted = true;
	}
	if (!s.accepted && !s.cut) {
		if (now_us >= s.until_us) {
			NotStarted("No answer");
		}
		return;
	}
	const bool runs  = now.run > s.before;
	const bool ended = now.last && now.last->run > s.before && now.last->title == s.title;
	if ((runs && now.title == s.title) || ended) { // (what it ended with, FollowEnd says)
		if (status.link != LinkStep::None) { // of the one before
			SendOff(status);
		}
		m_run       = runs && now.title == s.title ? now.run : now.last->run;
		m_run_title = s.title;
		m_run_name = NameOf(s.title);
		m_may_go   = true;
		m_player   = 1;
		m_ended_at = 0;
		m_show     = s.back_us != 0 && m_show == Show::Pages ? Show::Pages : Show::Nothing; // (who has gone to the pages meanwhile stays there)
		m_starts.reset();
	} else if (runs) {
		NotStarted("Another game runs");
	} else if (now.step == RunStep::Closing) {
		s.closes = true;
	} else if (s.closes && now.step == RunStep::NoAnswer) { // the one before does not end: that is asked about now
		m_starts.reset();
	} else if (!s.accepted) { // the question was lost with the connection
		NotStarted("Connection lost");
	}
}

void PagesData::NotStarted(std::string why) {
	m_trouble = {Problem::NotStarted, std::move(why), NameOf(m_starts->title)};
	m_starts.reset();
}

void PagesData::FollowAnswer(const LibraryStatus& library) {
	if (m_ask_run == 0 || (library.link == LinkStep::Connected && !library.reply)) {
		return;
	}
	const uint32_t   run = std::exchange(m_ask_run, 0);
	const SystemNow& now = library.now;
	if (library.link != LinkStep::Connected || library.reply->what == RunAnswer::Accepted || now.run != run || now.step == RunStep::Closing) { // (it is going all the same)
		return;
	}
	m_closed  = 0;
	m_waits   = 0;
	m_trouble = {Problem::NotClosed, WordsOf(*library.reply), NameOf(now.title)};
}

// How the run ended that was started or seen here.
void PagesData::FollowEnd(const LibraryStatus& library, SessionStatus& status, uint64_t now_us) {
	const SystemNow& now = library.now;
	if (m_run == 0 || library.link != LinkStep::Connected) {
		return;
	}
	const bool here = m_closed == m_run; // asked for with this app
	if (now.last && now.last->run == m_run && now.run != m_run) {
		Problem     problem = Problem::Ended;
		std::string note    = now.last->text.data();
		switch (now.last->why) {
			case RunEnd::Unknown: break;
			case RunEnd::Quit: problem = Problem::None; break; // who has ended it himself knows
			case RunEnd::Asked: problem = here ? Problem::None : Problem::TitleClosed; break;
			case RunEnd::Crashed: problem = Problem::TitleCrashed; break;
			case RunEnd::OutOfMemory: note = note.empty() ? "Out of memory" : note; break;
			case RunEnd::NotStarted: problem = Problem::NotStarted; break;
			case RunEnd::Stopped: problem = here ? Problem::None : Problem::TitleStopped; break;
		}
		if (problem != Problem::None) {
			m_trouble = {problem, std::move(note), m_run_name};
		} else if (m_trouble.too_soon) { // said below
			m_trouble = {};
		}
		const bool back = m_screen && m_show != Show::Pages;
		SendOff(status);
		m_watched.reset();
		m_run      = 0;
		m_ended_at = 0;
		m_back     = back && problem != Problem::None;
		if (!back) {
			m_screen.reset();
		} else if (!m_back) {
			GoBack(now_us);
		}
	} else if (m_ended_at != 0 && now_us >= m_ended_at + SAYS_US) {
		m_ended_at = 0;
		if (now.run != m_run) { // the next one runs already, and Now has no word of this one any more
			m_trouble = here ? m_trouble : Trouble {Problem::Ended, m_ended_note, m_run_name};
			m_watched.reset();
			m_run = 0;
		} else if (now.step == RunStep::Loading || now.step == RunStep::Running) { // it goes on, and has only sent this app away
			m_trouble = {Problem::Lost, m_ended_note, {}, true};
		}
	}
}

void PagesData::FollowTitles(const LibraryStatus& library) {
	const SystemNow& now = library.now;
	m_state.may_start    = now.may_start;
	m_state.service_away = library.link != LinkStep::Connected;
	m_state.titles_known = library.titles != 0;
	if (library.titles == m_titles_of && now.title == m_running) {
		return;
	}
	m_titles_of = library.titles;
	m_running   = now.title;
	m_state.titles.clear();
	bool listed = now.run == 0;
	for (const auto& t: m_library.Titles()) {
		listed = listed || t.id == now.title;
		m_state.titles.push_back({.id = t.id.data(), .name = t.name.data(), .last_played = t.last_played_s, .vr = t.vr, .away = t.files == TitleFiles::Away, .screen = t.screen});
	}
	if (!listed) {
		m_state.titles.push_back({.id = now.title.data(), .name = now.name.data()});
	}
}

void PagesData::ShowStep(const LibraryStatus& library, const SessionStatus& status) {
	const SystemNow& now = library.now;
	m_state.step         = StepOf(now.step);
	m_state.title        = now.title.data();
	m_state.tv_only      = now.alone;
	m_state.second       = SecondOf(now.second);
	m_state.watch        = now.watch && now.second != PlaceTwo::NotOffered; // (that one says too whether it is in VR)
	const Shown shown    = {m_state.system, now.run, now.title};
	m_shown              = ShowsTitle() && now.run == m_run ? shown : m_shown;
	m_state.title_seen   = m_shown == shown;
	m_state.plays_on     = status.link == LinkStep::Connected && now.run == m_run && IsScreen(m_run_title);
	if (now.step != RunStep::NoAnswer) {
		m_before = m_state.step;
		m_waits  = 0;
	} else if (m_waits == now.run) {
		m_state.step = m_waits_as;
	}
	if (m_starts && now.step == RunStep::Nothing) { // (the host says so in a moment)
		m_state.step  = TitleStep::Starting;
		m_state.title = m_starts->title.data();
	}
	if (status.link != LinkStep::None && (m_state.step == TitleStep::Starting || m_state.step == TitleStep::Loading || m_state.step == TitleStep::Running)) {
		m_state.step = m_here ? TitleStep::Running : TitleStep::Loading; // as it is seen here
	}
}

std::string PagesData::NameOf(const TitleId& title) const {
	const auto at = std::ranges::find(m_state.titles, title.data(), &TitleInfo::id);
	return at != m_state.titles.end() && !at->name.empty() ? at->name : title.data();
}

uint32_t PagesData::RunOf(const std::string& running) {
	const SystemNow& now = m_library.Status().now;
	return m_way == Way::Served && !running.empty() && running == now.title.data() ? now.run : 0;
}

void PagesData::Start(const std::string& title, bool in_vr, const std::string& running) {
	const TitleId    id   = IdOf(title);
	const uint32_t   ends = RunOf(running);
	const SystemNow& now  = m_library.Status().now;
	if (m_way != Way::Served || (m_starts && m_starts->back_us == 0) || id == TitleId {} || ends != now.run) {
		return;
	}
	m_screen.reset();
	m_back = false;
	const auto at = std::ranges::find(m_state.titles, title, &TitleInfo::id);
	const bool vr = at != m_state.titles.end() && at->vr;
	m_starts      = Starting {.title = id, .before = NewestOf(now)};
	m_ask_run     = 0;
	m_trouble     = {};
	m_no_headset  = false;
	if (!m_library.Start(id, !vr ? PlayOn::AsSet : in_vr ? PlayOn::InHeadset : PlayOn::OnScreen, ends)) {
		NotStarted("Connection lost");
		return;
	}
	m_closed = ends != 0 ? ends : m_closed;
}

void PagesData::CloseTitle(const std::string& running) {
	if (const uint32_t run = RunOf(running); run != 0 && (!m_starts || m_starts->accepted)) {
		Close(run, false);
	}
}

void PagesData::EndTitle(const std::string& running) {
	if (const uint32_t run = RunOf(running); run != 0 && m_library.Status().now.step == RunStep::NoAnswer) {
		m_waits    = run;
		m_waits_as = TitleStep::Closing;
		Close(run, true);
	}
}

void PagesData::Close(uint32_t run, bool outside) {
	m_closed = run;
	if (m_library.CloseTitle(run, outside)) {
		m_ask_run = run;
	} else {
		m_waits   = 0;
		m_trouble = {Problem::NotClosed, "Connection lost", NameOf(m_library.Status().now.title)};
	}
}

// One that was to close is asked once more. One that was to start only needs time, and nothing is said.
void PagesData::WaitLonger() {
	const SystemNow& now = m_library.Status().now;
	if (m_way != Way::Served || now.step != RunStep::NoAnswer) {
		return;
	}
	m_waits    = now.run;
	m_waits_as = m_before == TitleStep::None ? TitleStep::Loading : m_before;
	if (m_before == TitleStep::Closing) {
		Close(now.run, false);
	}
}

bool PagesData::Picture(const std::string& title, Art kind, int width, int height, TitlePicture& picture) {
	const TitleId id = m_way == Way::Served ? IdOf(title) : TitleId {};
	return id != TitleId {} && m_library.Picture(id, KindOf(kind), width, height, picture);
}

bool PagesData::Lacks(const std::string& title, Art kind, int width, int height) {
	if (m_way != Way::Served) {
		return m_way == Way::Alone; // (until then it is not known whether there is a library)
	}
	const TitleId id = IdOf(title);
	return id == TitleId {} || m_library.Lacks(id, KindOf(kind), width, height);
}

// ---- What the player wants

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

Pacing PagesData::Paces() const {
	const FramePacing set = m_state.settings.pacing;
	return m_state.headset ? Pacing::Off : m_pacing.value_or(set == FramePacing::Off ? Pacing::Off : set == FramePacing::Even ? Pacing::Even : Pacing::Automatic);
}

// What this screen can, less what the player does not want.
PlayerCan PagesData::Wish() const {
	const auto& s       = m_state.settings;
	PlayerCan   can     = m_can;
	can.hdr             = m_can.hdr && s.hdr;
	can.full_colour     = m_can.full_colour && m_full_colour.value_or(s.full_colour) && !m_state.headset;
	can.light           = can.hdr ? m_can.light : std::nullopt;
	can.rate            = s.frame_rate != 0 && !m_state.headset ? std::min(m_can.rate, s.frame_rate * 1000) : m_can.rate;
	can.ceiling_kbit    = s.most_mbit * 1000;
	can.look.tone       = s.tone == ToneStyle::Highlights ? ToneMapping::Highlights : s.tone == ToneStyle::Contrast ? ToneMapping::Contrast : ToneMapping::Natural;
	can.look.white_nits = WhiteOf(s.brightness);
	can.player          = m_player;
	can.choice          = m_choice;
	can.due_times       = !m_state.headset; // (also with Off: so the row says beforehand when a host does not say them, and the report how even the pictures come)
	return can;
}

// To the eye a step is a part of the brightness and not so many nits. So each half of the slider goes in equal parts from the usual white to its end; brighter is
// farther than darker, because the least white is farther from the usual one than the most.
uint32_t PagesData::WhiteOf(int brightness) {
	const float end  = static_cast<float>(brightness > 0 ? LEAST_SDR_WHITE : MOST_SDR_WHITE);
	const float part = static_cast<float>(std::min(std::abs(brightness), BRIGHTNESS_STEPS)) / static_cast<float>(BRIGHTNESS_STEPS);
	return static_cast<uint32_t>(std::lround(static_cast<float>(USUAL_SDR_WHITE) * std::pow(end / static_cast<float>(USUAL_SDR_WHITE), part)));
}

void PagesData::Connect(const std::string& system) {
	m_watched.reset();
	m_player = 1;
	Connect(system, false);
}

void PagesData::TryAgain(const std::string& system) {
	if (system != m_state.system) {
		m_player = 1;
		m_watched.reset();
	}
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
	Leave();
	m_session.Disconnect();
	m_state.system  = system;
	m_state.link    = LinkStep::Connecting; // (the pages may look before the next Follow)
	m_state.problem = Problem::None;
	m_trouble       = {};
	m_show          = Show::Nothing;
	m_at            = at;
	m_by            = by;
	m_again         = again;
	m_kept          = false;
	m_refused       = Problem::None;
	m_no_headset    = false;
	m_way           = Way::Asks;
	m_goes_to       = m_watched;
	m_library.Connect(at, by, m_art, again);
}

// All that is known of the system that was picked.
void PagesData::Leave() {
	m_way = Way::None;
	m_run = m_seen_run = m_closed = m_ask_run = m_waits = m_titles_of = 0;
	m_worked_at = m_seen_at = m_ended_at = 0;
	m_here = m_may_go = false;
	m_goes_to.reset();
	m_screen.reset();
	m_back               = false;
	m_before             = TitleStep::None;
	m_running = m_run_title = {};
	m_by                 = {};
	m_starts.reset();
	m_run_name.clear();
	m_state.titles.clear();
	m_state.titles_known = false;
	m_state.has_service  = false;
	m_state.may_start    = false;
	m_state.service_away = false;
}

void PagesData::See(SessionStatus& status, bool again) {
	PlayerCan can = m_said = Wish();
	m_asked       = m_state.settings.picture;
	if (m_asked.width != 0) {
		can.width  = m_asked.width;
		can.height = m_asked.height;
	}
	m_may_go    = false;
	m_seen_at   = 0;
	m_ended_at  = 0;
	m_worked_at = m_way == Way::Alone ? 0 : m_worked_at;
	m_session.Connect(m_at, m_by, can, again);
	status = {.link = LinkStep::Connecting};
}

void PagesData::SendOff(SessionStatus& status) {
	m_may_go = false;
	m_session.Disconnect();
	status = {};
}

void PagesData::Disconnect() {
	Leave();
	m_session.Disconnect();
	m_library.Disconnect();
	m_state.link = LinkStep::None; // (the pages may look before the next Follow)
	m_state.step = TitleStep::None;
	m_state.show = Show::Pages;
	m_state.title.clear();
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
		Address      ignored;
		Introduction by;
		if (m_systems->WayTo(system, ignored, by)) {
			m_library.Forget(m_art, by.host);
		}
		m_systems->Unpair(system); // the list follows
		return;
	}
	m_addresses.erase(m_addresses.begin() + (at - m_state.systems.begin()));
	m_state.systems.erase(at);
}

// What has a problem has ended, and with that the problem goes.
void PagesData::DismissProblem() {
	m_state.problem = Problem::None;
	m_trouble       = {};
	m_refused       = Problem::None;
	if (m_back) {
		GoBack(m_now_us);
	}
	if (m_session.Status().link == LinkStep::None) {
		m_session.Disconnect();
		m_show = m_starts || m_may_go ? m_show : Show::Pages; // it has gone, and is not to come back over them by itself
		if (m_library.Status().link == LinkStep::None) {
			Disconnect();
		}
	}
}

void PagesData::Continue() {
	m_no_headset = m_no_headset && m_show != Show::Pages;
	m_show       = Show::Nothing;
	// Another size counts from the next connection on, so that is made anew. Here and not at once: the player goes through several sizes to get to one.
	const bool other = m_state.settings.picture != m_asked;
	SessionStatus status = m_session.Status();
	if (m_way == Way::Alone && status.link != LinkStep::None && other) {
		See(status);
	} else if (m_way == Way::Served && (status.link == LinkStep::None || other)) {
		const LibraryStatus& library = m_library.Status();
		if (library.link == LinkStep::Connected && library.now.run != 0) {
			m_run       = library.now.run;
			m_run_title = library.now.title;
			m_run_name  = NameOf(library.now.title);
		}
		if (m_run != 0 && library.link == LinkStep::Connected && !library.now.other_app && HeadsetFirst(library.now)) {
			m_session.Disconnect();
			m_may_go = true; // FollowLibrary opens it
		} else if (m_run != 0) {
			m_seen_run = m_run;
			See(status);
		}
	}
}

} // namespace KytyLink
