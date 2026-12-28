// The made-up session that the parts of the app are tested with keeps to what app/ says of the real one.
#include "app/parts.h"
#include "app/session.h"

#include "made-up-parts.h"

#include <chrono>
#include <cstdint>
#include <cstdio>
#include <thread>
#include <utility>
#include <vector>

using namespace KytyLink;

namespace {

int g_failed = 0;

void Check(bool ok, const char* what, int line) {
	if (!ok) {
		std::printf("FAILED line %d: %s\n", line, what);
		g_failed++;
	}
}
#define CHECK(x) Check((x), #x, __LINE__)

void PlayerSide() {
	MadeUpSession session;
	PlayerFeed&   feed = session.Player();
	CHECK(feed.TakePicture(0, 0) == nullptr);
	session.feed.Put(MadeUpPicture {.facts = {.frame = 1}, .packets = {{1, 2}, {3}}, .coarse = 1});
	session.feed.Put(MadeUpPicture {.facts = {.frame = 2}, .packets = {{1, 2, 3}, {}, {4}}, .coarse = 1});
	const auto* picture = feed.TakePicture(0, 0);
	CHECK(picture != nullptr && picture->number == 2 && picture->facts.frame == 2 && picture->packets.size() == 3 && picture->packets[0].size() == 3 &&
	      picture->packets[1].empty() && picture->missing == 1 && picture->coarse == 1);
	CHECK(feed.TakePicture(0, 0) == nullptr);
	feed.Shown(2, 77);
	CHECK(session.feed.AllShown() == (std::vector<std::pair<uint32_t, uint64_t>> {{2, 77}}));

	CHECK(feed.Wait(0) && !feed.Wait(NowUs() + 1000)); // what was put in so far, and then nothing
	std::thread later([&] {
		std::this_thread::sleep_for(std::chrono::milliseconds(20));
		session.feed.Put(MadeUpPicture {.packets = {{1}}});
	});
	const uint64_t before = NowUs();
	CHECK(feed.Wait(before + 10000000) && NowUs() < before + 5000000);
	later.join();

	OverlayChange        change;
	std::vector<uint8_t> room, menu(20 * 10 * 4, 9);
	CHECK(feed.TakeOverlay(room, change) && change == OverlayChange {} && !feed.TakeOverlay(room, change));
	session.feed.PutOverlay(menu.data(), 20, 10, true);
	CHECK(feed.TakeOverlay(room, change) && change.width == 20 && change.wants_input && change.Bytes() == menu.size());
	room.resize(change.Bytes());
	CHECK(feed.TakeOverlay(room, change) && room == menu && !feed.TakeOverlay(room, change));
	menu[(3 * 20 + 5) * 4] = 1;
	session.feed.PutOverlayPart(menu.data(), {.width = 20, .height = 10, .x = 5, .y = 3, .part_width = 2, .part_height = 1});
	CHECK(feed.TakeOverlay(room, change) && change.Bytes() == 8 && change.x == 5 && change.y == 3 && room[0] == 1 && room[1] == 9 && !change.wants_input);
	feed.TakeOverlayAgain();
	CHECK(feed.TakeOverlay(room, change) && room == menu);
	session.feed.PutOverlay(nullptr, 0, 0, false);
	CHECK(feed.TakeOverlay(room, change) && change.width == 0);

	SoundToPlay piece;
	CHECK(!feed.TakeSound(0, piece));
	session.feed.Put(MadeUpPiece {.format = {.frames = 1}, .bytes = {1, 2, 3, 4}});
	session.feed.Put(MadeUpPiece {.format = {.frames = 1}, .bytes = {5, 6, 7, 8}, .missing = 2});
	CHECK(feed.TakeSound(0, piece) && piece.number == 1 && piece.missing == 0 && piece.bytes[0] == 1 && piece.at_us != 0);
	CHECK(feed.TakeSound(0, piece) && piece.number == 4 && piece.missing == 2 && piece.bytes[3] == 8 && !feed.TakeSound(0, piece));
}

void PadsSide() {
	MadeUpSession session;
	PadsLink&     link = session.Pads();
	CHECK(link.Connection() == 0);
	link.Describe({.pad = 1});
	CHECK(!session.pads.Of(1).description);
	session.pads.Connect();
	const uint32_t first = link.Connection();
	PadState       state;
	PadEffects     effects;
	PadSoundPiece  piece;
	link.State(1, state);
	CHECK(first != 0 && session.pads.Of(1).states.empty()); // not described yet
	link.Describe({.pad = 1, .can = PAD_WAVEFORM | PAD_MICROPHONE});
	state.Set(PadButton::South, true);
	link.State(1, state);
	CHECK(session.pads.Of(1).states.size() == 1 && session.pads.Of(1).states[0] == state);

	CHECK(!link.TakeEffects(1, effects));
	session.pads.Put(1, PadEffects {.low_motor = 5});
	CHECK(link.TakeEffects(1, effects) && effects.low_motor == 5 && !link.TakeEffects(1, effects) && !link.TakeEffects(2, effects));
	session.pads.Put(1, PadSound::Waveform, PAD_WAVEFORM_FORMAT, std::vector<uint8_t>(64, 3));
	session.pads.Put(1, PadSound::Speaker, PAD_SPEAKER_FORMAT, std::vector<uint8_t>(512, 3));
	CHECK(link.TakeSound(1, PadSound::Waveform, 0, piece) && piece.bytes.size() == 64 && !link.TakeSound(1, PadSound::Waveform, 0, piece));
	CHECK(!link.TakeSound(1, PadSound::Speaker, 0, piece)); // it did not say that it can

	link.Heard(1, PAD_MICROPHONE_FORMAT, std::vector<uint8_t>(512));
	CHECK(!link.ListensTo(1) && session.pads.Of(1).heard.empty());
	session.pads.Listen(1, true);
	link.Heard(1, PAD_MICROPHONE_FORMAT, std::vector<uint8_t>(512));
	CHECK(link.ListensTo(1) && session.pads.Of(1).heard.size() == 1);

	session.Disconnect();
	CHECK(link.Connection() == 0 && link.TakeEffects(1, effects) && effects == PadEffects {} && !link.TakeEffects(1, effects));
	session.pads.Connect();
	CHECK(link.Connection() != first && !session.pads.Of(1).description);
}

void StateSide() {
	MadeUpSession made_up;
	Session&      session = made_up;
	SessionSecret secret;
	CHECK(session.Status().link == LinkStep::None);
	session.Connect(Address::Loopback(Family::V4, 5000), secret, {.width = 1280, .height = 800});
	CHECK(session.Status().link == LinkStep::Connecting && made_up.to.port == 5000 && made_up.can.width == 1280);
	made_up.status         = {};
	made_up.status.problem = Problem::NotFound;
	CHECK(session.Status().link == LinkStep::None && session.Status().problem == Problem::NotFound);
}

} // namespace

int main() {
	PlayerSide();
	PadsSide();
	StateSide();
	std::printf(g_failed == 0 ? "all checks passed\n" : "%d checks FAILED\n", g_failed);
	return g_failed == 0 ? 0 : 1;
}
