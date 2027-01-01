#include "app/update/updater.h"

#include "app/update/disk.h"
#include "session/calendar.h"
#include "transport/ownFile.h"
#include "transport/sleeper.h"

#include <sodium.h>

#include <algorithm>
#include <chrono>
#include <utility>

namespace KytyLink {

namespace {
constexpr const char* KEPT = "update";
constexpr const char* LOCK = "update.lock"; // two copies of the app share one folder: one at a time looks, or installs
constexpr size_t      MOST_KEPT_BYTES = MOST_RELEASE_BYTES + 512;

const char* NameOf(UpdateFault fault) {
	switch (fault) {
		case UpdateFault::NoConnection: return "no connection";
		case UpdateFault::NotThere: return "the release is not there any more";
		case UpdateFault::WrongFile: return "the package is not the one that was signed";
		case UpdateFault::DiskFull: return "there is no room";
		case UpdateFault::NotWritable: return "the app's folder cannot be written to";
		case UpdateFault::Busy: return "another copy of the app is at it";
		case UpdateFault::NotInstalled: return "it could not be put in its place";
		case UpdateFault::None: break;
	}
	return "nothing";
}

const char* NameOf(Fetcher::Got got) {
	switch (got) {
		case Fetcher::Got::NoConnection: return "no connection";
		case Fetcher::Got::NotThere: return "the newest release says nothing of itself";
		case Fetcher::Got::TooLarge: return "what came is too large";
		default: return "nothing came";
	}
}
} // namespace

Updater::Updater(UpdaterSettings settings, std::unique_ptr<Fetcher> fetcher, std::unique_ptr<UpdatePlace> place): m_settings(std::move(settings)), m_fetcher(std::move(fetcher)), m_place(std::move(place)) {}

bool Updater::Begin() {
	if (m_settings.keys.empty() || m_settings.folder.empty() || m_fetcher == nullptr || m_place == nullptr || m_thread.IsThere()) {
		return false;
	}
	m_ends           = false;
	m_state          = {.step = UpdateStep::None, .installs = m_place->Installs()};
	const bool begun = m_thread.Start<&Updater::Run>(*this, "kl-update");
	if (!begun) {
		m_state.step = UpdateStep::NotHere;
	}
	return begun;
}

void Updater::End() {
	{
		const std::scoped_lock lock(m_mutex);
		m_ends = true;
		m_stop = true;
	}
	m_wake.notify_all();
	m_thread.Join();
}

void Updater::Set(bool looks, bool may) {
	const std::scoped_lock lock(m_mutex);
	if (looks == m_looks && may == m_may) {
		return;
	}
	m_looks     = looks;
	m_may       = may;
	m_state.may = may;
	// What is being put in its place is not ended: that takes a moment, and is whole after it. Only the app does not start again then.
	m_stop  = m_stop || ((m_at == At::Look || m_at == At::Download) && (!looks || !may));
	m_again = m_again && may;
	m_wake.notify_all();
}

void Updater::Update() {
	const std::scoped_lock lock(m_mutex);
	if (!m_may || !m_state.installs) {
		return;
	}
	if (m_state.step == UpdateStep::Ready) { // (also when the setting is off by now: this needs no internet)
		m_again = true;
	} else if (!m_looks) {
		return;
	} else if (m_state.step == UpdateStep::Offered || m_state.step == UpdateStep::Failed) {
		m_again = m_wanted = true;
		m_state.step       = UpdateStep::Downloading;
		m_state.percent    = 0;
	}
	m_wake.notify_all();
}

UpdateState Updater::State() const {
	const std::scoped_lock lock(m_mutex);
	auto                   state = m_state;
	if (!m_looks && state.step != UpdateStep::NotHere && state.step != UpdateStep::Ready && state.step != UpdateStep::Installing) {
		state.step = UpdateStep::None; // switched off: nothing is offered either
	}
	return state;
}

bool Updater::TakeStartsAgain() {
	const std::scoped_lock lock(m_mutex);
	return m_state.step == UpdateStep::Ready && m_may && std::exchange(m_again, false);
}

std::string Updater::TakeNews() {
	const std::scoped_lock lock(m_mutex);
	return std::exchange(m_news, {});
}

void Updater::Tell(const std::string& news) {
	const std::scoped_lock lock(m_mutex);
	m_news = m_news.empty() ? news : m_news + "; " + news;
	m_news.resize(std::min<size_t>(m_news.size(), 300));
}

void Updater::Run() {
	if (FileLock lock; m_place->Installs() && lock.Take(m_settings.folder / LOCK)) { // else another copy is at it, and it is not left over
		m_place->Clear();
	}
	ShowFound(Read().Offered(m_settings.keys));
	uint64_t         next = NowUs() + m_settings.first_us;
	std::unique_lock lock(m_mutex);
	while (!m_ends) {
		if (std::exchange(m_wanted, false)) {
			lock.unlock();
			Install();
			lock.lock();
		} else if (const uint64_t now = NowUs(); now < next || !m_looks || !m_may) { // (Set wakes it)
			now < next ? void(m_wake.wait_for(lock, std::chrono::microseconds(next - now))) : m_wake.wait(lock);
		} else if (m_state.step == UpdateStep::Ready) { // the next start looks again
			m_wake.wait(lock);
		} else {
			lock.unlock();
			Look();
			lock.lock();
			next = NowUs() + m_settings.again_us;
		}
	}
}

bool Updater::BeginAt(At at) {
	const std::scoped_lock lock(m_mutex);
	if (m_ends || !m_looks || !m_may) {
		return false;
	}
	m_at   = at;
	m_stop = false;
	return true;
}

void Updater::EndAt() {
	const std::scoped_lock lock(m_mutex);
	m_at = At::Nothing;
}

void Updater::Show(UpdateStep step, UpdateFault fault) {
	const std::scoped_lock lock(m_mutex);
	m_state.step  = step;
	m_state.fault = fault;
}

bool Updater::IsNewer(const std::optional<Release>& found) const {
	return found && found->version > m_settings.own && found->For(m_place->For()) != nullptr;
}

void Updater::ShowFound(const std::optional<Release>& found) {
	const bool             newer = IsNewer(found);
	const std::scoped_lock lock(m_mutex);
	if (m_wanted) { // pressed just now: it says already that it loads
		return;
	}
	m_state.step    = newer ? UpdateStep::Offered : UpdateStep::None;
	m_state.fault   = UpdateFault::None;
	m_state.version = newer ? TextOf(found->version) : "";
}

UpdateFile Updater::Read() const {
	std::vector<uint8_t> bytes(MOST_KEPT_BYTES);
	size_t               size = 0;
	Error                ignored;
	return ReadOwnFile(m_settings.folder / KEPT, bytes, size, ignored) == FileIs::Read ? UpdateFile::Read({reinterpret_cast<const char*>(bytes.data()), size}) : UpdateFile();
}

bool Updater::Write(const UpdateFile& file) const {
	const auto bytes = file.Bytes();
	Error      ignored;
	return WriteOwnFile(m_settings.folder / KEPT, {reinterpret_cast<const uint8_t*>(bytes.data()), bytes.size()}, true, ignored);
}

uint64_t Updater::Clock() const {
	return m_settings.now_s ? m_settings.now_s() : WallSeconds();
}

// Nobody has asked for it: so whatever goes wrong here is said in the log and nowhere else.
void Updater::Look() {
	FileLock lock;
	if (!lock.Take(m_settings.folder / LOCK)) {
		return; // the other one looks
	}
	auto           kept  = Read(); // (another copy of the app may have looked since)
	const uint64_t now   = Clock();
	const bool     moved = kept.Follow(now);
	if (!kept.IsDue(now)) {
		moved ? Write(kept) : false;
		if (State().step != UpdateStep::Failed) { // (that is said until the next press or the next look)
			ShowFound(kept.Offered(m_settings.keys));
		}
		return;
	}
	if (!BeginAt(At::Look)) {
		return;
	}
	// Written down before it is asked: whatever comes of it, and also when the app ends meanwhile, the next time is in a day. Where that cannot be written nothing is asked, for it would be with every start.
	kept.Looks(now);
	if (!Write(kept)) {
		Tell("no look for a newer version: when it was cannot be written down");
		return EndAt();
	}
	const auto get = [&](const char* file, size_t most, std::string& bytes) {
		return m_fetcher->Get(m_settings.releases + "/latest/download/" + file, most, [&bytes](std::span<const uint8_t> piece) {
			bytes.append(reinterpret_cast<const char*>(piece.data()), piece.size());
			return true;
		}, m_stop);
	};
	std::string text, signature;
	auto        got = get(RELEASE_TEXT, MOST_RELEASE_BYTES, text);
	if (got == Fetcher::Got::All) {
		got = get(RELEASE_SIGNATURE, SIGNATURE_BYTES, signature);
	}
	EndAt();
	if (got != Fetcher::Got::All) {
		got != Fetcher::Got::Stopped ? Tell(std::string("looked for a newer version: ") + NameOf(got)) : void();
		return;
	}
	const std::span bytes(reinterpret_cast<const uint8_t*>(signature.data()), signature.size());
	if (!IsSigned(text, bytes, m_settings.keys)) {
		return Tell("looked for a newer version: what came is not signed by us");
	}
	const auto release = ReadRelease(text);
	if (!release) {
		return Tell("looked for a newer version: what it says of itself is for a later KytyLink");
	}
	// One that was found stays until there is a newer one: who sends an older text can take nothing back. One whose package was gone is offered again when the page has it again, and nothing below it ever is.
	if (const auto before = kept.Found(m_settings.keys); release->version > m_settings.own && (!before || release->version > before->version || (kept.gone && release->version == before->version))) {
		kept.text = text;
		kept.gone = false;
		std::ranges::copy(bytes, kept.signature.begin());
		Write(kept);
	}
	const auto found = kept.Offered(m_settings.keys);
	ShowFound(found);
	Tell("looked for a newer version: " + (IsNewer(found) ? TextOf(found->version) : "none"));
}

void Updater::Install() {
	FileLock lock;
	if (!lock.Take(m_settings.folder / LOCK)) {
		return Show(UpdateStep::Failed, UpdateFault::Busy);
	}
	auto       kept    = Read();
	const auto release = kept.Offered(m_settings.keys);
	if (!IsNewer(release)) { // somebody has thrown the file away
		return ShowFound(release);
	}
	{
		const std::scoped_lock state(m_mutex);
		m_state.version = TextOf(release->version); // (perhaps newer than the one that was read on the button)
	}
	if (!BeginAt(At::Download)) {
		return ShowFound(release);
	}
	auto       fault   = Download(*release, *release->For(m_place->For()));
	const bool stopped = m_stop;
	EndAt();
	if (fault == UpdateFault::None && !stopped) {
		if (!BeginAt(At::Swap)) { // a title has begun meanwhile
			m_place->Drop();
			return ShowFound(release);
		}
		fault = m_place->Swap(release->version, m_stop);
		EndAt();
		if (fault == UpdateFault::None) {
			Tell("KytyLink " + TextOf(release->version) + ", or a newer one, is in this one's place");
			return Show(UpdateStep::Ready);
		}
	}
	const auto why = m_place->Why();
	m_place->Drop();
	if (stopped) {
		return ShowFound(release);
	}
	if (fault == UpdateFault::NotThere) { // it was taken back: so it is not offered any more. Its text stays, as the one that nothing older comes after
		kept.gone = true;
		Write(kept);
	}
	Tell("not updated: " + std::string(NameOf(fault)) + (why.empty() ? "" : ", " + why));
	Show(UpdateStep::Failed, fault);
}

UpdateFault Updater::Download(const Release& release, const ReleasePackage& package) {
	if (const auto fault = m_place->Begin(package); fault != UpdateFault::None) {
		return fault;
	}
	crypto_hash_sha256_state hash;
	crypto_hash_sha256_init(&hash);
	uint64_t    all   = 0;
	UpdateFault fault = UpdateFault::None;
	// This release's own package and not the newest one's: a newer one that came out since is another file.
	const auto got = m_fetcher->Get(m_settings.releases + "/download/v" + TextOf(release.version) + "/" + package.file, package.bytes, [&](std::span<const uint8_t> piece) {
		all += piece.size();
		crypto_hash_sha256_update(&hash, piece.data(), piece.size());
		fault = all <= package.bytes ? m_place->Take(piece) : UpdateFault::WrongFile;
		const std::scoped_lock lock(m_mutex);
		m_state.percent = static_cast<int>(std::min(all, package.bytes) * 100 / package.bytes);
		return fault == UpdateFault::None;
	}, m_stop);
	switch (got) {
		case Fetcher::Got::All: break;
		case Fetcher::Got::NotTaken: return fault;
		case Fetcher::Got::NotThere: return UpdateFault::NotThere;
		case Fetcher::Got::TooLarge: return UpdateFault::WrongFile;
		case Fetcher::Got::NoConnection:
		case Fetcher::Got::Stopped: return UpdateFault::NoConnection;
	}
	PackageHash sha256;
	crypto_hash_sha256_final(&hash, sha256.data());
	if (all != package.bytes || sha256 != package.sha256) {
		return UpdateFault::WrongFile;
	}
	Show(UpdateStep::Installing);
	return m_place->Unpack(release.version, m_stop);
}

} // namespace KytyLink
