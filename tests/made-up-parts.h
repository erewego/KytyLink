#ifndef KYTYLINK_TESTS_MADE_UP_PARTS_H_
#define KYTYLINK_TESTS_MADE_UP_PARTS_H_

#include "app/library.h"
#include "app/session.h"
#include "protocol/overlayCode.h"
#include "transport/sleeper.h"

#include <algorithm>
#include <array>
#include <chrono>
#include <condition_variable>
#include <cstdint>
#include <cstring>
#include <deque>
#include <filesystem>
#include <mutex>
#include <optional>
#include <span>
#include <utility>
#include <vector>

// Each part of the app alone: these stand for the session, without a network. The test puts in what is to come and looks at what was given. It may do that
// from any thread, but for MadeUpSession::status.
struct MadeUpPicture {
	KytyLink::PictureFacts            facts   = {};
	std::vector<uint8_t>              tables  = {}; // as WritePictureFacts writes them
	std::vector<std::vector<uint8_t>> packets = {}; // an empty one is missing
	uint32_t                          coarse  = 0;
};

struct MadeUpPiece {
	KytyLink::SoundFormat format  = {};
	std::vector<uint8_t>  bytes   = {};
	uint32_t              missing = 0;
	uint64_t              at_us   = KytyLink::NowUs();
};

class MadeUpFeed final: public KytyLink::PlayerFeed {
public:
	void Put(MadeUpPicture picture) { // the newest counts
		const std::lock_guard lock(m_mutex);
		m_next = std::move(picture);
		m_number++;
		News();
	}
	void Put(MadeUpPiece piece) {
		const std::lock_guard lock(m_mutex);
		m_sound.push_back(std::move(piece));
	}
	// The emulator's menu, whole; width 0: it is gone.
	void PutOverlay(const uint8_t* rgba, uint32_t width, uint32_t height, bool wants_input) {
		PutOverlayPart(rgba, {.width = width, .height = height, .part_width = width, .part_height = height, .wants_input = wants_input});
	}
	// Or the part of it that `head` says; `rgba` is the whole all the same.
	void PutOverlayPart(const uint8_t* rgba, KytyLink::OverlayHead head) {
		std::vector<uint8_t> coded;
		if (head.part_width != 0) {
			const size_t stride = size_t {head.width} * 4;
			coded.resize(KytyLink::OverlayCodeRoom(head.part_width, head.part_height));
			coded.resize(KytyLink::EncodeOverlay(rgba + stride * head.y + size_t {head.x} * 4, stride, head.part_width, head.part_height, coded));
		}
		head.coded_bytes = static_cast<uint32_t>(coded.size());
		std::array<uint8_t, KytyLink::MAX_CONTROL> message;
		const std::lock_guard                      lock(m_mutex);
		m_overlay_host.Begin(head, coded);
		while (const size_t size = m_overlay_host.Next(message)) {
			m_overlay.Receive(std::span<const uint8_t>(message).first(size));
		}
		News();
	}
	// So long after a picture was asked for the last time it was going to be asked for again, by what the screen said.
	[[nodiscard]] uint64_t Every() {
		const std::lock_guard lock(m_mutex);
		return m_every;
	}
	[[nodiscard]] std::vector<std::pair<uint32_t, uint64_t>> AllShown() {
		const std::lock_guard lock(m_mutex);
		return m_shown;
	}

