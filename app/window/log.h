#ifndef KYTYLINK_APP_WINDOW_LOG_H_
#define KYTYLINK_APP_WINDOW_LOG_H_

#include <cstdint>
#include <cstdio>
#include <filesystem>
#include <memory>

namespace KytyLink {

struct CloseFile {
	void operator()(std::FILE* file) const { std::fclose(file); }
};
using File = std::unique_ptr<std::FILE, CloseFile>;

File OpenToWrite(const std::filesystem::path& path);

// Lines with the seconds since it was opened. Without a file they go nowhere.
class Log {
public:
	bool               Open(const std::filesystem::path& path);
	[[nodiscard]] bool Is() const { return m_file != nullptr; }

	template <typename... T>
	void Line(const char* format, T... values) {
		if (m_file != nullptr) {
			Time();
			std::fprintf(m_file.get(), format, values...);
			std::fputc('\n', m_file.get());
			std::fflush(m_file.get()); // so that all is there after a crash
		}
	}
	void Line(const char* text) { Line("%s", text); }

private:
	void Time();

	File     m_file;
	uint64_t m_began = 0;
};

} // namespace KytyLink

#endif // KYTYLINK_APP_WINDOW_LOG_H_
