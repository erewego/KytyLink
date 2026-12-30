#ifndef KYTYLINK_SESSION_FKATFILE_H_
#define KYTYLINK_SESSION_FKATFILE_H_

#include "app/playerFeed.h"
#include "protocol/agreement.h"
#include "protocol/fkat.h"

#include <cstdint>
#include <cstdio>

namespace KytyLink {

// What an app writes for tools/fkat.py: when each picture came and was shown, and what its marks said (protocol/fkat.h). A line for each, of words with a space between
// them. Times are in microseconds, of this machine's clock but where it is said otherwise:
//
//   kytylink fkat 1
//   picture NUMBER FRAME SENT WHOLE TAKEN SHOWN MISSING APART TRIP WIDTH HEIGHT CODEC COLOUR BYTES DUE PACED
//       when it was handed to the screen. NUMBER: of this connection. FRAME: the host's number of it. SENT: when the host began to send it, by the host's clock. APART: this clock less the
//       host's, right to within half of TRIP, the shortest way there and back lately. 0 where something is not known. DUE: when the host gave it to its
//       own screen, the lowest 32 bits of its clock, "-": it did not say. PACED: 1: it was let wait for that if it was early
//   agreed AT WIDTH HEIGHT RATE BYTES     what the host says that it will send (Agreement), when that is another: pictures in 1000 s, and bytes of one at most
//   seen NUMBER AT              the screen began with it then; 0: never
//   mark NUMBER real FRAME 0 0 SHOWN AT BAR WIDE WORST
//   mark NUMBER made FRAME BEFORE PHASE SHOWN AT BAR WIDE WORST     as FkatMark has it; BAR and WIDE in cells, "-": there is none
//   mark NUMBER none|broken - - - - - BAR WIDE -                    there is no strip, or it cannot be read
//   edge NUMBER whole|torn READ FROM:real|made:SHOWN ...       the bar at the left edge: so many of its segments were read, and from FROM on, in thousandths of the height from the top, it
//                               is that picture, by the low 5 bits of SHOWN. "whole" has one such part, "torn" two or more
//   edge NUMBER none|unread READ                               there is no bar, or too little of it can be read
//
// One caller at a time.
class FkatFile {
public:
	static constexpr uint64_t MOST_LINES = 3000000; // some hours; after it nothing more is written

	FkatFile() = default;
	explicit FkatFile(std::FILE* file); // which is somebody else's; null: nothing is written
	[[nodiscard]] bool Is() const { return m_file != nullptr; }

	void Agreed(const Agreement& agreed, uint64_t at_us);
	void Picture(const PictureToShow& picture, uint64_t taken_us, uint64_t shown_us);
	void Seen(uint32_t number, uint64_t at_us);
	void Mark(uint32_t number, const FkatSeen& seen, const FkatEdge& edge);

private:
	bool More();

	std::FILE* m_file  = nullptr;
	uint64_t   m_lines = 0;
	Agreement  m_agreed;
};

} // namespace KytyLink

#endif // KYTYLINK_SESSION_FKATFILE_H_