	bool Wait(uint64_t until_us) override {
		std::unique_lock lock(m_mutex);
		const uint64_t   now = KytyLink::NowUs();
		m_wake.wait_for(lock, std::chrono::microseconds(until_us - std::min(now, until_us)), [&] { return m_news; });
		return std::exchange(m_news, false);
	}
	const KytyLink::PictureToShow* TakePicture(uint64_t now_us, uint64_t next_us) override {
		const std::lock_guard lock(m_mutex);
		m_every = next_us - now_us;
		if (!m_next) {
			return nullptr;
		}
		m_last = std::move(*m_next);
		m_next.reset();
		m_packets.assign(m_last.packets.begin(), m_last.packets.end());
		m_out = {.number  = m_number,
		         .facts   = m_last.facts,
		         .tables  = m_last.tables,
		         .packets = m_packets,
		         .coarse  = m_last.coarse,
		         .missing = static_cast<uint32_t>(std::count_if(m_packets.begin(), m_packets.end(), [](const auto& p) { return p.empty(); }))};
		return &m_out;
	}
	void Shown(uint32_t number, uint64_t at_us) override {
		const std::lock_guard lock(m_mutex);
		m_shown.emplace_back(number, at_us);
	}
	bool TakeOverlay(std::span<uint8_t> room, KytyLink::OverlayChange& change) override {
		const std::lock_guard lock(m_mutex);
		return m_overlay.Take(room, change);
	}
	void TakeOverlayAgain() override {
		const std::lock_guard lock(m_mutex);
		m_overlay.TakeAllAgain();
	}
	bool TakeSound(uint64_t /*now_us*/, KytyLink::SoundToPlay& piece) override {
		const std::lock_guard lock(m_mutex);
		if (m_sound.empty()) {
			return false;
		}
		m_playing = std::move(m_sound.front());
		m_sound.pop_front();
		m_piece += 1 + m_playing.missing;
		piece = {m_piece, m_playing.missing, m_playing.format, m_playing.at_us, m_playing.bytes};
		return true;
	}

private:
	void News() {
		m_news = true;
		m_wake.notify_all();
	}

	std::mutex                                 m_mutex;
	std::condition_variable                    m_wake;
	bool                                       m_news = false;
	std::optional<MadeUpPicture>               m_next;
	MadeUpPicture                              m_last;
	std::vector<std::span<const uint8_t>>      m_packets;
	KytyLink::PictureToShow                    m_out;
	uint64_t                         m_every  = 0;
	uint32_t                                   m_number = 0;
	std::vector<std::pair<uint32_t, uint64_t>> m_shown;
	KytyLink::OverlaySender                    m_overlay_host;
	KytyLink::OverlayReceiver                  m_overlay;
	std::deque<MadeUpPiece>                    m_sound;
	MadeUpPiece                                m_playing;
	uint32_t                                   m_piece = 0;
};

// What the host would know of a pad.
struct MadeUpPad {
	std::optional<KytyLink::PadDescription> description; // none: not there
	std::vector<KytyLink::PadState>         states;
	std::vector<std::vector<uint8_t>>       heard;
};

class MadeUpPadsLink final: public KytyLink::PadsLink {
public:
	void Connect() {
		const std::lock_guard lock(m_mutex);
		m_connection = ++m_connections;
		m_pads       = {};
		for (auto& to: m_to_pads) {
			to = {};
		}
	}
	void End() {
		const std::lock_guard lock(m_mutex);
		m_connection = 0;
		for (auto& to: m_to_pads) {
			const KytyLink::PadEffects last = to.last;
			to         = {};
			to.last    = last;
			to.effects = KytyLink::PadEffects {};
		}
	}
	void Put(uint8_t pad, const KytyLink::PadEffects& effects) {
		const std::lock_guard lock(m_mutex);
		m_to_pads.at(pad).effects = effects;
	}
	void Put(uint8_t pad, KytyLink::PadSound what, const KytyLink::SoundFormat& format, std::vector<uint8_t> piece) {
		const std::lock_guard lock(m_mutex);
		(what == KytyLink::PadSound::Waveform ? m_to_pads.at(pad).waveform : m_to_pads.at(pad).speaker).push_back({format, std::move(piece)});
	}
	void Listen(uint8_t pad, bool listen) {
		const std::lock_guard lock(m_mutex);
		m_to_pads.at(pad).listens = listen;
	}
	[[nodiscard]] MadeUpPad Of(uint8_t pad) {
		const std::lock_guard lock(m_mutex);
		return m_pads.at(pad);
	}

