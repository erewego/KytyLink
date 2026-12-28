#include "protocol/multicastDns.h"

#include "protocol/text.h"

#include <algorithm>
#include <string_view>

namespace KytyLink {

namespace {

constexpr uint16_t CLASS_IN    = 1;
constexpr uint16_t CLASS_ANY   = 255;
constexpr uint16_t FLUSH       = 0x8000; // in an answer: forget what you had. In a question: answer me alone
constexpr uint16_t IS_ANSWER   = 0x8000;
constexpr uint16_t NOT_PLAIN   = 0x7800; // another kind of message than a question
constexpr uint16_t FAILED      = 0x000f;
constexpr uint16_t AUTHORITY   = 0x0400;
constexpr size_t   MOST_NAME   = 255; // RFC 1035
constexpr int      MOST_STEPS  = 64;  // parts and references of a name. A real one has less than ten
constexpr uint32_t PLAIN_S     = 10;  // for one who does not hear that we go
constexpr uint32_t PLACE_S     = 120; // RFC 6762, 10: what has to do with a machine
constexpr uint32_t OTHER_S     = 4500;
constexpr size_t   MARK_DIGITS = 16;

enum class Type : uint16_t { A = 1, Ptr = 12, Txt = 16, Aaaa = 28, Srv = 33, Any = 255 };

constexpr std::string_view BEFORE_MARK = "kytylink-";

// A name as it stands in a packet: each part with its length in front, and a zero at the end. In small letters, for names count as the same in both.
struct Name {
	std::array<uint8_t, MOST_NAME> bytes = {};
	size_t                         size  = 0;

	void Part(std::string_view part) {
		bytes[size++] = static_cast<uint8_t>(part.size());
		for (const char c: part) {
			bytes[size++] = static_cast<uint8_t>(c);
		}
	}
	Name& End() {
		bytes[size++] = 0;
		return *this;
	}
	bool operator==(const Name& other) const { return size == other.size && std::equal(bytes.begin(), bytes.begin() + static_cast<std::ptrdiff_t>(size), other.bytes.begin()); }
};

void ServiceParts(Name& name) {
	name.Part("_kytylink");
	name.Part("_tcp");
	name.Part("local");
}

Name ServiceName() {
	Name name;
	ServiceParts(name);
	return name.End();
}

Name KindsName() { // RFC 6763, 9
	Name name;
	name.Part("_services");
	name.Part("_dns-sd");
	name.Part("_udp");
	name.Part("local");
	return name.End();
}

struct OurNames {
	std::array<char, BEFORE_MARK.size() + MARK_DIGITS> label = {};
	Name                                               instance;
	Name                                               machine;

	explicit OurNames(std::span<const char, 17> mark) {
		std::copy(BEFORE_MARK.begin(), BEFORE_MARK.end(), label.begin());
		std::copy_n(mark.begin(), MARK_DIGITS, label.begin() + BEFORE_MARK.size());
		instance.Part(Label());
		ServiceParts(instance);
		instance.End();
		machine.Part(Label());
		machine.Part("local");
		machine.End();
	}
	[[nodiscard]] std::string_view Label() const { return {label.data(), label.size()}; }
};

// DNS has the highest byte first.
class Reader {
public:
	explicit Reader(std::span<const uint8_t> packet): m_packet(packet) {}

