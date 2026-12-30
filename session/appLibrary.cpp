#include "session/appLibrary.h"

#include "transport/sleeper.h"
#include "transport/tcpSocket.h"

#include <SDL3/SDL_thread.h>

#include <algorithm>
#include <chrono>
#include <new>
#include <numeric>
#include <utility>

namespace KytyLink {

namespace {

constexpr uint64_t FIRST_US       = 4000000;  // to find a host
constexpr uint64_t AGAIN_US       = 30000000; // to come back to one
constexpr uint64_t STEADY_US      = 5000000;  // as in AppSession: a connection that held for less does not begin that anew
constexpr uint64_t LEAST_PAUSE_US = 100000;   // between two tries
constexpr uint64_t MOST_PAUSE_US  = 2000000;
constexpr uint64_t RARE_US        = 10000000; // while a title is seen and it was looked for in vain for AGAIN_US
constexpr uint64_t ANSWER_US      = 1000000;  // of one try
constexpr uint64_t HELLO_US       = 2000000;
constexpr uint64_t MEETING_US     = 5000000;  // until Now has come
constexpr uint64_t LISTEN_US      = 20000;    // so late goes out what the window wants,
constexpr uint64_t REST_US        = 100000;   // and while a title is seen: nobody presses anything then but over it
constexpr uint64_t TURN_US        = 250000;   // a picture that was not asked for in this time is not seen now, and others go before it
constexpr size_t   MOST_SAYS      = 8;
constexpr size_t   MOST_WISHES    = 512;

bool HasEnded(const SystemNow& before, const SystemNow& now) {
	const auto run_of = [](const SystemNow& n) { return n.last ? n.last->run : 0; };
	return (before.step != RunStep::Nothing && now.step == RunStep::Nothing) || run_of(before) != run_of(now);
}

} // namespace

AppLibrary::AppLibrary(): m_instance(NewInstance()), m_out(MAX_CONTROL) {}

AppLibrary::~AppLibrary() {
	Disconnect();
	{
		const std::lock_guard lock(m_mutex);
		m_over = true;
	}
	m_art_changed.notify_all();
	m_line_thread.Join();
	m_art_thread.Join();
}

template <typename Change>
void AppLibrary::Tell(uint32_t number, Change change) {
	const std::lock_guard lock(m_mutex);
	if (m_number == number) {
		change(m_status);
	}
}

void AppLibrary::Note(const Error& error) {
	if (error.Any()) {
		const std::lock_guard lock(m_mutex);
		m_error = error;
	}
}

// ---- The window's thread

void AppLibrary::Connect(const Address& to, const Introduction& by, const std::filesystem::path& kept, bool again) {
	bool start = false;
	{
		const std::lock_guard lock(m_mutex);
		m_target = {.number = ++m_number, .to = to, .by = by, .kept = kept.empty() || !by.own.Is() ? std::filesystem::path() : KeptArt::FolderOf(kept, by.host), .again = again};
		m_wanted = true;
		m_stay   = false;
		m_status = {.link = LinkStep::Connecting};
		m_titles.clear();
		m_says.clear();
		m_wishes.clear();
		m_come.clear();
		m_error.Clear();
		start = !std::exchange(m_running, true);
	}
	m_changed.notify_all();
	if (start && !m_line_thread.Start<&AppLibrary::Run>(*this, "link library")) { // the one before has left Run already
		const std::lock_guard lock(m_mutex);
		m_running = false;
		m_wanted  = false;
		m_status  = {.problem = Problem::NoMemory};
	}
}

void AppLibrary::Disconnect() {
	{
		const std::lock_guard lock(m_mutex);
		m_number++;
		m_wanted = false;
		m_target = {};
		m_status = {};
		m_titles.clear();
		m_says.clear();
		m_wishes.clear();
		m_come.clear();
	}
	m_changed.notify_all();
}

void AppLibrary::Stay(bool while_a_title_is_seen) {
	{
		const std::lock_guard lock(m_mutex);
		if (std::exchange(m_stay, while_a_title_is_seen) == while_a_title_is_seen) {
			return;
		}
	}
	m_changed.notify_all();
}

const LibraryStatus& AppLibrary::Status() {
	const std::lock_guard lock(m_mutex);
	if (m_status.titles != m_shown.titles) {
		m_shown_titles = m_titles;
		m_shown_order.resize(m_titles.size());
		std::iota(m_shown_order.begin(), m_shown_order.end(), size_t {0});
		std::ranges::sort(m_shown_order, {}, [&](size_t i) { return m_shown_titles[i].id; });
	}
	m_shown = m_status;
	return m_shown;
}

Error AppLibrary::LastError() {
	const std::lock_guard lock(m_mutex);
	return m_error;
}

uint32_t AppLibrary::Asked() {
	const std::lock_guard lock(m_mutex);
	return m_asked;
}

bool AppLibrary::Send(Say say) {
	const std::lock_guard lock(m_mutex);
	if (m_status.link != LinkStep::Connected || m_says.size() == MOST_SAYS) {
		return false;
	}
	const uint32_t number = ++m_question;
	if (say.start) {
		say.start->number = number;
	} else {
		say.close->number = number;
	}
	m_status.reply.reset();
	m_says.push_back(say);
	return true;
}

bool AppLibrary::Start(const TitleId& title, PlayOn on, uint32_t ends) {
	return IsTitleId(title) && Send({.start = StartAsk {.title = title, .on = on, .ends = ends}, .close = {}});
}

bool AppLibrary::CloseTitle(uint32_t run, bool outside) {
	return run != 0 && Send({.start = {}, .close = CloseAsk {.run = run, .outside = outside}});
}

std::optional<ArtName> AppLibrary::NameOfArt(const TitleId& title, ArtKind kind, int width, int height) const {
	const auto at = std::ranges::lower_bound(m_shown_order, title, {}, [&](size_t i) { return m_shown_titles[i].id; });
	const auto k  = static_cast<size_t>(kind) - 1;
	if (at == m_shown_order.end() || m_shown_titles[*at].id != title || k >= ART_KINDS || m_shown_titles[*at].art[k] == 0) {
		return {};
	}
	return ArtName {.title = title, .kind = kind, .size = SizeFor(kind, width, height), .stamp = m_shown_titles[*at].art[k]};
}

bool AppLibrary::Lacks(const TitleId& title, ArtKind kind, int width, int height) {
	const auto name = NameOfArt(title, kind, width, height);
	if (!name) {
		return !m_shown_titles.empty(); // (before the list is there nothing is certain)
	}
	const std::lock_guard lock(m_mutex);
	const Wish* const     wish = Find(*name);
	return wish != nullptr && wish->step == Step::None;
}

bool AppLibrary::Picture(const TitleId& title, ArtKind kind, int width, int height, TitlePicture& picture) {
	const auto known = NameOfArt(title, kind, width, height);
	if (!known) {
		return false;
	}
	const ArtName& name = *known;
	const uint64_t now  = NowUs();
	bool           wake = false;
	bool           here = false;
	{
		const std::lock_guard lock(m_mutex);
		if (m_status.titles != m_shown.titles) { // another system by now, or another list: the next frame knows
			return false;
		}
		Sweep(now);
		m_focus    = kind == ArtKind::Icon ? m_focus : title;
		Wish* wish = Find(name);
		if (wish == nullptr && m_wishes.size() < MOST_WISHES) {
			wish = &m_wishes.emplace_back(Wish {.name = name, .picture = {}});
			wake = true;
		}
		if (wish == nullptr) {
			return false;
		}
		wish->asked_us = now;
		if (here = wish->step == Step::Ready; here) {
			picture = std::move(wish->picture);
			m_wishes.erase(m_wishes.begin() + (wish - m_wishes.data()));
			wake = true; // there is room again
		}
	}
	if (wake) {
		if (!m_art_thread.IsThere()) {
			m_art_thread.Start<&AppLibrary::RunArt>(*this, "link art"); // (else without pictures)
		}
		m_art_changed.notify_all();
	}
	return here;
}

void AppLibrary::Forget(const std::filesystem::path& kept, const PublicKey& system) {
	if (kept.empty()) {
		return;
	}
	{
		const std::lock_guard lock(m_mutex);
		m_forget.push_back(KeptArt::FolderOf(kept, system));
	}
	if (!m_art_thread.IsThere()) {
		m_art_thread.Start<&AppLibrary::RunArt>(*this, "link art");
	}
	m_art_changed.notify_all();
}

// ---- What is wanted. With the lock

AppLibrary::Wish* AppLibrary::Find(const ArtName& name) {
	const auto at = std::ranges::find(m_wishes, name, &Wish::name);
	return at != m_wishes.end() ? &*at : nullptr;
}

// Those that are seen, in the order in which they were asked for, which is that of the page. The one that the player looks at goes before all others.
AppLibrary::Wish* AppLibrary::Next(Step step, uint64_t now_us) {
	Wish* first = nullptr;
	for (auto& w: m_wishes) {
		if (w.step != step || w.asked_us + TURN_US < now_us) {
			continue;
		}
		if (w.name.title == m_focus) {
			return &w;
		}
		first = first != nullptr ? first : &w;
	}
	return first;
}

void AppLibrary::Sweep(uint64_t now_us) {
	if (std::erase_if(m_wishes, [&](const Wish& w) { return w.asked_us + FORGET_US < now_us && w.step != Step::None && w.step != Step::Later; }) != 0) {
		m_art_changed.notify_all(); // there may be room again
	}
	if (m_wishes.size() == MOST_WISHES) { // what is known not to be there is not worth the room any more
		std::erase_if(m_wishes, [&](const Wish& w) { return w.asked_us + FORGET_US < now_us; });
	}
}

void AppLibrary::Set(const ArtName& name, Step step, TitlePicture* picture) {
	if (Wish* const wish = Find(name); wish != nullptr) {
		wish->step = step;
		if (picture != nullptr) {
			wish->picture = std::move(*picture);
		}
	}
}

bool AppLibrary::IsRoom() const {
	size_t bytes = 0;
	for (const auto& w: m_wishes) {
		bytes += w.picture.rgba.size();
	}
	return bytes < MOST_READY;
}

void AppLibrary::ListIs(std::vector<TitleFacts> titles) {
	m_titles        = std::move(titles);
	m_status.titles = ++m_lists;
}

// ---- The connection's thread

void AppLibrary::Run() {
	for (;;) {
		Target target;
		{
			const std::lock_guard lock(m_mutex);
			if (!std::exchange(m_wanted, false)) {
				m_running = false;
				return;
			}
			target = m_target;
		}
		Pursue(target);
	}
}

void AppLibrary::Pursue(const Target& target) {
	bool     ever    = false; // there was a service
	uint64_t until   = NowUs() + (target.again ? AGAIN_US : FIRST_US);
	uint64_t pause   = LEAST_PAUSE_US;
	uint32_t hung_up = 0; // in a row
	while (Is(target)) {
		const Outcome o = Try(target);
		if (o.missing && !ever) {
			Tell(target.number, [](LibraryStatus& s) { s = {.service = ServiceIs::Missing}; });
			return;
		}
		hung_up = o.problem == Problem::OtherKey ? hung_up + 1 : 0;
		if (o.ran && (!ever || o.ran_us >= STEADY_US)) {
			ever  = true;
			until = NowUs() + AGAIN_US;
			pause = LEAST_PAUSE_US;
		}
		const bool final = o.final || (!ever && hung_up == 2); // once can also be a network that broke the connection just then
		const bool late  = NowUs() >= until;
		std::unique_lock lock(m_mutex);
		if (!Is(target)) {
			return;
		}
		if (final || (late && !(ever && m_stay))) {
			m_status.link    = LinkStep::None;
			m_status.problem = final || !ever ? o.problem : Problem::Lost;
			m_status.note    = o.note;
			return;
		}
		m_status.link = LinkStep::Connecting;
		m_says.clear();
		m_changed.wait_for(lock, std::chrono::microseconds(late ? RARE_US : pause), [&] { return !Is(target) || (late && !m_stay); });
		pause = std::min(pause * 2, MOST_PAUSE_US);
	}
}

AppLibrary::Outcome AppLibrary::Try(const Target& target) {
	TcpSocket connection;
	Error     error;
	if (!target.by.Is()) {
		return {.final = true, .problem = Problem::OtherKey};
	}
	if (!connection.Connect(target.to, NowUs() + ANSWER_US, error)) {
		Note(error);
		return {.problem = connection.WasCut() ? Problem::Busy : Problem::NotFound};
	}
	const uint64_t              until = NowUs() + HELLO_US;
	const std::unique_ptr<Line> line(new (std::nothrow) Line);
	if (line == nullptr) {
		return {.final = true, .problem = Problem::NoMemory};
	}
	if (!line->Begin(std::move(connection), target.by, until, error)) { // as AppSession::Try
		Note(error);
		return {.problem = line->WasCut() ? Problem::Busy : NowUs() < until ? Problem::OtherKey : Problem::NotFound};
	}
	m_list      = 0;
	m_next_head = {};
	m_next.clear();
	m_on_way.clear();
	m_head.reset();
	bool           there = false;
	const uint64_t began = NowUs();
	Outcome        o     = Talk(target, *line, there);
	o.ran                = there;
	o.ran_us             = NowUs() - began;
	const std::lock_guard lock(m_mutex);
	if (Is(target)) {
		for (const auto& w: m_on_way) { // to be asked for again
			Set(w.name, Step::Asks);
		}
	}
	m_bytes = {};
	return o;
}

AppLibrary::Outcome AppLibrary::Talk(const Target& target, Line& line, bool& there) {
	const auto     say   = [&](size_t size) { return line.Say(std::span<const uint8_t>(m_out).first(size)); };
	const uint64_t until = NowUs() + MEETING_US;
	say(WriteEnter({.instance = m_instance}, m_out));
	for (;;) {
		if (there) {
			SayAll(line) && AskForArt(line); // (when it is over, Hear says so)
		}
		bool rests = false;
		{
			const std::lock_guard lock(m_mutex);
			Sweep(NowUs());
			rests = m_stay && m_says.empty() && m_on_way.empty();
		}
		std::span<const uint8_t> message;
		const auto               got = line.Hear(NowUs() + (rests ? REST_US : LISTEN_US), message);
		if (!Is(target)) {
			line.Finish(Closing(CloseReason::Left));
			return {};
		}
		if (got == Line::Got::Closed) {
			line.Finish({});
			const Close& word = line.Word();
			Error        error;
			error.Set(word.text[0] != '\0' ? word.text.data() : "the host ended it");
			Note(error);
			switch (word.reason) {
				case CloseReason::Busy: return {.final = true, .problem = Problem::Busy, .note = word.text};
				case CloseReason::NoRoom: return {.final = true, .problem = Problem::NoMemory, .note = word.text};
				case CloseReason::Unpaired: return {.final = true, .problem = Problem::Unpaired};
				case CloseReason::Left: return {.final = there, .missing = !there, .problem = Problem::Lost, .note = word.text}; // it was switched off
				default: return {.missing = !there, .problem = there ? Problem::Lost : Problem::NotFound, .note = word.text};
			}
		}
		if (got == Line::Got::Lost || (!there && got == Line::Got::Nothing && NowUs() >= until)) {
			Note(line.Why());
			return {.problem = line.WasCut() && !there ? Problem::Busy : Problem::NotFound}; // (the door may cut it just after we took it for open)
		}
		if (got != Line::Got::Message) {
			continue;
		}
		if (SystemNow now; !there && ReadSystemNow(message, now)) {
			there = true;
			Tell(target.number, [&](LibraryStatus& s) {
				s.service = ServiceIs::There;
				s.link    = LinkStep::Connected;
				s.problem = Problem::None;
				s.note    = {};
			});
			TakeNow(target, now, true);
		} else if (!Heard(target, message)) {
			Error error;
			error.Set("the host says what cannot be");
			Note(error);
			line.Finish(Closing(CloseReason::Broken, "Broken library"));
			return {.problem = Problem::Lost};
		}
	}
}

// False: that cannot be. One that nobody knows is from a later build.
bool AppLibrary::Heard(const Target& target, std::span<const uint8_t> message) {
	ControlHead head;
	SystemNow   now;
	LibraryHead list;
	TitleFacts  title;
	RunReply    reply;
	ArtHead     art;
	ArtPiece    piece;
	if (!ReadControlHead(message, head)) {
		return true;
	}
	switch (static_cast<ControlKind>(head.kind)) {
		case ControlKind::Now:
			if (!ReadSystemNow(message, now)) {
				return false;
			}
			TakeNow(target, now, false);
			return true;
		case ControlKind::Library:
			if (!ReadLibraryHead(message, list)) {
				return false;
			}
			m_next_head = list;
			m_next.clear();
			ListMayBeWhole(target);
			return true;
		case ControlKind::Title:
			if (!ReadTitleFacts(message, title)) {
				return false;
			}
			TakeTitle(target, title);
			return true;
		case ControlKind::Answer:
			if (!ReadRunReply(message, reply)) {
				return false;
			}
			Tell(target.number, [&](LibraryStatus& s) { s.reply = reply.number == m_question ? std::optional(reply) : s.reply; });
			return true;
		case ControlKind::Art: return ReadArtHead(message, art) && HeardArt(target, art);
		case ControlKind::ArtPiece: return ReadArtPiece(message, piece) && HeardPiece(target, piece);
		default: return true;
	}
}

void AppLibrary::TakeNow(const Target& target, const SystemNow& now, bool first) {
	Tell(target.number, [&](LibraryStatus& s) {
		if (first || HasEnded(s.now, now)) { // there may be memory for pictures again
			for (auto& w: m_wishes) {
				w.step = w.step == Step::Later ? Step::Asks : w.step;
			}
		}
		s.now = now;
	});
}

void AppLibrary::ListMayBeWhole(const Target& target) {
	if (m_next_head.list == 0 || m_next.size() < m_next_head.titles) {
		return;
	}
	m_list = std::exchange(m_next_head, {}).list;
	Tell(target.number, [&](LibraryStatus&) { ListIs(std::move(m_next)); });
	m_next = {};
}

void AppLibrary::TakeTitle(const Target& target, const TitleFacts& facts) {
	if (m_next_head.list != 0 && facts.list == m_next_head.list) {
		m_next.push_back(facts);
		ListMayBeWhole(target);
	} else if (m_list != 0 && facts.list == m_list) {
		Tell(target.number, [&](LibraryStatus&) {
			auto       titles = m_titles;
			const auto at     = std::ranges::find(titles, facts.id, &TitleFacts::id);
			if (at != titles.end()) {
				*at = facts;
			} else if (titles.size() < MOST_TITLES) {
				titles.push_back(facts);
			}
			ListIs(std::move(titles));
		});
	}
}

bool AppLibrary::SayAll(Line& line) {
	std::vector<Say> says;
	{
		const std::lock_guard lock(m_mutex);
		says.swap(m_says);
	}
	return std::ranges::all_of(says, [&](const Say& s) {
		return line.Say(std::span<const uint8_t>(m_out).first(s.start ? WriteStartAsk(*s.start, m_out) : WriteCloseAsk(*s.close, m_out)));
	});
}

bool AppLibrary::AskForArt(Line& line) {
	for (;;) {
		OnWay next;
		{
			const std::lock_guard lock(m_mutex);
			Wish* const           wish = m_on_way.size() + m_come.size() < MOST_ON_WAY ? Next(Step::Asks, NowUs()) : nullptr;
			if (wish == nullptr) {
				return true;
			}
			wish->step = Step::OnWay;
			next       = {++m_asked, wish->name};
		}
		m_on_way.push_back(next);
		// (An icon is small, and drawn: its letters and edges stay as they are.)
		const ArtAsk ask = {.number = next.number, .title = next.name.title, .kind = next.name.kind, .size = next.name.size, .jpeg = next.name.kind != ArtKind::Icon};
		if (!line.Say(std::span<const uint8_t>(m_out).first(WriteArtAsk(ask, m_out)))) {
			return false;
		}
	}
}

// (What is said of size and coding is looked at with the picture itself: its bytes come in any case.)
bool AppLibrary::HeardArt(const Target& target, const ArtHead& head) {
	if (m_head || m_on_way.empty() || m_on_way.front().number != head.number) {
		return false;
	}
	if (head.lack == ArtLack::Comes) {
		m_head = head;
		m_bytes.clear();
		m_bytes.reserve(head.bytes);
		return true;
	}
	Tell(target.number, [&](LibraryStatus&) { Set(m_on_way.front().name, head.lack == ArtLack::ArtLater ? Step::Later : Step::None); });
	m_on_way.pop_front();
	return true;
}

bool AppLibrary::HeardPiece(const Target& target, const ArtPiece& piece) {
	if (!m_head || piece.number != m_head->number || piece.offset != m_bytes.size() || piece.bytes.size() > m_head->bytes - m_bytes.size()) {
		return false;
	}
	m_bytes.insert(m_bytes.end(), piece.bytes.begin(), piece.bytes.end());
	if (m_bytes.size() < m_head->bytes) {
		return true;
	}
	Come come  = {.target = target.number, .name = m_on_way.front().name, .asked = m_on_way.front().name.stamp, .size = {m_head->width, m_head->height}, .bytes = std::move(m_bytes)};
	come.name.stamp = m_head->stamp;
	m_bytes         = {};
	m_head.reset();
	m_on_way.pop_front();
	Tell(target.number, [&](LibraryStatus&) { m_come.push_back(std::move(come)); });
	m_art_changed.notify_all();
	return true;
}

// ---- The pictures' thread

void AppLibrary::RunArt() {
	std::unique_lock lock(m_mutex);
	for (;;) {
		Wish* wish = nullptr;
		m_art_changed.wait(lock, [&] {
			wish = m_come.empty() && IsRoom() ? Next(Step::New, NowUs()) : nullptr;
			return m_over || !m_forget.empty() || (!m_come.empty() && IsRoom()) || wish != nullptr;
		});
		const uint32_t              number = m_number;
		const std::filesystem::path of     = m_target.kept;
		if (!m_forget.empty()) {
			const auto system = m_forget.back();
			m_forget.pop_back();
			lock.unlock();
			m_kept.Forget(system);
			lock.lock();
		} else if (m_over) {
			SDL_CleanupTLS(); // what SDL has kept for this thread, which it has not made
			return;
		} else if (!m_come.empty()) {
			const Come come = std::move(m_come.front());
			m_come.pop_front();
			ArtName asked = come.name;
			asked.stamp   = come.asked;
			lock.unlock();
			TitlePicture picture;
			const bool   right = UnpackArt(come.bytes, MostOf(come.name.kind, come.name.size), come.size, picture);
			if (right && !of.empty()) {
				m_kept.Store(of, come.name, come.bytes);
			}
			lock.lock();
			if (number == m_number) {
				Set(asked, right ? Step::Ready : Step::None, right ? &picture : nullptr);
			}
		} else {
			const ArtName name = wish->name;
			wish->step         = Step::Works;
			lock.unlock();
			std::vector<uint8_t> bytes;
			TitlePicture         picture;
			const bool           there = !of.empty() && m_kept.Read(of, name, bytes);
			const bool           right = there && UnpackArt(bytes, MostOf(name.kind, name.size), std::nullopt, picture);
			if (there && !right) {
				m_kept.Remove(of, name);
			}
			lock.lock();
			if (number == m_number) {
				Set(name, right ? Step::Ready : Step::Asks, right ? &picture : nullptr);
			}
		}
	}
}

} // namespace KytyLink
