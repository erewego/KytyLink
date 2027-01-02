// docs/PROTOCOL.md against the code: each table of a message is compared with what the code writes with everything in it that there is. The code must not know an
// entry that the table does not have, and refuse the message without one that has a star there, and only then. Of docs/SECURITY.md it looks at the names and
// numbers, and of docs/SERVICE.md at the messages between two programs of one machine. "document_tests docs/PROTOCOL.md docs/SECURITY.md docs/SERVICE.md"
#include "protocol/agreement.h"
#include "protocol/control.h"
#include "protocol/datagram.h"
#include "protocol/figures.h"
#include "protocol/greeting.h"
#include "protocol/headsetState.h"
#include "protocol/library.h"
#include "protocol/local.h"
#include "protocol/overlay.h"
#include "protocol/multicastDns.h"
#include "protocol/overlayCode.h"
#include "protocol/padSound.h"
#include "protocol/pads.h"
#include "protocol/pairing.h"
#include "protocol/pictureFacts.h"
#include "protocol/pictureMessages.h"
#include "protocol/sound.h"
#include "session/meeting.h"
#include "session/pairingLimits.h"
#include "transport/door.h"
#include "transport/handshake.h"
#include "transport/record.h"

#include "pass-through-cipher.h"

#include <algorithm>
#include <array>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <functional>
#include <map>
#include <set>
#include <string>
#include <vector>

using namespace KytyLink;

