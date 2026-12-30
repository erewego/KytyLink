#ifndef KYTYLINK_APP_HEADSET_JSON_H_
#define KYTYLINK_APP_HEADSET_JSON_H_

#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace KytyLink {

// A text of JSON (RFC 8259) that nobody vouches for: it is read whole or not at all, and in no more memory than MOST_VALUES need. What is asked for and is not there is a Value too, of which all is empty,
// so that a way into it needs one check at its end.
class Json {
public:
	static constexpr size_t   MOST_BYTES  = size_t {4} << 20u;
	static constexpr size_t   MOST_VALUES = 200000;
	static constexpr uint32_t MOST_DEPTH  = 32;

	enum class Kind : uint8_t { Nothing, Null, False, True, Number, Text, List, Object };

	class Value {
	public:
		Value() = default;

		[[nodiscard]] Kind                  Is() const { return m_of != nullptr ? m_of->m_places[m_at].kind : Kind::Nothing; }
		[[nodiscard]] bool                  IsThere() const { return m_of != nullptr; }
		[[nodiscard]] size_t                Count() const { return Is() == Kind::List || Is() == Kind::Object ? m_of->m_places[m_at].count : 0; }
		[[nodiscard]] Value                 operator[](std::string_view name) const; // of an object. A name that is there twice: the first
		[[nodiscard]] std::vector<Value>    All() const;                             // of a list
		[[nodiscard]] std::vector<std::string> Names() const;                        // of an object
		[[nodiscard]] std::optional<double> Number() const;
		[[nodiscard]] std::string           Text() const;
		// A whole number from 0 to `most`; none: it is something else, or not there.
		[[nodiscard]] std::optional<uint32_t> Whole(uint32_t most) const;
		[[nodiscard]] bool                    True() const { return Is() == Kind::True; }

	private:
		friend class Json;
		Value(const Json* of, uint32_t at): m_of(of), m_at(at) {}

		const Json* m_of = nullptr;
		uint32_t    m_at = 0;
	};

	// `text` has to stay as long as this. False: it is no JSON, or too much of it.
	bool                Read(std::string_view text);
	[[nodiscard]] Value Root() const { return m_places.empty() ? Value {} : Value {this, 0}; }

private:
	struct Place {
		Kind     kind  = Kind::Nothing;
		uint32_t from  = 0; // in the text, without a text's quotes
		uint32_t to    = 0;
		uint32_t next  = 0; // the place after it and all that is in it. What is in it begins right after it; in an object each name stands before its value
		uint32_t count = 0;
	};

	bool ReadValue(uint32_t depth);
	bool ReadText();
	bool ReadNumber();
	bool ReadWord(std::string_view word, Kind kind);
	bool ReadAll(uint32_t depth, bool object);
	void Skip();
	bool Take(char c);

	std::string_view   m_text;
	size_t             m_at = 0;
	std::vector<Place> m_places;
};

} // namespace KytyLink

#endif // KYTYLINK_APP_HEADSET_JSON_H_