	uint16_t U16() {
		const auto b = Bytes(2);
		return b.empty() ? uint16_t {0} : static_cast<uint16_t>(b[0] << 8u | b[1]);
	}
	uint32_t U32() {
		const uint32_t high = U16();
		return high << 16u | U16();
	}
	std::span<const uint8_t> Bytes(size_t size) {
		m_ok = m_ok && size <= m_packet.size() - m_at;
		if (!m_ok) {
			return {};
		}
		const auto part = m_packet.subspan(m_at, size);
		m_at += size;
		return part;
	}
	// `whole`: it has no reference to an earlier place in the packet.
	Name ReadName(bool* whole = nullptr) {
		Name   name;
		size_t at     = m_at;
		size_t lowest = m_at; // each reference has to go further back than all before it: so there is no circle
		bool   jumped = false;
		for (int steps = 0; m_ok && steps < MOST_STEPS; steps++) {
			if (at >= m_packet.size()) {
				break;
			}
			const uint8_t size = m_packet[at];
			if (size >= 0xc0) {
				if (at + 1 >= m_packet.size()) {
					break;
				}
				const size_t to = (size & 0x3fu) << 8u | m_packet[at + 1];
				if (!jumped) {
					m_at   = at + 2;
					jumped = true;
				}
				if (to >= lowest) {
					break;
				}
				at = lowest = to;
				continue;
			}
			if (size >= 0x40 || at + 1 + size > m_packet.size() || name.size + 1 + size > MOST_NAME) {
				break;
			}
			name.bytes[name.size++] = size;
			for (size_t i = 0; i < size; i++) {
				const uint8_t c         = m_packet[at + 1 + i];
				name.bytes[name.size++] = c >= 'A' && c <= 'Z' ? static_cast<uint8_t>(c + 32) : c;
			}
			at += 1 + size;
			if (size == 0) {
				if (!jumped) {
					m_at = at;
				}
				if (whole != nullptr) {
					*whole = !jumped;
				}
				return name;
			}
		}
		m_ok = false;
		return {};
	}
	void Skip(size_t to) { m_at = to; }

	[[nodiscard]] bool   Ok() const { return m_ok; }
	[[nodiscard]] size_t At() const { return m_at; }

private:
	std::span<const uint8_t> m_packet;
	size_t                   m_at = 0;
	bool                     m_ok = true;
};

struct Head {
	uint16_t id, flags, questions, answers, authorities, others;

	explicit Head(Reader& r): id(r.U16()), flags(r.U16()), questions(r.U16()), answers(r.U16()), authorities(r.U16()), others(r.U16()) {}
};

struct Record {
	Name     name;
	Type     type = Type::Any;
	uint16_t in   = 0;
	uint32_t ttl  = 0;
	size_t   at   = 0; // of what it says
	size_t   size = 0;

	explicit Record(Reader& r): name(r.ReadName()), type(static_cast<Type>(r.U16())), in(r.U16()), ttl(r.U32()), size(r.U16()) {
		at = r.At();
		r.Bytes(size);
	}
};

class Writer {
public:
	explicit Writer(std::span<uint8_t> out): m_out(out) {}

	void U8(uint8_t v) {
		m_ok = m_ok && m_at < m_out.size();
		if (m_ok) {
			m_out[m_at++] = v;
		}
	}
	void U16(size_t v) {
		U8(static_cast<uint8_t>(v >> 8u));
		U8(static_cast<uint8_t>(v));
	}
	void U32(uint32_t v) {
		U16(v >> 16u);
		U16(v & 0xffffu);
	}
	void Bytes(std::span<const uint8_t> v) {
		for (const uint8_t b: v) {
			U8(b);
		}
	}
	void Text(std::string_view key, std::string_view value) {
		U8(static_cast<uint8_t>(key.size() + value.size()));
		Bytes({reinterpret_cast<const uint8_t*>(key.data()), key.size()});
		Bytes({reinterpret_cast<const uint8_t*>(value.data()), value.size()});
	}
	// A name, or as much of its end as stands in the packet already is only referred to (RFC 1035, 4.1.4).
	void To(const Name& name) {
		for (size_t from = 0; name.bytes[from] != 0; from += 1 + size_t {name.bytes[from]}) {
			const auto rest  = std::span(name.bytes).subspan(from, name.size - from);
			const auto known = std::find_if(m_names.begin(), m_names.begin() + static_cast<std::ptrdiff_t>(m_known), [&](const Written& w) {
				return w.name.size == rest.size() && std::equal(rest.begin(), rest.end(), w.name.bytes.begin());
			});
			if (known != m_names.begin() + static_cast<std::ptrdiff_t>(m_known)) {
				U16(0xc000u | known->at);
				return;
			}
			if (m_known < m_names.size()) {
				auto& w     = m_names[m_known++];
				w.at        = m_at;
				w.name.size = rest.size();
				std::copy(rest.begin(), rest.end(), w.name.bytes.begin());
			}
			Bytes(rest.first(1 + size_t {rest[0]}));
		}
		U8(0);
	}
	// Where a reference may not stand: RFC 6762, 18.14.
	void Whole(const Name& name) { Bytes(std::span(name.bytes).first(name.size)); }