namespace {

int g_failed = 0;

void Check(bool ok, const std::string& what) {
	if (!ok) {
		std::printf("FAILED: %s\n", what.c_str());
		g_failed++;
	}
}

using Bytes = std::vector<uint8_t>;
using Row   = std::vector<std::string>;

// The document's tables, by the heading above them. Those with "Name | Number" in all of it are one.
struct Document {
	std::map<std::string, std::vector<Row>> tables;
	std::vector<Row>                        numbers;
	std::vector<Row>                        messages;
	std::string                             text;
};

std::string Trim(const std::string& s) {
	const auto from = s.find_first_not_of(' ');
	return from == std::string::npos ? "" : s.substr(from, s.find_last_not_of(' ') - from + 1);
}

Document Read(const char* path) {
	Document                                d;
	std::string                             heading;
	std::vector<Row>*                       into = nullptr;
	std::ifstream                           in(path);
	for (std::string line; std::getline(in, line);) {
		if (!line.empty() && line.back() == '\r') {
			line.pop_back();
		}
		d.text += line + ' ';
		if (line.starts_with("#")) {
			heading = Trim(line.substr(line.find_first_not_of('#')));
		}
		if (!line.starts_with("|")) {
			into = nullptr;
			continue;
		}
		Row row;
		for (size_t at = 1, end = 0; (end = line.find('|', at)) != std::string::npos; at = end + 1) {
			row.push_back(Trim(line.substr(at, end - at)));
		}
		if (into == nullptr) {
			into = row.size() > 1 && row[0] == "Id" ? &d.tables[heading] : row.size() > 1 && row[0] == "Name" ? &d.numbers : row[0] == "Number" ? &d.messages : &d.tables["?"];
		} else if (!row[0].starts_with("---")) {
			into->push_back(row);
		}
	}
	return d;
}

struct Entry {
	uint16_t id   = 0;
	size_t   size = 0;
};

std::vector<Entry> Entries(std::span<const uint8_t> bytes) {
	std::vector<Entry> all;
	ByteReader         r(bytes);
	while (r.Ok() && r.Left() != 0) {
		Entry e;
		e.id   = r.U16();
		e.size = r.U16();
		r.Bytes(e.size);
		all.push_back(e);
	}
	Check(r.Ok() && !all.empty(), "the entries are whole");
	return all;
}

// Without the one entry, as bytes again.
Bytes Without(const Bytes& entries, uint16_t id) {
	Bytes      left;
	ByteReader r(entries);
	while (r.Left() != 0) {
		const uint16_t one   = r.U16();
		const uint16_t size  = r.U16();
		const auto     value = r.Bytes(size);
		if (one != id) {
			left.insert(left.end(), {static_cast<uint8_t>(one), static_cast<uint8_t>(one >> 8u), static_cast<uint8_t>(size), static_cast<uint8_t>(size >> 8u)});
			left.insert(left.end(), value.begin(), value.end());
		}
	}
	return left;
}

// The star behind an id of the document: the code takes no such message without it.
void Stars(const std::vector<Row>& table, const std::string& name, const Bytes& entries, const std::function<bool(const Bytes&)>& reads) {
	for (const Row& row: table) {
		const bool star = row[0].ends_with('*');
		Check(reads(Without(entries, static_cast<uint16_t>(std::stoul(row[0])))) == !star, name + ": entry " + row[0] + (star ? " need not be there" : " has to be there"));
	}
}

// `row`: "8", "16 each", or words for any size.
bool SizeIs(const std::string& row, size_t size) {
	const auto number = std::strtoul(row.c_str(), nullptr, 10);
	return number == 0 ? true : row.find("each") != std::string::npos ? size % number == 0 && size != 0 : size == number;
}

// `entries`: a message with all in it. `reads`: whether the code takes these entries for such a message. `stars`: another message to look at them with, when some
// of this one's entries need each other.
void Compare(const Document& d, const std::string& name, const Bytes& entries, const std::function<bool(const Bytes&)>& reads, const Bytes* stars = nullptr) {
	const auto table = d.tables.find(name);
	if (table == d.tables.end()) {
		Check(false, name + " is not in the document");
		return;
	}
	Check(reads(entries), name + " can be read");
	const auto         written = Entries(entries);
	std::set<uint16_t> known;
	for (const Row& row: table->second) {
		const auto id = static_cast<uint16_t>(std::stoul(row[0]));
		known.insert(id);
		const auto one = std::ranges::find(written, id, &Entry::id);
		Check(one != written.end(), name + ": entry " + row[0] + " of the document is written");
		if (one == written.end()) {
			continue;
		}
		Check(SizeIs(row[1], one->size), name + ": entry " + row[0] + " has " + std::to_string(one->size) + " bytes and not " + row[1]);
	}
	Check(known.size() == table->second.size(), name + ": each id once");
	Stars(table->second, name, stars != nullptr ? *stars : entries, reads);
	for (const Entry& e: written) {
		Check(known.contains(e.id), name + ": entry " + std::to_string(e.id) + " is not in the document");
	}
	// An id that the code does not know is skipped whatever is in it. One that it knows does not take every size.
	for (uint16_t id = 0; id < 64; id++) {
		if (known.contains(id)) {
			continue;
		}
		for (const uint8_t size: {uint8_t {0}, uint8_t {1}, uint8_t {51}}) {
			Bytes more = entries;
			more.insert(more.end(), {static_cast<uint8_t>(id), 0, size, 0});
			more.insert(more.end(), size, 0xff);
			Check(reads(more), name + ": the code knows an entry " + std::to_string(id) + " that is not in the document");
		}
	}
}

template <typename T, size_t N>
void SetText(std::array<T, N>& to, const char* text) {
	std::copy_n(text, std::char_traits<char>::length(text), to.begin());
}

using Buffer = std::array<uint8_t, MAX_CONTROL>;

// A message of the connection.
void Message(const Document& d, const std::string& name, ControlKind kind, const std::function<size_t(std::span<uint8_t>)>& write,
             const std::function<bool(std::span<const uint8_t>)>& read) {
	Buffer       buffer = {};
	const size_t size   = write(buffer);
	Check(size >= CONTROL_HEAD_BYTES && std::equal(buffer.begin(), buffer.begin() + 4, "KYLK"), name + " is written");
	Compare(d, name, Bytes(buffer.begin() + CONTROL_HEAD_BYTES, buffer.begin() + static_cast<std::ptrdiff_t>(size)), [&](const Bytes& entries) {
		Buffer       again = {};
		const size_t all   = WriteControl(kind, again, [&](ByteWriter& w) { w.Bytes(entries); });
		return all != 0 && read(std::span<const uint8_t>(again).first(all));
	});
}

// Entries behind their size, and what else there is behind them.
void Block(const Document& d, const std::string& name, std::span<const uint8_t> block, const std::function<bool(std::span<const uint8_t>)>& read,
           const Bytes* stars = nullptr) {
	Check(block.size() > 2, name + " is written");
	const size_t size = block.size() > 2 ? block[0] + size_t {block[1]} * 256 : 0;
	const Bytes  behind(block.begin() + 2 + static_cast<std::ptrdiff_t>(size), block.end());
	Compare(d, name, Bytes(block.begin() + 2, block.begin() + 2 + static_cast<std::ptrdiff_t>(size)), [&](const Bytes& entries) {
		Bytes all {static_cast<uint8_t>(entries.size()), static_cast<uint8_t>(entries.size() >> 8u)};
		all.insert(all.end(), entries.begin(), entries.end());
		all.insert(all.end(), behind.begin(), behind.end());
		return read(all);
	}, stars);
}

constexpr Pose   POSE   = {.position = {1, 2, 3}};
constexpr Lenses LENSES = {1, 1, 1, 1, 0.03f};

void Messages(const Document& d) {
	const Agreement agreement {.session = 1, .width = 1600, .height = 800, .eyes = true, .picture_bytes = 1000, .picture_pieces = 10, .sound = SoundFormat {.frames = 120}, .title_hdr = true, .title_light = LightOfNits(1000, 600, 0.01f)};
	Message(d, "Agreement", ControlKind::Agreement, [&](auto out) { return WriteAgreement(agreement, out); }, [](auto in) { Agreement a; return ReadAgreement(in, a); });

	PadDescription pad {.pad = 3, .maker = 1, .product = 2, .type = 3, .can = 4, .way = PadWay::Direct, .hand_buttons = {1, 2}, .hand_feels = {PART_A, PART_X}, .hand_grips = {GripKind::Value, GripKind::TwoStages}};
	SetText(pad.name, "Pad");
	SetText(pad.profile, "/profile");
	Message(d, "Pad", ControlKind::Pad, [&](auto out) { return WritePadDescription(pad, out); }, [](auto in) { PadDescription p; return ReadPadDescription(in, p); });
	Message(d, "PadGone", ControlKind::PadGone, [](auto out) { return WritePadGone(3, out); }, [](auto in) { uint8_t p = 0; return ReadPadGone(in, p); });
	Close close {.reason = CloseReason::Busy};
	SetText(close.text, "Why");
	Message(d, "Close", ControlKind::Close, [&](auto out) { return WriteClose(close, out); }, [](auto in) { Close c; return ReadClose(in, c); });
	Message(d, "Pong", ControlKind::Pong, [](auto out) { return WritePing(ControlKind::Pong, 5, out, 6); },
	        [](auto in) { uint64_t n = 0; return ReadPing(in, ControlKind::Pong, n); });
	const MediaWay way {.session = 1, .port = 2, .count = 2, .addresses = {{{0x20, 1}, {0x20, 2}}}};
	Message(d, "MediaWay", ControlKind::MediaWay, [&](auto out) { return WriteMediaWay(way, out); }, [](auto in) { MediaWay w; return ReadMediaWay(in, w); });
	Message(d, "Microphone", ControlKind::Microphone, [](auto out) { return WriteMicrophoneAsk({3, true}, out); },
	        [](auto in) { MicrophoneAsk a; return ReadMicrophoneAsk(in, a); });
	const OverlayHead head {.number = 1, .width = 10, .height = 10, .part_width = 10, .part_height = 10, .coded_bytes = 7, .wants_input = true, .apart = {1, 2, 3, 4, OverlayAt::RightSleeve}};
	Message(d, "Overlay", ControlKind::Overlay, [&](auto out) { return WriteOverlayHead(head, out); }, [](auto in) { OverlayHead h; return ReadOverlayHead(in, h); });
	const Bytes coded(30, 1);
	Message(d, "OverlayPiece", ControlKind::OverlayPiece, [&](auto out) { return WriteOverlayPiece({1, 0, coded}, out); },
	        [](auto in) { OverlayPiece p; return ReadOverlayPiece(in, p); });
	const AppFigures figures {.period_us = 1, .display = Times {1, 2}, .total = Times {1, 2}, .headset = AppFigures::Headset {.pose = Times {1, 2}}};
	Message(d, "Figures", ControlKind::Figures, [&](auto out) { return WriteAppFigures(figures, out); }, [](auto in) { AppFigures f; return ReadAppFigures(in, f); });
	Message(d, "Network", ControlKind::Network, [](auto out) { return WriteNetworkFigures({70, 50, 10}, out); }, [](auto in) { NetworkFigures f; return ReadNetworkFigures(in, f); });
	Message(d, "TvPicture", ControlKind::TvPicture, [](auto out) { return WriteTvPicture(TvShows::Black, out); }, [](auto in) { TvShows s = TvShows::NotSaid; return ReadTvPicture(in, s); });
	Message(d, "Place", ControlKind::Place, [](auto out) { return WritePlace(2, out); }, [](auto in) { uint8_t p = 0; return ReadPlace(in, p); });
	Message(d, "Covered", ControlKind::Covered, [](auto out) { return WriteCovered(true, out); }, [](auto in) { bool is = false; return ReadCovered(in, is); });
	TitleId id = {};
	SetText(id, "MADE00001");
	Message(d, "Enter", ControlKind::Enter, [](auto out) { return WriteEnter({.instance = {1}}, out); }, [](auto in) { Enter e; return ReadEnter(in, e); });
	Message(d, "Library", ControlKind::Library, [](auto out) { return WriteLibraryHead({1, 2}, out); }, [](auto in) { LibraryHead h; return ReadLibraryHead(in, h); });
	Message(d, "Title", ControlKind::Title, [&](auto out) { return WriteTitleFacts({.list = 1, .id = id, .screen = true, .art = {1, 2, 3, 4}}, out); }, [](auto in) { TitleFacts f; return ReadTitleFacts(in, f); });
	const SystemNow now {.step = RunStep::Running, .run = 1, .title = id, .second = PlaceTwo::Free, .watch = true, .alone = true, .last = SystemNow::Last {.run = 1, .title = id}};
	Message(d, "Now", ControlKind::Now, [&](auto out) { return WriteSystemNow(now, out); }, [](auto in) { SystemNow n; return ReadSystemNow(in, n); });
	Message(d, "Start", ControlKind::Start, [&](auto out) { return WriteStartAsk({.number = 1, .title = id}, out); }, [](auto in) { StartAsk a; return ReadStartAsk(in, a); });
	Message(d, "CloseTitle", ControlKind::CloseTitle, [](auto out) { return WriteCloseAsk({1, 2, true}, out); }, [](auto in) { CloseAsk a; return ReadCloseAsk(in, a); });
	Message(d, "Answer", ControlKind::Answer, [](auto out) { return WriteRunReply({.number = 1}, out); }, [](auto in) { RunReply r; return ReadRunReply(in, r); });
	Message(d, "ArtAsk", ControlKind::ArtAsk, [&](auto out) { return WriteArtAsk({.number = 1, .title = id}, out); }, [](auto in) { ArtAsk a; return ReadArtAsk(in, a); });
	Message(d, "Art", ControlKind::Art, [](auto out) { return WriteArtHead({.number = 1, .coding = ArtCoding::Png, .width = 1, .height = 1, .bytes = 1, .stamp = 1}, out); },
	        [](auto in) { ArtHead h; return ReadArtHead(in, h); });
	Message(d, "ArtPiece", ControlKind::ArtPiece, [&](auto out) { return WriteArtPiece({1, 0, coded}, out); }, [](auto in) { ArtPiece p; return ReadArtPiece(in, p); });
	Message(d, "Card", ControlKind::Card, [](auto out) { return WriteCard({.key = {1}, .name = {'A'}}, out); }, [](auto in) { PairingCard c; return ReadCard(in, c); });
}

// Those of docs/SERVICE.md.
void OnOneMachine(const Document& d) {
	const auto of = [](LocalKind kind) { return static_cast<ControlKind>(kind); };
	TitleId    id = {};
	SetText(id, "MADE00001");
	Message(d, "Attach", of(LocalKind::Attach), [&](auto out) { return WriteAttach({.handed = 1, .title = id, .yields = true}, out); }, [](auto in) { Attach a; return ReadAttach(in, a); });
	Message(d, "Welcome", of(LocalKind::Welcome), [](auto out) { return WriteWelcome({1}, out); }, [](auto in) { Welcome w; return ReadWelcome(in, w); });
	Message(d, "TitleNow", of(LocalKind::TitleNow), [](auto out) { return WriteTitleNow({.device = LocalKey {1}, .second = PlaceTwo::Free, .watch = true}, out); }, [](auto in) { TitleNow n; return ReadTitleNow(in, n); });
	Message(d, "EndTitle", of(LocalKind::EndTitle), [](auto out) { return WriteEndTitle({}, out); }, [](auto in) { EndTitle e; return ReadEndTitle(in, e); });
	for (const auto& [name, kind]: {std::pair {"Drop", LocalKind::Drop}, {"Left", LocalKind::Left}}) {
		Message(d, name, of(kind), [&](auto out) { return WriteLocalDevice(kind, {.key = {1}}, out); }, [&](auto in) { LocalDevice l; return ReadLocalDevice(in, kind, l); });
	}
	Message(d, "Ending", of(LocalKind::Ending), [](auto out) { return WriteEnding({}, out); }, [](auto in) { Ending e; return ReadEnding(in, e); });
	Message(d, "Leaving", of(LocalKind::Leaving), [](auto out) { return WriteLeaving({true}, out); }, [](auto in) { Leaving l; return ReadLeaving(in, l); });
	Message(d, "Taken", of(LocalKind::Taken), [](auto out) { return WriteTaken({1}, out); }, [](auto in) { Taken t; return ReadTaken(in, t); });
	Check(d.tables.size() == 10, "the service's document has the tables that are compared here, 9 of them, and those without numbers");
	const std::map<std::string, LocalKind> code {{"Attach", LocalKind::Attach}, {"Welcome", LocalKind::Welcome}, {"TitleNow", LocalKind::TitleNow}, {"Handed", LocalKind::Handed}, {"EndTitle", LocalKind::EndTitle},
	                                             {"Drop", LocalKind::Drop}, {"Left", LocalKind::Left}, {"Ending", LocalKind::Ending}, {"Leaving", LocalKind::Leaving}, {"Taken", LocalKind::Taken}};
	Check(d.messages.size() == code.size(), "the service's messages: as many as in the code");
	for (const Row& row: d.messages) {
		const auto one = code.find(row[1]);
		Check(one != code.end() && std::stoi(row[0]) == static_cast<int>(one->second), "the service's message " + row[1]);
	}
}

// What is said before the handshake: "| Shown | host | 1 | ... (2) ...", and in brackets how many bytes each part has.
void Pairing(const Document& d) {
	const auto row = [&](const std::string& name) {
		for (const Row& r: d.tables.at("?")) {
			if (r.size() == 4 && r[0] == name) {
				return r;
			}
		}
		Check(false, name + " is not in the document");
		return Row(4);
	};
	const auto bytes = [](const std::string& text) { // the first as well
		size_t all = text.find("16 random bytes") != std::string::npos ? 17 : 1;
		for (size_t at = 0; (at = text.find('(', at)) != std::string::npos; at++) {
			all += std::strtoul(text.c_str() + at + 1, nullptr, 10);
		}
		return all;
	};
	const Row ask = row("Ask");
	Check(ask[1] == "app" && ask[2].starts_with(std::to_string(Handshake::VERSION) + ",") && bytes(ask[3]) == PAIRING_ASK_BYTES &&
	          ask[3].find("which is " + std::to_string(static_cast<int>(Handshake::Way::Asks))) != std::string::npos,
	      "Ask");
	size_t known = 0;
	for (const auto& [name, kind]: {std::pair {"Shown", PairingKind::Shown}, {"NotNow", PairingKind::NotNow}, {"Over", PairingKind::Over}, {"Share", PairingKind::Share},
	                                {"Proof", PairingKind::Proof}, {"Wrong", PairingKind::Wrong}}) {
		const Row  r      = row(name);
		const auto number = static_cast<uint8_t>(kind);
		Check(r[2] == std::to_string(number) && bytes(r[3]) == PairingBytes(Side::Host, number) && PairingBytes(Side::App, number) == (r[1] == "both" ? bytes(r[3]) : 0), name);
		known++;
	}
	for (int number = 0; number < 256; number++) {
		known -= PairingBytes(Side::Host, static_cast<uint8_t>(number)) != 0 ? 1 : 0;
	}
	Check(known == 0, "the code knows no kind of message of pairing that is not in the document");
}

void Blocks(const Document& d) {
	std::array<uint8_t, 4096> out = {};
	const auto                all = [&](size_t size) { return std::span<const uint8_t>(out).first(size); };

	const PictureFacts facts {.frame = 1, .coded_width = 1600, .coded_height = 800, .eye_width = 800, .eye_height = 800, .headset_state = 1, .head = POSE, .lenses = LENSES,
	                          .columns = 2, .rows = 3, .code_us = 1, .bits = 10, .due_us = 1};
	const std::array<uint16_t, 10> tables = {};
	const std::array<uint16_t, 2>  joined = {3, 4};
	const auto                     reads  = [](std::span<const uint8_t> in) {
		PictureFacts             f;
		std::span<const uint8_t> t;
		return ReadPictureFacts(in, f, t);
	};
	const size_t with_eyes = WritePictureFacts(facts, tables, out, joined);
	Check(with_eyes != 0 && reads(all(with_eyes)), "facts of both eyes");
	Bytes both(out.begin(), out.begin() + static_cast<std::ptrdiff_t>(with_eyes));
	// A picture is either for a screen or for the eyes, so entry 4 is looked at by itself, and put to the others for the table.
	const size_t flat = WritePictureFacts({.coded_width = 100, .coded_height = 100, .flat_width = 100, .flat_height = 100}, {}, out);
	const auto   some = Entries(all(flat).subspan(2));
	const auto   size = std::ranges::find(some, 4, &Entry::id);
	Check(size != some.end() && size->size == 8, "a picture for a screen says its size in entry 4");
	auto        document = d;
	auto&       table    = document.tables["Picture's facts"];
	const auto  row      = std::ranges::find(table, "4", [](const Row& r) { return r[0]; });
	Check(row != table.end() && row->at(1) == "8", "Picture's facts: entry 4 is in the document");
	if (row != table.end()) {
		table.erase(row);
	}
	// (its stars are looked at below: the tables behind it need some of the others)
	Bytes      stars = Bytes(both.begin() + 2, both.begin() + 2 + both[0] + both[1] * 256);
	const auto facts_of = [&](const Bytes& entries) {
		Bytes all {static_cast<uint8_t>(entries.size()), static_cast<uint8_t>(entries.size() >> 8u)};
		all.insert(all.end(), entries.begin(), entries.end());
		return reads(all);
	};
	Check(facts_of(Without(stars, 9)) && !facts_of(Without(Without(stars, 9), 3)), "a picture says its size as coded in entry 3");
	stars = Without(Without(Without(stars, 9), 5), 3);
	Block(document, "Picture's facts", both, [&](std::span<const uint8_t> in) {
		// (with entry 4 it would be neither: that this one is known was seen above)
		const bool has_four = std::ranges::any_of(Entries(in.subspan(2, in[0] + size_t {in[1]} * 256)), [](const Entry& e) { return e.id == 4; });
		return has_four || reads(in) || facts_of(Bytes(in.begin() + 2, in.begin() + 2 + in[0] + in[1] * 256));
	}, &stars);

	PadState state;
	state.motion.emplace();
	state.battery.emplace();
	state.felt          = {PART_TRIGGER, PART_STICK};
	state.nearness      = std::array<uint8_t, 4> {1, 2, 3, 4};
	state.second_stages = {1, 2};
	Block(d, "Pad's state", all(WritePadState(state, out, 1)), [](auto in) { PadState s; return ReadPadState(in, s); });

	PadEffects effects;
	effects.triggers[0].size = effects.triggers[1].size = 11;
	effects.light         = std::array<uint8_t, 3> {};
	effects.player_lights = uint8_t {1};
	effects.mute_light    = MuteLight::On;
	Block(d, "Pad's effects", all(WritePadEffects(effects, out)), [](auto in) { PadEffects e; return ReadPadEffects(in, e); });

	const HeadsetState headset {.number = 1, .worn = true, .head = POSE, .seat_in_room = POSE, .hands = {POSE, POSE}, .aims = {POSE, POSE}, .gaze = std::array<float, 3> {0, 0, -1}, .lenses = LENSES, .hands_are = std::array {HandIs::Seen, HandIs::Seen}};
	Block(d, "Headset's state", all(WriteHeadsetState(headset, out)), [](auto in) { HeadsetState s; return ReadHeadsetState(in, s); });

	// The second piece, which has the first one with it.
	PassThroughCipher                 cipher;
	DatagramEnd                       host(1, Side::Host, cipher), app(1, Side::App, cipher);
	PadSoundSender                    sender(PadSound::Waveform, 3, host);
	std::array<uint8_t, MAX_DATAGRAM> datagram;
	const Bytes                       piece(64, 1);
	Opened                            opened;
	sender.Described({.pad = 3, .can = PAD_WAVEFORM});
	sender.Send(1000, PAD_WAVEFORM_FORMAT, piece, datagram);
	const size_t bytes = sender.Send(6000, PAD_WAVEFORM_FORMAT, piece, datagram);
	Check(app.Open(std::span<uint8_t>(datagram).first(bytes), opened) && opened.header.kind == 16 + 3 && opened.header.channel == Channel::Sound, "a pad's sound");
	Block(d, "Pad's sound", opened.body, [&](std::span<const uint8_t> in) {
		PadSoundReceiver                  receiver(PadSound::Waveform, 3, PAD_WAVEFORM_WAITS);
		std::array<uint8_t, MAX_DATAGRAM> again;
		Opened                            one;
		std::copy(in.begin(), in.end(), DatagramEnd::BodyOf(again).begin());
		return app.Open(std::span<uint8_t>(again).first(host.Seal(Channel::Sound, 16 + 3, again, in.size())), one) && (receiver.Receive(1, one), receiver.Counts().refused == 0);
	});
}

// No number twice among the messages, or among the entries of one of them, whoever says it: in the greeting the app's and the host's are one list. Two branches that each took the next free one are
// found here when they are joined, where git may see no conflict and the wire would still tell them apart. (That the code has the same numbers as the document, and no other, Numbers says.)
void OnceEach(const Document& d, const char* which) {
	const auto once = [&](const std::string& what, const std::vector<Row>& rows) {
		std::map<int, std::string> has;
		for (const Row& row: rows) {
			const auto [one, is_new] = has.emplace(std::stoi(row[0]), row[1]);
			Check(is_new, std::string(which) + ", " + what + ": " + row[0] + " is " + one->second + " and " + row[1]);
		}
	};
	once("messages", d.messages);
	for (const auto& [heading, rows]: d.tables) {
		if (heading != "?") {
			once(heading, rows);
		}
	}
}

// All that has a name and a number in the code and is spoken.
void Numbers(const Document& d) {
	const auto same = [](const char* what, const std::vector<Row>& rows, size_t name, size_t number, const std::map<std::string, int>& code) {
		std::map<std::string, int> document;
		for (const Row& row: rows) {
			document[row[name]] = std::stoi(row[number]);
		}
		for (const auto& [n, value]: code) {
			const auto one = document.find(n);
			Check(one != document.end() && one->second == value, std::string(what) + ": " + n + " is " + std::to_string(value));
		}
		Check(document.size() == code.size() && document.size() == rows.size(), std::string(what) + ": as many as in the code, each once");
	};
#define IS(type, name) {#name, static_cast<int>(type::name)}
	same("messages", d.messages, 1, 0,
	     {IS(ControlKind, Greeting), IS(ControlKind, Agreement), IS(ControlKind, Pad), IS(ControlKind, PadGone), IS(ControlKind, Recentre), IS(ControlKind, Close),
	      IS(ControlKind, Ping), IS(ControlKind, Pong), IS(ControlKind, MediaWay), IS(ControlKind, Microphone), IS(ControlKind, Overlay), IS(ControlKind, OverlayPiece), IS(ControlKind, Figures), IS(ControlKind, Network), IS(ControlKind, Place), IS(ControlKind, Covered),
	      IS(ControlKind, TvPicture), IS(ControlKind, Card), IS(ControlKind, Enter), IS(ControlKind, Library), IS(ControlKind, Title), IS(ControlKind, Now), IS(ControlKind, Start), IS(ControlKind, CloseTitle),
	      IS(ControlKind, Answer), IS(ControlKind, ArtAsk), IS(ControlKind, Art), IS(ControlKind, ArtPiece)});
	const auto greeting = d.tables.find("Greeting");
	Check(greeting != d.tables.end(), "Greeting is in the document");
	if (greeting != d.tables.end()) {
		same("greeting", greeting->second, 1, 0,
		     {IS(Capability, Padding), IS(Capability, Name), IS(Capability, Codecs), IS(Capability, Colours), IS(Capability, PictureWidth), IS(Capability, PictureHeight),
		      IS(Capability, PictureRate), IS(Capability, PicturePieces), IS(Capability, PictureBytes), IS(Capability, SoundFormats), IS(Capability, Pads), IS(Capability, Head),
		      IS(Capability, Eyes), IS(Capability, TwoEyes), IS(Capability, Instance), IS(Capability, EyesWidth), IS(Capability, EyesHeight), IS(Capability, Ceiling), IS(Capability, SdrWhite), IS(Capability, Tone), IS(Capability, Light),
		      IS(Capability, Player), IS(Capability, Fine), IS(Capability, Choice), IS(Capability, Watch), IS(Capability, SoundChannels), IS(Capability, DueTimes), IS(Capability, Recentres), IS(Capability, Apart), IS(Capability, TvPicture), IS(Capability, Room)});
	}
	same("numbers", d.numbers, 0, 1,
	     {IS(Side, Host), IS(Side, App), IS(Channel, Control), IS(Channel, Picture), IS(Channel, Sound), IS(Channel, Input), IS(Channel, Effects), IS(PictureKind, First),
	      IS(PictureKind, Second), IS(PictureKind, Again), IS(PictureKind, Ask), IS(PictureKind, Report), IS(Codec, PyroWave1), IS(Codec, PyroWave1Full), IS(Colour, Sdr709), IS(Colour, Hdr10),
	      IS(ToneMapping, Natural), IS(ToneMapping, Highlights), IS(ToneMapping, Contrast), IS(TvShows, OneEye), IS(TvShows, BothEyes), IS(TvShows, Black),
	      IS(SoundCoding, Pcm16), IS(CloseReason, Other), IS(CloseReason, Left), IS(CloseReason, TitleEnded), IS(CloseReason, NoRoom), IS(CloseReason, NoneShared),
	      IS(CloseReason, Broken), IS(CloseReason, Busy), IS(CloseReason, Unpaired),
	      IS(RunStep, Nothing), IS(RunStep, Starting), IS(RunStep, Loading), IS(RunStep, Running), IS(RunStep, Closing), IS(RunStep, NoAnswer),
	      IS(RunEnd, Unknown), IS(RunEnd, Quit), IS(RunEnd, Asked), IS(RunEnd, Crashed), IS(RunEnd, OutOfMemory), IS(RunEnd, NotStarted), IS(RunEnd, Stopped),
	      IS(PlaceTwo, Free), IS(PlaceTwo, Taken), IS(PlaceTwo, InVr), IS(TitleFiles, Here), IS(TitleFiles, Away), IS(PlayOn, AsSet), IS(PlayOn, OnScreen), IS(PlayOn, InHeadset),
	      IS(RunAnswer, Accepted), IS(RunAnswer, NotAllowed), IS(RunAnswer, NotListed), IS(RunAnswer, OtherRun), IS(RunAnswer, NotYet), IS(RunAnswer, NoFiles), IS(RunAnswer, NoScreen),
	      IS(RunAnswer, Failed), IS(ArtKind, Icon), IS(ArtKind, Background), IS(ArtKind, Logo), IS(ArtKind, Start), IS(ArtSize, Small), IS(ArtSize, Large), IS(ArtLack, Comes), IS(ArtLack, NoArt),
	      IS(ArtLack, ArtLater), IS(ArtCoding, Png), IS(ArtCoding, Jpeg)});
#undef IS
	// One more reason than those would be read as itself.
	Buffer       buffer = {};
	Close        close;
	const size_t size = WriteClose({.reason = static_cast<CloseReason>(8)}, buffer);
	Check(ReadClose(std::span<const uint8_t>(buffer).first(size), close) && close.reason == CloseReason::Other, "the code knows no reason that is not in the document");
}

std::string Dotted(size_t n) { // 1452 as 1,452
	std::string s = std::to_string(n);
	for (size_t at = s.size(); at > 3; at -= 3) {
		s.insert(at - 3, ",");
	}
	return s;
}

// Both greetings, and without which entries of the app's there is no picture.
void Greetings(const Document& d) {
	AppCan can {.width = 1280, .height = 800, .eyes_width = 4000, .eyes_height = 2000, .rate = 60000, .pieces = 2000, .picture_bytes = 100000, .pyrowave = true, .sdr = true, .hdr = true, .two_eyes = true, .sound = true, .sound_channels = 8, .head = true,
	            .eyes = true, .fine = true, .due_times = true, .recentres = true, .apart = true, .chooses_tv = true, .tv = TvShows::BothEyes, .room = {3000, 2500}, .pads = 16, .player = 2, .choice = 1, .ceiling_kbit = 100000, .light = LightOfNits(1000, 600, 0.01f)};
	can.instance.fill(1);
	SetText(can.name, "App");
	Buffer       buffer = {};
	const size_t size   = WriteAppGreeting(can, buffer);
	const auto   table  = d.tables.find("Greeting");
	Check(size == GREETING_BYTES && table != d.tables.end(), "a greeting has the size of all greetings");
	if (table == d.tables.end()) {
		return;
	}
	const Bytes entries(buffer.begin() + CONTROL_HEAD_BYTES, buffer.begin() + static_cast<std::ptrdiff_t>(size));
	auto        written = Entries(entries);
	Buffer       theirs = {};
	const size_t all    = WriteHostGreeting("Host", {.last = 2, .watch = true}, theirs);
	std::string  has;
	for (const Entry& one: Entries(Bytes(theirs.begin() + CONTROL_HEAD_BYTES, theirs.begin() + static_cast<std::ptrdiff_t>(all)))) {
		if (one.id == 0) { // (what fills it up)
			continue;
		}
		has += (has.empty() ? "" : ", ") + std::to_string(one.id);
		if (std::ranges::find(written, one.id, &Entry::id) == written.end()) {
			written.push_back(one);
		}
	}
	Check(has == "1, 9, 10, 21, 24", "the host's greeting has the entries that the document names, not " + has);
	for (const Row& row: table->second) {
		const auto one = std::ranges::find(written, std::stoul(row[0]), &Entry::id);
		Check(one != written.end() && (row[1] != "Instance" || one->size == 16), "Greeting: entry " + row[0] + " is written");
	}
	const auto works = [](const Bytes& some) {
		Buffer       again = {};
		const size_t all   = WriteControl(ControlKind::Greeting, again, [&](ByteWriter& w) { w.Bytes(some); });
		AppCan       read;
		Agreement    agreed;
		return ReadAppGreeting(std::span<const uint8_t>(again).first(all), {}, read) && Settle({.width = 1920, .height = 1080}, read, 1, agreed);
	};
	Check(works(entries), "a greeting leads to an agreement");
	Stars(table->second, "Greeting", entries, works);
}

struct Text {
	std::string all;

