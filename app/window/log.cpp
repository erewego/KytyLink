#ifdef _WIN32
#define _CRT_SECURE_NO_WARNINGS // for fopen
#endif
#include "app/window/log.h"

#include "transport/sleeper.h"

namespace KytyLink {

File OpenToWrite(const std::filesystem::path& path) {
#ifdef _WIN32
	return File(_wfopen(path.c_str(), L"wb"));
#else
	return File(std::fopen(path.c_str(), "wb"));
#endif
}

bool Log::Open(const std::filesystem::path& path) {
	m_file  = OpenToWrite(path);
	m_began = NowUs();
	return Is();
}

void Log::Time() {
	std::fprintf(m_file.get(), "%9.3f  ", static_cast<double>(NowUs() - m_began) / 1e6);
}

} // namespace KytyLink
