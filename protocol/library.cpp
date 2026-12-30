#include "protocol/library.h"

#include "protocol/entries.h"
#include "protocol/text.h"

#include <algorithm>

namespace KytyLink {

namespace {

enum class EnterItem : uint16_t { Instance = 1 };
enum class HeadItem : uint16_t { List = 1, Titles = 2 };
enum class TitleItem : uint16_t { List = 1, Id = 2, Name = 3, LastPlayed = 4, Vr = 5, Files = 6, Art = 7, Screen = 8, Start = 9 };
// The first of TitleFacts::art are in one entry, whose size stays what it was in the first build. Each kind that came later has an entry of its own.
constexpr size_t FIRST_KINDS = 3;
constexpr size_t START       = static_cast<size_t>(ArtKind::Start) - 1;
static_assert(START == FIRST_KINDS && ART_KINDS == START + 1);

enum class NowItem : uint16_t { Step = 1, Title = 2, Name = 3, Headset = 4, TakesApp = 5, OtherApp = 6, MayStart = 7, Last = 8, LastTitle = 9, LastText = 10, Second = 11, Watch = 12, Alone = 13 };
enum class StartItem : uint16_t { Number = 1, Title = 2, On = 3, Ends = 4 };
enum class CloseItem : uint16_t { Number = 1, Run = 2, Outside = 3 };
enum class AnswerItem : uint16_t { Number = 1, What = 2, Text = 3 };
enum class ArtAskItem : uint16_t { Number = 1, Title = 2, Kind = 3, Size = 4, Jpeg = 5 };
enum class ArtItem : uint16_t { Number = 1, Lack = 2, Picture = 3, Stamp = 4 };
enum class PieceItem : uint16_t { Number = 1, Offset = 2, Bytes = 3 };

template <size_t N>
std::span<const uint8_t> UpToZero(const std::array<char, N>& text) {
	return {reinterpret_cast<const uint8_t*>(text.data()), static_cast<size_t>(std::find(text.begin(), text.end(), '\0') - text.begin())};
}

// As it came, for IsTitleId to look at: nothing is left out of it as of a text, or two that are not the same would become so.
void ReadId(ByteReader& v, TitleId& id, bool& right) {
	const auto bytes = v.Rest();
	right            = right && bytes.size() < id.size();
	std::copy_n(bytes.begin(), std::min(bytes.size(), id.size() - 1), id.begin());
}

// The last one that is known, or what stands for all others.
template <typename E>
E Known(uint8_t number, E last, E other) {
	return number <= static_cast<uint8_t>(last) ? static_cast<E>(number) : other;
}

bool IsEmpty(const TitleId& id) {
	return id == TitleId {};
}

bool IsRight(const Enter& e) {
	return e != Enter {};
}
bool IsRight(const LibraryHead& h) {
	return h.list != 0 && h.titles <= MOST_TITLES;
}
bool IsRight(const TitleFacts& f) {
	return f.list != 0 && IsTitleId(f.id);
}
bool IsRight(const SystemNow& n) {
	const bool runs = n.step != RunStep::Nothing;
	return runs == (n.run != 0) && (runs ? IsTitleId(n.title) : IsEmpty(n.title)) && (runs || !(n.takes_app || n.other_app || n.headset || n.second != PlaceTwo::NotOffered || n.watch || n.alone)) &&
	       (!n.last || (n.last->run != 0 && (IsEmpty(n.last->title) || IsTitleId(n.last->title))));
}
bool IsRight(const StartAsk& a) {
	return a.number != 0 && IsTitleId(a.title);
}
bool IsRight(const CloseAsk& a) {
	return a.number != 0 && a.run != 0;
}
bool IsRight(const RunReply& r) {
	return r.number != 0;
}
bool IsRight(const ArtAsk& a) {
	return a.number != 0 && IsTitleId(a.title);
}
bool IsRight(const ArtHead& h) {
	if (h.lack != ArtLack::Comes) {
		return h.number != 0 && h == ArtHead {.number = h.number, .lack = h.lack};
	}
	return h.number != 0 && h.coding != ArtCoding {0} && h.width != 0 && h.width <= MOST_ART_SIDE && h.height != 0 && h.height <= MOST_ART_SIDE && h.bytes != 0 &&
	       h.bytes <= MOST_ART_BYTES && h.stamp != 0;
}
bool IsRight(const ArtPiece& p) {
	return p.number != 0 && !p.bytes.empty() && p.bytes.size() <= ART_PIECE_BYTES && p.offset < MOST_ART_BYTES && p.bytes.size() <= MOST_ART_BYTES - p.offset;
}

template <typename Id, typename T, typename Fill>
size_t Write(ControlKind kind, const T& what, std::span<uint8_t> out, Fill fill) {
	return !IsRight(what) ? 0 : WriteControl(kind, out, [&](ByteWriter& w) {
		EntryWriter<Id> e(w);
		fill(e, w);
		e.End();
	});
}

// `take`(one, id, value) returns false for an id that is not known.
template <typename Id, typename T, typename Take>
bool Read(ControlKind kind, std::span<const uint8_t> message, T& what, Take take) {
	std::span<const uint8_t> entries;
	T                        one;
	bool                     ids   = true; // the titles' are none that are too long
	const bool               right = ReadControl(message, kind, entries) && ReadEntries<Id>(entries, [&](Id id, ByteReader& v) { return take(one, id, v, ids); }) && ids && IsRight(one);
	what                           = right ? one : T {};
	return right;
}

} // namespace

bool IsTitleId(const TitleId& id) {
	const auto end = std::find(id.begin(), id.end(), '\0');
	return end != id.begin() && end != id.end() && std::all_of(end, id.end(), [](char c) { return c == '\0'; }) && std::all_of(id.begin(), end, [](char c) {
		       return (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '-' || c == '_';
	       }) && id[0] != '-'; // (a program would take that for an option)
}

size_t WriteEnter(const Enter& enter, std::span<uint8_t> out) {
	return Write<EnterItem>(ControlKind::Enter, enter, out, [&](auto& e, ByteWriter&) { e.Add(EnterItem::Instance).Bytes(enter.instance); });
}

bool ReadEnter(std::span<const uint8_t> message, Enter& enter) {
	return Read<EnterItem>(ControlKind::Enter, message, enter, [](Enter& one, EnterItem id, ByteReader& v, bool&) {
		if (id != EnterItem::Instance) {
			return false;
		}
		const auto bytes = v.Bytes(one.instance.size());
		std::copy(bytes.begin(), bytes.end(), one.instance.begin());
		return true;
	});
}

size_t WriteLibraryHead(const LibraryHead& head, std::span<uint8_t> out) {
	return Write<HeadItem>(ControlKind::Library, head, out, [&](auto& e, ByteWriter&) {
		e.Add(HeadItem::List).U32(head.list);
		e.Add(HeadItem::Titles).U32(head.titles);
	});
}

bool ReadLibraryHead(std::span<const uint8_t> message, LibraryHead& head) {
	bool       counted = false; // else a list whose size was cut off would be an empty one
	const bool right   = Read<HeadItem>(ControlKind::Library, message, head, [&](LibraryHead& one, HeadItem id, ByteReader& v, bool&) {
		switch (id) {
			case HeadItem::List: one.list = v.U32(); break;
			case HeadItem::Titles:
				one.titles = v.U32();
				counted    = true;
				break;
			default: return false;
		}
		return true;
	});
	head = right && counted ? head : LibraryHead {};
	return right && counted;
}

size_t WriteTitleFacts(const TitleFacts& facts, std::span<uint8_t> out) {
	return Write<TitleItem>(ControlKind::Title, facts, out, [&](auto& e, ByteWriter& w) {
		e.Add(TitleItem::List).U32(facts.list);
		e.Add(TitleItem::Id).Bytes(UpToZero(facts.id));
		e.Add(TitleItem::Name).Bytes(UpToZero(facts.name));
		e.Add(TitleItem::LastPlayed).U64(facts.last_played_s);
		e.Add(TitleItem::Vr).U8(facts.vr ? 1 : 0);
		e.Add(TitleItem::Files).U8(static_cast<uint8_t>(facts.files));
		e.Add(TitleItem::Art);
		for (const uint64_t stamp: std::span(facts.art).first(FIRST_KINDS)) {
			w.U64(stamp);
		}
		if (facts.screen) {
			e.Add(TitleItem::Screen).U8(1);
		}
		if (facts.art[START] != 0) {
			e.Add(TitleItem::Start).U64(facts.art[START]);
		}
	});
}

bool ReadTitleFacts(std::span<const uint8_t> message, TitleFacts& facts) {
	return Read<TitleItem>(ControlKind::Title, message, facts, [](TitleFacts& one, TitleItem id, ByteReader& v, bool& ids) {
		switch (id) {
			case TitleItem::List: one.list = v.U32(); break;
			case TitleItem::Id: ReadId(v, one.id, ids); break;
			case TitleItem::Name: PlainText(v.Rest(), one.name); break;
			case TitleItem::LastPlayed: one.last_played_s = v.U64(); break;
			case TitleItem::Vr: one.vr = v.Flag(); break;
			case TitleItem::Files: one.files = Known(v.U8(), TitleFiles::Away, TitleFiles::Here); break;
			case TitleItem::Art:
				for (uint64_t& stamp: std::span(one.art).first(FIRST_KINDS)) {
					stamp = v.U64();
				}
				break;
			case TitleItem::Screen: one.screen = v.Flag(); break;
			case TitleItem::Start: one.art[START] = v.U64(); break;
			default: return false;
		}
		return true;
	});
}

size_t WriteSystemNow(const SystemNow& now, std::span<uint8_t> out) {
	return Write<NowItem>(ControlKind::Now, now, out, [&](auto& e, ByteWriter& w) {
		e.Add(NowItem::Step).U8(static_cast<uint8_t>(now.step));
		w.U32(now.run);
		e.Add(NowItem::Title).Bytes(UpToZero(now.title));
		e.Add(NowItem::Name).Bytes(UpToZero(now.name));
		e.Add(NowItem::Headset).U8(now.headset ? 1 : 0);
		e.Add(NowItem::TakesApp).U8(now.takes_app ? 1 : 0);
		e.Add(NowItem::OtherApp).U8(now.other_app ? 1 : 0);
		e.Add(NowItem::MayStart).U8(now.may_start ? 1 : 0);
		if (now.second != PlaceTwo::NotOffered) {
			e.Add(NowItem::Second).U8(static_cast<uint8_t>(now.second));
		}
		if (now.watch) {
			e.Add(NowItem::Watch).U8(1);
		}
		if (now.alone) {
			e.Add(NowItem::Alone).U8(1);
		}
		if (now.last) {
			e.Add(NowItem::Last).U8(static_cast<uint8_t>(now.last->why));
			w.U32(now.last->run);
			e.Add(NowItem::LastTitle).Bytes(UpToZero(now.last->title));
			e.Add(NowItem::LastText).Bytes(UpToZero(now.last->text));
		}
	});
}

bool ReadSystemNow(std::span<const uint8_t> message, SystemNow& now) {
	SystemNow::Last last;
	bool            ended = false, stepped = false, named = false;
	bool            right = Read<NowItem>(ControlKind::Now, message, now, [&](SystemNow& one, NowItem id, ByteReader& v, bool& ids) {
		switch (id) {
			case NowItem::Step:
				one.step = Known(v.U8(), RunStep::NoAnswer, RunStep::Loading);
				one.run  = v.U32();
				stepped  = true;
				break;
			case NowItem::Title:
				ReadId(v, one.title, ids);
				named = true;
				break;
			case NowItem::Name: PlainText(v.Rest(), one.name); break;
			case NowItem::Headset: one.headset = v.Flag(); break;
			case NowItem::TakesApp: one.takes_app = v.Flag(); break;
			case NowItem::OtherApp: one.other_app = v.Flag(); break;
			case NowItem::MayStart: one.may_start = v.Flag(); break;
			case NowItem::Second: one.second = Known(v.U8(), PlaceTwo::InVr, PlaceTwo::NotOffered); break;
			case NowItem::Watch: one.watch = v.Flag(); break;
			case NowItem::Alone: one.alone = v.Flag(); break;
			case NowItem::Last:
				last.why = Known(v.U8(), RunEnd::Stopped, RunEnd::Unknown);
				last.run = v.U32();
				ended    = true;
				break;
			case NowItem::LastTitle: ReadId(v, last.title, ids); break;
			case NowItem::LastText: PlainText(v.Rest(), last.text); break;
			default: return false;
		}
		return true;
	});
	if (right && ended) {
		now.last = last;
	}
	right = right && stepped && named && IsRight(now);
	now   = right ? now : SystemNow {};
	return right;
}

size_t WriteStartAsk(const StartAsk& ask, std::span<uint8_t> out) {
	return Write<StartItem>(ControlKind::Start, ask, out, [&](auto& e, ByteWriter&) {
		e.Add(StartItem::Number).U32(ask.number);
		e.Add(StartItem::Title).Bytes(UpToZero(ask.title));
		e.Add(StartItem::On).U8(static_cast<uint8_t>(ask.on));
		e.Add(StartItem::Ends).U32(ask.ends);
	});
}

bool ReadStartAsk(std::span<const uint8_t> message, StartAsk& ask) {
	return Read<StartItem>(ControlKind::Start, message, ask, [](StartAsk& one, StartItem id, ByteReader& v, bool& ids) {
		switch (id) {
			case StartItem::Number: one.number = v.U32(); break;
			case StartItem::Title: ReadId(v, one.title, ids); break;
			case StartItem::On: one.on = Known(v.U8(), PlayOn::InHeadset, PlayOn::AsSet); break;
			case StartItem::Ends: one.ends = v.U32(); break;
			default: return false;
		}
		return true;
	});
}

size_t WriteCloseAsk(const CloseAsk& ask, std::span<uint8_t> out) {
	return Write<CloseItem>(ControlKind::CloseTitle, ask, out, [&](auto& e, ByteWriter&) {
		e.Add(CloseItem::Number).U32(ask.number);
		e.Add(CloseItem::Run).U32(ask.run);
		e.Add(CloseItem::Outside).U8(ask.outside ? 1 : 0);
	});
}

bool ReadCloseAsk(std::span<const uint8_t> message, CloseAsk& ask) {
	return Read<CloseItem>(ControlKind::CloseTitle, message, ask, [](CloseAsk& one, CloseItem id, ByteReader& v, bool&) {
		switch (id) {
			case CloseItem::Number: one.number = v.U32(); break;
			case CloseItem::Run: one.run = v.U32(); break;
			case CloseItem::Outside: one.outside = v.Flag(); break;
			default: return false;
		}
		return true;
	});
}

size_t WriteRunReply(const RunReply& reply, std::span<uint8_t> out) {
	return Write<AnswerItem>(ControlKind::Answer, reply, out, [&](auto& e, ByteWriter&) {
		e.Add(AnswerItem::Number).U32(reply.number);
		e.Add(AnswerItem::What).U8(static_cast<uint8_t>(reply.what));
		e.Add(AnswerItem::Text).Bytes(UpToZero(reply.text));
	});
}

bool ReadRunReply(std::span<const uint8_t> message, RunReply& reply) {
	bool       said  = false; // else one without an answer in it would be a no
	const bool right = Read<AnswerItem>(ControlKind::Answer, message, reply, [&](RunReply& one, AnswerItem id, ByteReader& v, bool&) {
		switch (id) {
			case AnswerItem::Number: one.number = v.U32(); break;
			case AnswerItem::What:
				one.what = Known(v.U8(), RunAnswer::Failed, RunAnswer::Failed);
				one.what = one.what == RunAnswer {0} ? RunAnswer::Failed : one.what;
				said     = true;
				break;
			case AnswerItem::Text: PlainText(v.Rest(), one.text); break;
			default: return false;
		}
		return true;
	});
	reply = right && said ? reply : RunReply {};
	return right && said;
}

size_t WriteArtAsk(const ArtAsk& ask, std::span<uint8_t> out) {
	return Write<ArtAskItem>(ControlKind::ArtAsk, ask, out, [&](auto& e, ByteWriter&) {
		e.Add(ArtAskItem::Number).U32(ask.number);
		e.Add(ArtAskItem::Title).Bytes(UpToZero(ask.title));
		e.Add(ArtAskItem::Kind).U8(static_cast<uint8_t>(ask.kind));
		e.Add(ArtAskItem::Size).U8(static_cast<uint8_t>(ask.size));
		e.Add(ArtAskItem::Jpeg).U8(ask.jpeg ? 1 : 0);
	});
}

bool ReadArtAsk(std::span<const uint8_t> message, ArtAsk& ask) {
	bool       kind = false, size = false;
	const bool right = Read<ArtAskItem>(ControlKind::ArtAsk, message, ask, [&](ArtAsk& one, ArtAskItem id, ByteReader& v, bool& ids) {
		switch (id) {
			case ArtAskItem::Number: one.number = v.U32(); break;
			case ArtAskItem::Title: ReadId(v, one.title, ids); break;
			case ArtAskItem::Kind:
				one.kind = static_cast<ArtKind>(v.U8());
				kind     = true;
				break;
			case ArtAskItem::Size:
				one.size = v.U8() == static_cast<uint8_t>(ArtSize::Small) ? ArtSize::Small : ArtSize::Large;
				size     = true;
				break;
			case ArtAskItem::Jpeg: one.jpeg = v.Flag(); break;
			default: return false;
		}
		return true;
	}) && kind && size;
	ask = right ? ask : ArtAsk {};
	return right;
}

size_t WriteArtHead(const ArtHead& head, std::span<uint8_t> out) {
	return Write<ArtItem>(ControlKind::Art, head, out, [&](auto& e, ByteWriter& w) {
		e.Add(ArtItem::Number).U32(head.number);
		e.Add(ArtItem::Lack).U8(static_cast<uint8_t>(head.lack));
		e.Add(ArtItem::Picture).U16(static_cast<uint16_t>(head.coding));
		w.U32(head.width);
		w.U32(head.height);
		w.U32(head.bytes);
		e.Add(ArtItem::Stamp).U64(head.stamp);
	});
}

bool ReadArtHead(std::span<const uint8_t> message, ArtHead& head) {
	return Read<ArtItem>(ControlKind::Art, message, head, [](ArtHead& one, ArtItem id, ByteReader& v, bool&) {
		switch (id) {
			case ArtItem::Number: one.number = v.U32(); break;
			case ArtItem::Lack: one.lack = Known(v.U8(), ArtLack::ArtLater, ArtLack::NoArt); break;
			case ArtItem::Picture:
				one.coding = static_cast<ArtCoding>(v.U16());
				one.width  = v.U32();
				one.height = v.U32();
				one.bytes  = v.U32();
				break;
			case ArtItem::Stamp: one.stamp = v.U64(); break;
			default: return false;
		}
		return true;
	});
}

size_t WriteArtPiece(const ArtPiece& piece, std::span<uint8_t> out) {
	return Write<PieceItem>(ControlKind::ArtPiece, piece, out, [&](auto& e, ByteWriter&) {
		e.Add(PieceItem::Number).U32(piece.number);
		e.Add(PieceItem::Offset).U32(piece.offset);
		e.Add(PieceItem::Bytes).Bytes(piece.bytes);
	});
}

bool ReadArtPiece(std::span<const uint8_t> message, ArtPiece& piece) {
	bool       placed = false;
	const bool right  = Read<PieceItem>(ControlKind::ArtPiece, message, piece, [&](ArtPiece& one, PieceItem id, ByteReader& v, bool&) {
		switch (id) {
			case PieceItem::Number: one.number = v.U32(); break;
			case PieceItem::Offset:
				one.offset = v.U32();
				placed     = true;
				break;
			case PieceItem::Bytes: one.bytes = v.Rest(); break;
			default: return false;
		}
		return true;
	}) && placed;
	piece = right ? piece : ArtPiece {};
	return right;
}

} // namespace KytyLink
