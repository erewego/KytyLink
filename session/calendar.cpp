#include "session/calendar.h"

#include <algorithm>
#include <chrono>
#include <ctime>
#include <optional>

namespace KytyLink {

namespace {

constexpr uint64_t FIRST_S = 1733011200; // December 2024: long before anybody was paired

std::optional<std::chrono::sys_days> DayOf(uint64_t seconds) {
	constexpr uint64_t YEAR_3000 = 32503680000; // Windows knows no day after that
	const auto         time      = static_cast<std::time_t>(std::min(seconds, YEAR_3000));
	std::tm            here      = {};
#ifdef _WIN32
	const bool ok = localtime_s(&here, &time) == 0;
#else
	const bool ok = localtime_r(&time, &here) != nullptr;
#endif
	if (!ok) {
		return {};
	}
	return std::chrono::sys_days(std::chrono::year(here.tm_year + 1900) / (here.tm_mon + 1) / here.tm_mday);
}

} // namespace

uint64_t WallSeconds() {
	return static_cast<uint64_t>(std::max<int64_t>(std::chrono::duration_cast<std::chrono::seconds>(std::chrono::system_clock::now().time_since_epoch()).count(), 0));
}

int DaysBetween(uint64_t then_s, uint64_t now_s) {
	const auto then = DayOf(then_s), now = DayOf(now_s);
	if (std::min(then_s, now_s) < FIRST_S || !then || !now || *then > *now) {
		return -1;
	}
	return static_cast<int>((*now - *then).count());
}

} // namespace KytyLink
