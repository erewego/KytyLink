#include "app/headset/json.h"

#include <cmath>
#include <utility>

namespace KytyLink {

namespace {

bool IsDigit(char c) {
	return c >= '0' && c <= '9';
}

int HexOf(char c) {
	return IsDigit(c) ? c - '0' : c >= 'a' && c <= 'f' ? c - 'a' + 10 : c >= 'A' && c <= 'F' ? c - 'A' + 10 : -1;
}

// Four digits; they were looked at when it was read.
uint32_t Four(std::string_view text, size_t at) {
	uint32_t code = 0;
	for (size_t i = 0; i < 4 && at + i < text.size(); i++) {
		code = code * 16 + static_cast<uint32_t>(HexOf(text[at + i]));
	}
	return code;
}

void Append(std::string& to, uint32_t code) {
	if (code < 0x80) {
		to += static_cast<char>(code);
		return;
	}
	if (code < 0x800) {
		to += static_cast<char>(0xC0u | code >> 6u);
	} else {
		if (code < 0x10000) {
			to += static_cast<char>(0xE0u | code >> 12u);
		} else {
			to += static_cast<char>(0xF0u | code >> 18u);
			to += static_cast<char>(0x80u | (code >> 12u & 63u));
		}
		to += static_cast<char>(0x80u | (code >> 6u & 63u));
	}
	to += static_cast<char>(0x80u | (code & 63u));
}

std::string Plain(std::string_view text) {
	std::string plain;
	plain.reserve(text.size());
	for (size_t i = 0; i < text.size(); i++) {
		if (text[i] != '\\') {
			plain += text[i];
			continue;
		}
		switch (text[++i]) {
			case 'b': plain += '\b'; break;
			case 'f': plain += '\f'; break;
			case 'n': plain += '\n'; break;
			case 'r': plain += '\r'; break;
			case 't': plain += '\t'; break;
			case 'u': {
				uint32_t code = Four(text, i + 1);
				i += 4;
				if (code >= 0xD800 && code < 0xDC00 && i + 6 < text.size() && text[i + 1] == '\\' && text[i + 2] == 'u') {
					if (const uint32_t low = Four(text, i + 3); low >= 0xDC00 && low < 0xE000) {
						code = 0x10000 + (code - 0xD800) * 0x400 + (low - 0xDC00);
						i += 6;
					}
				}
				Append(plain, code >= 0xD800 && code < 0xE000 ? 0xFFFD : code); // (half of a pair is no letter)
				break;
			}
			default: plain += text[i]; break;
		}
	}
	return plain;
}

} // namespace

bool Json::Read(std::string_view text) {
	m_places.clear();
	m_text  = text;
	m_at    = 0;
	bool ok = text.size() <= MOST_BYTES && ReadValue(0);
	Skip();
	ok = ok && m_at == m_text.size();
	if (!ok) {
		m_places.clear();
	}
	return ok;
}

void Json::Skip() {
	while (m_at < m_text.size() && (m_text[m_at] == ' ' || m_text[m_at] == '\t' || m_text[m_at] == '\n' || m_text[m_at] == '\r')) {
		m_at++;
	}
}

bool Json::Take(char c) {
	Skip();
	const bool is = m_at < m_text.size() && m_text[m_at] == c;
	m_at += is ? 1 : 0;
	return is;
}

bool Json::ReadValue(uint32_t depth) {
	Skip();
	if (m_at >= m_text.size() || m_places.size() >= MOST_VALUES || depth > MOST_DEPTH) {
		return false;
	}
	const size_t place = m_places.size();
	bool         ok    = false;
	switch (m_text[m_at]) {
		case '{': ok = ReadAll(depth, true); break;
		case '[': ok = ReadAll(depth, false); break;
		case '"': ok = ReadText(); break;
		case 't': ok = ReadWord("true", Kind::True); break;
		case 'f': ok = ReadWord("false", Kind::False); break;
		case 'n': ok = ReadWord("null", Kind::Null); break;
		default: ok = ReadNumber(); break;
	}
	if (ok) {
		m_places[place].next = static_cast<uint32_t>(m_places.size());
	}
	return ok;
}

bool Json::ReadAll(uint32_t depth, bool object) {
	const size_t place = m_places.size();
	m_places.push_back({.kind = object ? Kind::Object : Kind::List});
	m_at++;
	const char end = object ? '}' : ']';
	if (Take(end)) {
		return true;
	}
	do {
		Skip();
		if (object && (m_at >= m_text.size() || m_text[m_at] != '"' || m_places.size() >= MOST_VALUES || !ReadText() || !Take(':'))) {
			return false;
		}
		if (!ReadValue(depth + 1)) {
			return false;
		}
		m_places[place].count++;
	} while (Take(','));
	return Take(end);
}

bool Json::ReadWord(std::string_view word, Kind kind) {
	if (m_text.substr(m_at, word.size()) != word) {
		return false;
	}
	m_at += word.size();
	m_places.push_back({.kind = kind});
	return true;
}

bool Json::ReadText() {
	const auto from = static_cast<uint32_t>(++m_at);
	for (; m_at < m_text.size() && m_text[m_at] != '"'; m_at++) {
		if (static_cast<unsigned char>(m_text[m_at]) < 0x20) {
			return false;
		}
		if (m_text[m_at] != '\\') {
			continue;
		}
		if (++m_at >= m_text.size() || std::string_view("\"\\/bfnrtu").find(m_text[m_at]) == std::string_view::npos) {
			return false;
		}
		if (m_text[m_at] == 'u') {
			for (size_t i = 1; i <= 4; i++) {
				if (m_at + i >= m_text.size() || HexOf(m_text[m_at + i]) < 0) {
					return false;
				}
			}
			m_at += 4;
		}
	}
	if (m_at >= m_text.size()) {
		return false;
	}
	m_places.push_back({.kind = Kind::Text, .from = from, .to = static_cast<uint32_t>(m_at++), .next = static_cast<uint32_t>(m_places.size() + 1)});
	return true;
}

bool Json::ReadNumber() {
	const auto from   = static_cast<uint32_t>(m_at);
	const auto digits = [this] {
		const size_t first = m_at;
		while (m_at < m_text.size() && IsDigit(m_text[m_at])) {
			m_at++;
		}
		return m_at - first;
	};
	const auto is = [this](char c) { return m_at < m_text.size() && m_text[m_at] == c; };
	m_at += is('-') ? 1 : 0;
	const bool   zero  = is('0');
	const size_t whole = digits();
	if (whole == 0 || (zero && whole != 1)) {
		return false;
	}
	if (is('.')) {
		m_at++;
		if (digits() == 0) {
			return false;
		}
	}
	if (is('e') || is('E')) {
		m_at++;
		m_at += is('+') || is('-') ? 1 : 0;
		if (digits() == 0) {
			return false;
		}
	}
	m_places.push_back({.kind = Kind::Number, .from = from, .to = static_cast<uint32_t>(m_at)});
	return true;
}

Json::Value Json::Value::operator[](std::string_view name) const {
	if (Is() != Kind::Object) {
		return {};
	}
	const auto& places = m_of->m_places;
	uint32_t    at     = m_at + 1;
	for (uint32_t i = 0; i < places[m_at].count; i++) {
		const auto raw = m_of->m_text.substr(places[at].from, places[at].to - places[at].from);
		if (raw == name || (raw.find('\\') != std::string_view::npos && Plain(raw) == name)) {
			return {m_of, at + 1};
		}
		at = places[at + 1].next;
	}
	return {};
}

std::vector<Json::Value> Json::Value::All() const {
	std::vector<Value> all;
	if (Is() == Kind::List) {
		const auto& places = m_of->m_places;
		all.reserve(places[m_at].count);
		for (uint32_t i = 0, at = m_at + 1; i < places[m_at].count; i++, at = places[at].next) {
			all.push_back({m_of, at});
		}
	}
	return all;
}

std::vector<std::string> Json::Value::Names() const {
	std::vector<std::string> all;
	if (Is() == Kind::Object) {
		const auto& places = m_of->m_places;
		for (uint32_t i = 0, at = m_at + 1; i < places[m_at].count; i++, at = places[at + 1].next) {
			all.push_back(Plain(m_of->m_text.substr(places[at].from, places[at].to - places[at].from)));
		}
	}
	return all;
}

std::string Json::Value::Text() const {
	return Is() != Kind::Text ? std::string() : Plain(m_of->m_text.substr(m_of->m_places[m_at].from, m_of->m_places[m_at].to - m_of->m_places[m_at].from));
}

// Not by the C library, for which a comma may be the point.
std::optional<double> Json::Value::Number() const {
	if (Is() != Kind::Number) {
		return std::nullopt;
	}
	constexpr int MOST_POWER = 400; // more is endless or nothing in any case
	const auto    text       = m_of->m_text.substr(m_of->m_places[m_at].from, m_of->m_places[m_at].to - m_of->m_places[m_at].from);
	double        value      = 0;
	int           power      = 0;
	size_t        i          = text[0] == '-' ? 1 : 0;
	bool          behind     = false; // the point
	for (; i < text.size() && (IsDigit(text[i]) || text[i] == '.'); i++) {
		if (text[i] == '.') {
			behind = true;
		} else if (value < 1e17) {
			value = value * 10 + (text[i] - '0');
			power -= behind ? 1 : 0;
		} else {
			power += behind ? 0 : 1;
		}
	}
	if (i < text.size()) {
		const bool less = text[++i] == '-';
		i += less || text[i] == '+' ? 1 : 0;
		int more = 0;
		for (; i < text.size(); i++) {
			more = more < 100000 ? more * 10 + (text[i] - '0') : more;
		}
		power += less ? -more : more;
	}
	if (value != 0 && power != 0) {
		value = power > MOST_POWER ? HUGE_VAL : power < -MOST_POWER ? 0 : power > 0 ? value * std::pow(10.0, power) : value / std::pow(10.0, -power);
	}
	return text[0] == '-' ? -value : value;
}

std::optional<uint32_t> Json::Value::Whole(uint32_t most) const {
	const auto number = Number();
	return number && *number >= 0 && *number <= static_cast<double>(most) && *number == std::floor(*number) ? std::optional(static_cast<uint32_t>(*number)) : std::nullopt;
}

} // namespace KytyLink