	explicit Text(const std::string& lines) { // they are cut anywhere
		for (const char c: lines) {
			if (c != ' ' || (!all.empty() && all.back() != ' ')) {
				all += c;
			}
		}
	}
	void Says(const std::string& what) const { Check(all.find(what) != std::string::npos, "the document says: " + what); }
};

// Each step of a coded menu as the document has it, taken apart by the code.
void Steps(const Text& text) {
	struct Step {
		const char*           row;
		Bytes                 coded;
		std::vector<uint32_t> pixels; // alpha, blue, green, red
	};
	constexpr uint32_t FIRST = 0x40302010, TABLE = 0x04030201;
	const auto         place = static_cast<uint8_t>((TABLE * 0x9e3779b1u) >> 26u);
	const std::vector<Step> steps {
	    {"| `11111101 r g b a` | that pixel |", {0xfd, 1, 2, 3, 4, 0xfd, 0x10, 0x20, 0x30, 0x40}, {TABLE, FIRST}},
	    {"| `00iiiiii` | the pixel in place i of the table |", {place, 0xfd, 0x10, 0x20, 0x30, 0x40}, {TABLE, FIRST}},
	    {"| `01rrggbb` | before, with r, g, b changed by -2 to 1: the bits less 2 |", {0x40 | 0 << 4 | 1 << 2 | 3}, {0x40311f0e}},
	    {"| `10gggggg rrrrbbbb` | before, with g changed by -32 to 31, and r and b by that and -8 to 7 more |", {0x80 | (32 + 5), 0 << 4 | 15}, {0x403d240b}},
	    {"| `110aaaaa` | before, with only alpha changed by -16 to 15 |", {0xc0}, {0x303d240b}},
	    {"| `11111100 r g b` | that colour, alpha as before |", {0xfc, 7, 8, 9}, {0x30090807}},
	    {"| `11111110 d` | before, with all four changed by d |", {0xfe, 0xff}, {0x2f080706}},
	    {"| `1111nnnn` | n + 1 pixels as the one before; the same with n = 11, which is the last |", {0xf0 | 11, 0x81, 0x01}, std::vector<uint32_t>(12 + 129, 0x2f080706)},
	    {"| `1110nnnn` | n + 1 pixels as the ones above them; n = 15: and as many more as follow, 7 bits a byte, the lowest first, the top bit: goes on |",
	     {0xe0 | 15, 0x00}, std::vector<uint32_t>(16, 0x2f080706)},
	};
	Bytes                 coded {1};
	std::vector<uint32_t> pixels;
	for (const Step& step: steps) {
		text.Says(step.row);
		coded.insert(coded.end(), step.coded.begin(), step.coded.end());
		pixels.insert(pixels.end(), step.pixels.begin(), step.pixels.end());
	}
	constexpr uint32_t WIDTH = 16; // so that a run goes over the end of a row
	while (pixels.size() % WIDTH != 0) {
		coded.push_back(0xf0);
		pixels.push_back(pixels.back());
	}
	std::vector<uint8_t> rgba(pixels.size() * 4);
	Check(DecodeOverlay(coded, WIDTH, static_cast<uint32_t>(pixels.size()) / WIDTH, rgba.data(), WIDTH * 4), "the steps can be read");
	for (size_t i = 0; i < pixels.size(); i++) {
		uint32_t is = 0;
		for (size_t k = 0; k < 4; k++) {
			is |= uint32_t {rgba[i * 4 + k]} << (8 * k);
		}
		Check(is == pixels[i], "the steps give pixel " + std::to_string(i));
	}
}

// What stands in the sentences about security.
void Security(const Text& text) {
	constexpr uint32_t CODES = 1000000; // of six digits
	const auto bytes = [](size_t n) { return "**" + std::to_string(n) + " bytes**"; };
	text.Says("**By lasting keys**: `" + std::string(Noise::IK.protocol_name) + "`");
	text.Says("**By a secret**: `" + std::string(Noise::NN_PSK0.protocol_name) + "`");
	text.Says(bytes(Handshake::PAIRED_ASKS));
	text.Says(bytes(Handshake::SECRET_ASKS));
	text.Says(bytes(Handshake::ANSWER_BYTES));
	text.Says(bytes(Record::HERE_BYTES));
	text.Says("The version is " + std::to_string(Handshake::VERSION) + ". Ways: 1 by a secret, 2 by lasting keys. Ciphers: 1 AES-256-GCM, 2 ChaCha20-Poly1305, 3 both");
	Check(static_cast<int>(Handshake::Way::Secret) == 1 && static_cast<int>(Handshake::Way::Paired) == 2 && static_cast<int>(CipherKind::Aes256Gcm) == 1 &&
	          static_cast<int>(CipherKind::ChaCha20Poly1305) == 2,
	      "ways and ciphers");
	text.Says("the last " + Dotted(FirstMessages::REMEMBERED) + " that it has answered");
	text.Says(std::to_string(Door::MAX_GUESTS) + " callers can be at the door at once, " + std::to_string(Door::MAX_OF_ONE_ADDRESS) + " from one address");
	Check(CODES / PairingLimits::TOO_MANY_WRONG == 10000 && PairingLimits::TOO_MANY_WRONG == 100 && PairingLimits::MANY_WRONG == 20 && PairingLimits::SLOW_US == 60000000, "the numbers of wrong codes that it says in words");
	text.Says("filled up to " + std::to_string(GREETING_BYTES) + " bytes");
}

// What stands in its sentences.
void Sentences(const Text& text) {
	const auto says = [&](const std::string& what) { text.Says(what); };
	says("Each has " + std::to_string(CONTROL_HEAD_BYTES) + " bytes in front");
	says("At most " + Dotted(MAX_CONTROL) + " in all");
	says("entry 0 to " + std::to_string(GREETING_BYTES) + " bytes");
	says(std::to_string(HEADER_BYTES) + " bytes that anyone can read");
	says("a seal of " + std::to_string(TAG_BYTES) + " bytes");
	says(Dotted(MAX_DATAGRAM) + " bytes at most");
	says("over " + Dotted(DatagramEnd::WINDOW) + " behind the newest");
	says("In front of each piece " + std::to_string(PIECE_HEAD_BYTES) + " bytes");
	says("(12; " + std::to_string(LEAST_FACTS_PIECE) + " to " + std::to_string(PIECE_BYTES) + ")");
	says("with kind " + std::to_string(HEADSET_KIND) + " the headset's");
	says("Kind 16 + pad");
	says("32 + pad its speaker, 48 + pad its microphone");
	says(std::to_string(MAX_PICTURE_SIZE) + " at most");
	says("the piece, " + std::to_string(MAX_PAD_SOUND_BYTES) + " at most");
	std::string can = "What it can, from the lowest bit on: ";
	uint32_t    bit = 0;
	for (const auto& [is, words]: std::initializer_list<std::pair<PadCan, const char*>> {
	         {PAD_TOUCHPAD, "touchpad"}, {PAD_GYRO, "gyro and acceleration"}, {PAD_TRIGGER_EFFECTS, "trigger effects"}, {PAD_HAPTICS, "strength and frequency for each side"},
	         {PAD_LIGHT_BAR, "light bar"}, {PAD_BATTERY, "battery"}, {PAD_MOTORS, "motors"}, {PAD_WAVEFORM, "plays a sound with its actuators"}, {PAD_SPEAKER, "speaker"},
	         {PAD_HEADPHONES, "headphones are plugged in"}, {PAD_PLAYER_LIGHTS, "lights for the player"}, {PAD_MUTE_LIGHT, "light of the mute button"},
	         {PAD_MICROPHONE, "microphone that the player allows."}}) {
		Check(is == 1u << bit, std::string("a pad's bit for ") + words);
		can += (bit != 0 ? ", " : "") + std::to_string(bit) + " " + words;
		bit++;
	}
	says(can);
	says("up to " + std::to_string(OVERLAY_PIECE_BYTES));
	says(std::to_string(MAX_OVERLAY_SIZE) + " at most");
	says("up to " + std::to_string(ART_PIECE_BYTES));
	says(Dotted(MOST_ART_BYTES) + " bytes at most");
	says(Dotted(MOST_TITLES) + " titles at most");
	Check(PadSoundKind(PadSound::Waveform, 0) == 16 && PadSoundKind(PadSound::Speaker, 0) == 32 && PadSoundKind(PadSound::Microphone, 0) == 48 && PadKind(0) == 1 &&
	          static_cast<int>(SoundKind::Piece) == 1,
	      "the kinds of sounds and pads");
	Check(static_cast<int>(Record::Kind::Message) == 0 && static_cast<int>(Record::Kind::Last) == 1 && static_cast<int>(Record::Kind::Keys) == 2 &&
	          static_cast<int>(Record::Kind::Here) == 3,
	      "the kinds of records");

	// The parts that are not entries, by their places.
	std::array<uint8_t, 200> out = {};
	Check(WritePieceHead({.picture = 0x01020304, .piece = 0x0506, .packets = 0x0708, .coarse = 0x090a, .sent_so_far = 0x0b0c, .facts_bytes = 0x1ffff, .facts_piece = 0x456,
	                      .started_us = 0x0d0e0f10, .sent_us = 0x11121314, .echo_us = 0x15161718}, out) == PIECE_HEAD_BYTES &&
	          std::equal(out.begin(), out.begin() + PIECE_HEAD_BYTES,
	                     Bytes {4, 3, 2, 1, 6, 5, 8, 7, 10, 9, 12, 11, 0xff, 0xff, 0x61, 0x45, 16, 15, 14, 13, 20, 19, 18, 17, 24, 23, 22, 21}.begin()),
	      "what is in front of a piece");
	Ask ask {.stamp_us = 1, .echo_us = 2, .picture = 3, .count = 2};
	ask.ranges[0] = {4, 5};
	ask.ranges[1] = {10, 6};
	Check(WriteAsk(ask, out) == 21 && std::equal(out.begin(), out.begin() + 21, Bytes {1, 0, 0, 0, 2, 0, 0, 0, 3, 0, 0, 0, 2, 4, 0, 5, 0, 10, 0, 6, 0}.begin()), "a question");
	Reports reports {.stamp_us = 1, .echo_us = 2, .room = 3, .count = 1};
	reports.list[0] = {.picture = 4, .whole = true, .usable = true, .pieces = 5, .here = 6, .lost = 7, .asked = 8, .on_way_us = 9, .waited_us = 10, .behind_us = 11, .arrived_us = 12, .arrived_bytes = 13};
	Check(WriteReports(reports, out) == 12 + 33 && std::equal(out.begin(), out.begin() + 45, Bytes {1, 0, 0, 0, 2, 0, 0, 0, 3, 0, 1, 33, 4, 0, 0, 0, 3, 5, 0, 6, 0, 7, 0, 8, 0,
	                                                                                               9, 0, 0, 0, 10, 0, 0, 0, 11, 0, 0, 0, 12, 0, 0, 0, 13, 0, 0, 0}.begin()),
	      "a report");
	says("bytes of each (1, now 33)");
}

} // namespace

int main(int argc, char** argv) {
	if (argc != 4) {
		std::printf("document_tests docs/PROTOCOL.md docs/SECURITY.md docs/SERVICE.md\n");
		return 2;
	}
	const Document d = Read(argv[1]);
	const Text     text(d.text);
	Check(d.tables.size() == 32, "the document has the tables that are compared here, 31 of them, and those without numbers"); // a new one belongs here too
	Messages(d);
	Pairing(d);
	Blocks(d);
	OnceEach(d, "PROTOCOL.md");
	Numbers(d);
	Greetings(d);
	Sentences(text);
	Steps(text);
	Security(Text(Read(argv[2]).text));
	OnceEach(Read(argv[3]), "SERVICE.md");
	OnOneMachine(Read(argv[3]));
	std::printf(g_failed == 0 ? "all checks passed\n" : "%d checks FAILED\n", g_failed);
	return g_failed == 0 ? 0 : 1;
}