	uint32_t Connection() override {
		const std::lock_guard lock(m_mutex);
		return m_connection;
	}
	void Describe(const KytyLink::PadDescription& pad) override {
		const std::lock_guard lock(m_mutex);
		if (m_connection != 0) {
			m_pads.at(pad.pad).description = pad;
		}
	}
	void Gone(uint8_t pad) override {
		const std::lock_guard lock(m_mutex);
		m_pads.at(pad) = {};
	}
	void State(uint8_t pad, const KytyLink::PadState& state) override {
		const std::lock_guard lock(m_mutex);
		if (m_pads.at(pad).description) { // one that was not described is thrown away, as by the host
			m_pads.at(pad).states.push_back(state);
		}
	}
	bool ListensTo(uint8_t pad) override {
		const std::lock_guard lock(m_mutex);
		return m_to_pads.at(pad).listens && Can(pad, KytyLink::PAD_MICROPHONE);
	}
	void Heard(uint8_t pad, const KytyLink::SoundFormat& /*format*/, std::span<const uint8_t> piece) override {
		const std::lock_guard lock(m_mutex);
		if (m_to_pads.at(pad).listens && Can(pad, KytyLink::PAD_MICROPHONE)) {
			m_pads.at(pad).heard.emplace_back(piece.begin(), piece.end());
		}
	}
	bool TakeEffects(uint8_t pad, KytyLink::PadEffects& effects) override {
		const std::lock_guard lock(m_mutex);
		auto&                 to   = m_to_pads.at(pad);
		const auto            next = std::exchange(to.effects, std::nullopt);
		if (!next || *next == to.last) {
			return false;
		}
		effects = to.last = *next;
		return true;
	}
	bool TakeSound(uint8_t pad, KytyLink::PadSound what, uint64_t /*now_us*/, KytyLink::PadSoundPiece& piece) override {
		const std::lock_guard lock(m_mutex);
		const bool            waveform = what == KytyLink::PadSound::Waveform;
		auto&                 from     = waveform ? m_to_pads.at(pad).waveform : m_to_pads.at(pad).speaker;
		if (from.empty() || !Can(pad, waveform ? KytyLink::PAD_WAVEFORM : KytyLink::PAD_SPEAKER | KytyLink::PAD_HEADPHONES)) {
			return false;
		}
		m_playing = std::move(from.front());
		from.pop_front();
		piece = {.number = ++m_piece, .format = m_playing.first, .bytes = m_playing.second};
		return true;
	}

private:
	using Sounds = std::deque<std::pair<KytyLink::SoundFormat, std::vector<uint8_t>>>;
	struct ToPad {
		std::optional<KytyLink::PadEffects> effects;
		KytyLink::PadEffects                last;
		Sounds                              waveform, speaker;
		bool                                listens = false;
	};

	[[nodiscard]] bool Can(uint8_t pad, uint32_t what) const { return m_pads.at(pad).description && (m_pads.at(pad).description->can & what) != 0; }

	std::mutex                                             m_mutex;
	uint32_t                                               m_connection  = 0;
	uint32_t                                               m_connections = 0;
	std::array<MadeUpPad, KytyLink::MAX_PADS>              m_pads;
	std::array<ToPad, KytyLink::MAX_PADS>                  m_to_pads;
	std::pair<KytyLink::SoundFormat, std::vector<uint8_t>> m_playing;
	uint32_t                                               m_piece = 0;
};

class MadeUpSession final: public KytyLink::Session {
public:
	KytyLink::SessionStatus status; // what the window sees; only the test changes it, but for what follows
	KytyLink::Address       to;     // of the last Connect
	KytyLink::Introduction  by;
	KytyLink::PlayerCan     can;
	bool                    again = false;
	int                     wishes = 0; // of Wish
	MadeUpFeed              feed;
	MadeUpPadsLink          pads;