	// One record: what `fill` writes is what it says.
	template <typename Fill>
	void Record(const Name& name, Type type, uint16_t in, uint32_t ttl, Fill fill) {
		To(name);
		U16(static_cast<uint16_t>(type));
		U16(in);
		U32(ttl);
		const size_t at = m_at;
		U16(0);
		fill();
		Over(at, m_at - at - 2);
	}
	void Over(size_t at, size_t v) {
		if (m_ok) {
			m_out[at]     = static_cast<uint8_t>(v >> 8u);
			m_out[at + 1] = static_cast<uint8_t>(v);
		}
	}
	[[nodiscard]] size_t Size() const { return m_ok ? m_at : 0; }

private:
	struct Written {
		Name   name;
		size_t at = 0;
	};

	std::span<uint8_t>     m_out;
	size_t                 m_at = 0;
	bool                   m_ok = true;
	std::array<Written, 8> m_names;
	size_t                 m_known = 0;
};

uint8_t Wants(Type type, uint8_t there) {
	switch (type) {
		case Type::Any: return there;
		case Type::Ptr: return there & (DnsAsked::Pointer | DnsAsked::Kinds);
		case Type::Srv: return there & DnsAsked::Service;
		case Type::Txt: return there & DnsAsked::Text;
		case Type::A: return there & DnsAsked::Place4;
		case Type::Aaaa: return there & DnsAsked::Place6;
	}
	return 0;
}

std::string_view View(std::span<const char> text) {
	return {text.data(), static_cast<size_t>(std::find(text.begin(), text.end(), '\0') - text.begin())};
}

bool IsMark(std::string_view text) {
	return text.size() == MARK_DIGITS && std::all_of(text.begin(), text.end(), [](char c) { return (c >= '0' && c <= '9') || (c >= 'a' && c <= 'f'); });
}

// "key=value" of a TXT record. False: it has not this one.
bool Value(std::string_view text, std::string_view key, std::string_view& value) {
	const auto small = [](char c) { return c >= 'A' && c <= 'Z' ? static_cast<char>(c + 32) : c; };
	if (text.size() <= key.size() || text[key.size()] != '=' ||
	    !std::equal(key.begin(), key.end(), text.begin(), [&](char a, char b) { return a == small(b); })) {
		return false;
	}
	value = text.substr(key.size() + 1);
	return true;
}

bool ReadText(std::span<const uint8_t> text, HostSaid& host) {
	bool version = false, mark = false, name = false; // the first of each counts
	while (!text.empty()) {
		const size_t size = text[0];
		if (size + 1 > text.size()) {
			return false;
		}
		const std::string_view one(reinterpret_cast<const char*>(text.data()) + 1, size);
		std::string_view       value;
		if (!version && Value(one, "v", value)) {
			version         = !value.empty() && value.size() <= 4 && std::all_of(value.begin(), value.end(), [](char c) { return c >= '0' && c <= '9'; });
			uint16_t number = 0;
			for (const char c: value.substr(0, 4)) {
				number = static_cast<uint16_t>(number * 10 + (c - '0'));
			}
			if (!version) {
				return false;
			}
			host.version = number;
		} else if (!mark && Value(one, "id", value)) {
			if (!IsMark(value)) {
				return false;
			}
			mark = true;
			std::copy(value.begin(), value.end(), host.mark.begin());
		} else if (!name && Value(one, "name", value)) {
			name = true;
			PlainText({reinterpret_cast<const uint8_t*>(value.data()), value.size()}, host.name);
		}
		text = text.subspan(size + 1);
	}
	return version && mark;
}

} // namespace

size_t WriteQuestion(uint16_t id, std::span<uint8_t> out) {
	Writer w(out);
	w.U16(id);
	w.U16(0);
	w.U16(1);
	w.U16(0);
	w.U32(0);
	w.To(ServiceName());
	w.U16(static_cast<uint16_t>(Type::Ptr));
	w.U16(CLASS_IN);
	return w.Size();
}

DnsAsked ReadQuestion(std::span<const uint8_t> packet, std::span<const char, 17> mark) {
	Reader     r(packet);
	const Head head(r);
	DnsAsked   asked;
	if (!r.Ok() || (head.flags & (IS_ANSWER | NOT_PLAIN | FAILED)) != 0) {
		return {};
	}
	asked.id = head.id;
	const OurNames ours(mark);
	const Name     service = ServiceName(), kinds = KindsName();
	for (uint32_t i = 0; i < head.questions && r.Ok(); i++) {
		const size_t at    = r.At();
		bool         whole = false;
		const Name   name  = r.ReadName(&whole);
		const auto   type  = static_cast<Type>(r.U16());
		const auto   in    = static_cast<uint16_t>(r.U16() & ~FLUSH);
		if (!r.Ok() || (in != CLASS_IN && in != CLASS_ANY)) {
			continue;
		}
		const int there = name == service        ? DnsAsked::Pointer
		                  : name == ours.instance ? DnsAsked::Service | DnsAsked::Text
		                  : name == ours.machine  ? DnsAsked::Place4 | DnsAsked::Place6
		                  : name == kinds         ? DnsAsked::Kinds
		                                          : 0;
		const uint8_t wanted = Wants(type, static_cast<uint8_t>(there));
		if (wanted != 0 && asked.records == 0) {
			asked.question = packet.subspan(at, r.At() - at);
			asked.whole    = whole;
		}
		asked.records |= wanted;
	}
	for (uint32_t i = 0; i < head.answers && r.Ok() && asked.records != 0; i++) { // 7.1: what he knows, and will for a while
		const Record known(r);
		if (!r.Ok() || known.type != Type::Ptr || known.name != service || known.ttl < OTHER_S / 2) {
			continue;
		}
		Reader inside(packet);
		inside.Skip(known.at);
		if (inside.ReadName() == ours.instance) {
			asked.records &= static_cast<uint8_t>(~DnsAsked::Pointer);
		}
	}
	return r.Ok() ? asked : DnsAsked {};
}

size_t WriteAnswer(DnsTo to, const DnsAsked& asked, const HostSaid& host, std::span<const DnsPlace> places, std::span<uint8_t> out) {
	if (!IsMark(View(host.mark)) || host.port == 0 || (to == DnsTo::One && !asked.whole)) {
		return 0;
	}
	const bool     one = to == DnsTo::One;
	const OurNames ours(std::span<const char, 17>(host.mark));
	const Name     service = ServiceName();
	const uint8_t  first   = to == DnsTo::Bye ? uint8_t {DnsAsked::Pointer} : asked.records;
	const auto     ttl     = [&](uint32_t s) { return to == DnsTo::Bye ? 0 : one ? std::min(s, PLAIN_S) : s; };
	const auto     own     = static_cast<uint16_t>(one ? CLASS_IN : CLASS_IN | FLUSH); // of those names that are ours alone
	places                 = places.first(std::min(places.size(), MOST_DNS_PLACES));
	Writer w(out);
	w.U16(one ? asked.id : 0);
	w.U16(IS_ANSWER | AUTHORITY);
	w.U16(one ? 1 : 0);
	w.U16(0);
	w.U32(0);
	if (one) {
		w.Bytes(asked.question);
	}
	size_t     count[2] = {};
	const auto write    = [&](bool wanted) {
		const auto has = [&](DnsAsked::Record what) { return ((first & what) != 0) == wanted; };
		auto&      n   = count[wanted ? 0 : 1];
		if ((first & DnsAsked::Kinds) != 0 && wanted) {
			w.Record(KindsName(), Type::Ptr, CLASS_IN, ttl(OTHER_S), [&] { w.To(service); });
			n++;
		}
		if (has(DnsAsked::Pointer)) {
			w.Record(service, Type::Ptr, CLASS_IN, ttl(OTHER_S), [&] { w.To(ours.instance); });
			n++;
		}
		if (to == DnsTo::Bye) {
			return;
		}
		if (has(DnsAsked::Service)) {
			w.Record(ours.instance, Type::Srv, own, ttl(PLACE_S), [&] {
				w.U32(0); // no priority, no weight
				w.U16(host.port);
				w.Whole(ours.machine);
			});
			n++;
		}
		if (has(DnsAsked::Text)) {
			w.Record(ours.instance, Type::Txt, own, ttl(OTHER_S), [&] {
				std::array<char, 6> digits  = {};
				size_t              from    = digits.size();
				uint32_t            version = host.version;
				do {
					digits[--from] = static_cast<char>('0' + version % 10);
					version /= 10;
				} while (version != 0);
				w.Text("v=", std::string_view(digits.data(), digits.size()).substr(from));
				w.Text("id=", View(host.mark));
				w.Text("name=", View(host.name));
			});
			n++;
		}
		for (const auto& place: places) {
			if (has(place.v6 ? DnsAsked::Place6 : DnsAsked::Place4)) {
				w.Record(ours.machine, place.v6 ? Type::Aaaa : Type::A, own, ttl(PLACE_S), [&] { w.Bytes(std::span(place.bytes).first(place.v6 ? 16 : 4)); });
				n++;
			}
		}
	};
	write(true);
	if (count[0] == 0) { // asked for an address of a kind that there is none of: 6.1 would have us say so, which only asks for more
		return 0;
	}
	write(false);
	w.Over(6, count[0]);
	w.Over(10, count[1]);
	return w.Size();
}

bool ReadAnswer(std::span<const uint8_t> packet, uint16_t id, HostSaid& host) {
	Reader     r(packet);
	const Head head(r);
	host = {};
	if (!r.Ok() || head.id != id || (head.flags & IS_ANSWER) == 0 || (head.flags & (NOT_PLAIN | FAILED)) != 0) {
		return false;
	}
	for (uint32_t i = 0; i < head.questions && r.Ok(); i++) {
		r.ReadName();
		r.U32();
	}
	// The three records may stand in any order, so each is kept until all are here.
	HostSaid       said;
	const Name     service = ServiceName();
	Name           pointed, served, told;
	const uint32_t records = uint32_t {head.answers} + head.authorities + head.others;
	for (uint32_t i = 0; i < records && r.Ok(); i++) {
		const Record record(r);
		if (!r.Ok()) {
			break;
		}
		if ((record.in & ~FLUSH) != CLASS_IN || record.ttl == 0) {
			continue;
		}
		if (record.type == Type::Ptr && record.name == service && pointed.size == 0) {
			Reader inside(packet);
			inside.Skip(record.at);
			pointed = inside.ReadName();
		} else if (record.type == Type::Srv && served.size == 0 && record.size > 6) {
			Reader inside(packet);
			inside.Skip(record.at + 4);
			said.port = inside.U16();
			served    = record.name;
		} else if (record.type == Type::Txt && told.size == 0) {
			if (!ReadText(packet.subspan(record.at, record.size), said)) {
				return false;
			}
			told = record.name;
		}
	}
	if (!r.Ok() || said.port == 0 || told.size == 0 || pointed.size == 0 || pointed != served || pointed != told ||
	    pointed != OurNames(std::span<const char, 17>(said.mark)).instance) {
		return false;
	}
	host = said;
	return true;
}

} // namespace KytyLink
