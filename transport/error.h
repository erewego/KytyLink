#ifndef KYTYLINK_TRANSPORT_ERROR_H_
#define KYTYLINK_TRANSPORT_ERROR_H_

#include <array>

namespace KytyLink {

// What went wrong, in words for a log or a status line.
class Error {
public:
	void Set(const char* what) { Set(what, 0); }
	// "what: why", from the number that the system gave.
	void Set(const char* what, int system_code);
	void Clear() { m_text[0] = '\0'; }

	[[nodiscard]] bool        Any() const { return m_text[0] != '\0'; }
	[[nodiscard]] const char* Text() const { return m_text.data(); }

private:
	std::array<char, 160> m_text = {};
};

} // namespace KytyLink

#endif // KYTYLINK_TRANSPORT_ERROR_H_
