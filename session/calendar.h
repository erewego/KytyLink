#ifndef KYTYLINK_SESSION_CALENDAR_H_
#define KYTYLINK_SESSION_CALENDAR_H_

#include <cstdint>

// The clock on the wall, for what a player reads in a list. It can be set back or be years off, so nothing is measured with it: that is NowUs.
namespace KytyLink {

uint64_t WallSeconds(); // since 1970

// So many midnights are between the two, here where this machine is: 0 is today. -1: it cannot be told, because one of them is 0 or before there was a KytyLink, so that
// the clock was wrong (a machine without a battery begins in 1970 or in the year of its firmware), or because `then_s` is a day that is still to come.
int DaysBetween(uint64_t then_s, uint64_t now_s);

} // namespace KytyLink

#endif // KYTYLINK_SESSION_CALENDAR_H_