	// Connected is what the test makes of it: pads.Connect() and status.
	void Connect(const KytyLink::Address& address, const KytyLink::Introduction& introduction, const KytyLink::PlayerCan& player_can, bool was_connected) override {
		to          = address;
		by          = introduction;
		can         = player_can;
		again       = was_connected;
		status      = {};
		status.link = KytyLink::LinkStep::Connecting;
	}
	void Disconnect() override {
		pads.End();
		status = {};
	}
	void                    Wish(const KytyLink::PlayerCan& wish) override {
		can.hdr          = wish.hdr;
		can.full_colour  = wish.full_colour;
		can.rate         = wish.rate;
		can.ceiling_kbit = wish.ceiling_kbit;
		can.look         = wish.look;
		can.light        = wish.light;
		can.player       = wish.player;
		can.room         = wish.room;
		can.tv           = wish.tv;
		can.choice       = wish.choice;
		can.due_times    = wish.due_times;
		wishes++;
	}
	KytyLink::SessionStatus Status() override { return status; }
	KytyLink::PlayerFeed&   Player() override { return feed; }
	KytyLink::PadsLink&     Pads() override { return pads; }
};

// The library of a system, as the test wants it: without a service, until `missing` is false and the test says what is there.
class MadeUpLibrary final: public KytyLink::TitleLibrary {
public:
	struct Ask { // of Start and CloseTitle
		bool              start   = false;
		KytyLink::TitleId title   = {};
		KytyLink::PlayOn  on      = KytyLink::PlayOn::AsSet;
		uint32_t          run     = 0; // `ends`, or the one to close
		bool              outside = false;

		bool operator==(const Ask&) const = default;
	};

	bool                              missing = true; // what Connect finds
	KytyLink::LibraryStatus           status;         // only the test changes it, but for what follows
	std::vector<KytyLink::TitleFacts> titles;         // with another number in `status` each time
	std::vector<Ask>                  asks;
	KytyLink::Address                 to; // of the last Connect
	KytyLink::Introduction            by;
	std::filesystem::path             kept;
	bool                              again = false;
	bool                              stays = false;
	bool                              lacks = true; // every picture
	int                               forgotten = 0; // systems

	static KytyLink::TitleId Id(const char* text) {
		KytyLink::TitleId id = {};
		std::copy_n(text, std::min(std::strlen(text), id.size() - 1), id.begin());
		return id;
	}
	static KytyLink::LibraryText Words(const char* text) {
		KytyLink::LibraryText words = {};
		std::copy_n(text, std::min(std::strlen(text), words.size() - 1), words.begin());
		return words;
	}

	void Connect(const KytyLink::Address& address, const KytyLink::Introduction& introduction, const std::filesystem::path& folder, bool was_connected) override {
		to     = address;
		by     = introduction;
		kept   = folder;
		again  = was_connected;
		status = missing ? KytyLink::LibraryStatus {.service = KytyLink::ServiceIs::Missing} : KytyLink::LibraryStatus {.link = KytyLink::LinkStep::Connecting};
	}
	void                                     Disconnect() override { status = {}; }
	void                                     Stay(bool stay) override { stays = stay; }
	const KytyLink::LibraryStatus&           Status() override { return status; }
	const std::vector<KytyLink::TitleFacts>& Titles() override { return titles; }
	bool                                     Start(const KytyLink::TitleId& title, KytyLink::PlayOn on, uint32_t ends) override { return Note({.start = true, .title = title, .on = on, .run = ends}); }
	bool                                     CloseTitle(uint32_t run, bool outside) override { return Note({.run = run, .outside = outside}); }
	bool                                     Picture(const KytyLink::TitleId&, KytyLink::ArtKind, int, int, KytyLink::TitlePicture&) override { return false; }
	bool                                     Lacks(const KytyLink::TitleId&, KytyLink::ArtKind, int, int) override { return lacks; }
	void                                     Forget(const std::filesystem::path&, const KytyLink::PublicKey&) override { forgotten++; }

private:
	bool Note(const Ask& ask) {
		if (status.link != KytyLink::LinkStep::Connected) {
			return false;
		}
		status.reply.reset();
		asks.push_back(ask);
		return true;
	}
};

#endif // KYTYLINK_TESTS_MADE_UP_PARTS_H_
