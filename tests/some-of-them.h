#ifndef KYTYLINK_TESTS_SOME_OF_THEM_H_
#define KYTYLINK_TESTS_SOME_OF_THEM_H_

#include <cctype>
#include <cstdlib>
#include <string>
#include <string_view>

// A long test program is run in parts beside each other: "PROGRAM 2/4" does the second, sixth, tenth ... of its tests, "PROGRAM NAME" the one of that name,
// and without anything it does all.
class SomeOfThem {
public:
	SomeOfThem(int argc, char** argv): m_name(argc > 1 ? argv[1] : "") {
		const auto slash = m_name.find('/');
		if (slash != std::string::npos && slash != 0 && std::isdigit(static_cast<unsigned char>(m_name[0])) != 0) {
			m_part  = std::strtoul(m_name.c_str(), nullptr, 10);
			m_parts = std::strtoul(m_name.c_str() + slash + 1, nullptr, 10);
			m_name.clear();
			if (m_part == 0 || m_part > m_parts) { // a wrong number must not pass as "nothing failed"
				std::abort();
			}
		}
	}

	// For each test once, in the same order each time.
	bool Next(std::string_view name) { return m_count++ % m_parts == m_part - 1 && (m_name.empty() || name == m_name); }
	[[nodiscard]] bool All() const { return m_name.empty(); }

private:
	std::string   m_name;
	unsigned long m_part  = 1;
	unsigned long m_parts = 1;
	unsigned long m_count = 0;
};

#endif // KYTYLINK_TESTS_SOME_OF_THEM_H_
