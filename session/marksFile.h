#ifndef KYTYLINK_SESSION_MARKSFILE_H_
#define KYTYLINK_SESSION_MARKSFILE_H_

#include "app/playerFeed.h"
#include "protocol/agreement.h"
#include "protocol/frameMark.h"

#include <cstdint>
#include <cstdio>

namespace KytyLink {

// What an app writes for tools/frame-marks.py: when each picture came and was shown, and what its strip said (protocol/frameMark.h). A line for each, of words with a space between
// them. Times are in microseconds, of this machine's clock but where it is said otherwise:
//
//   kytylink marks 1
//   picture NUMBER FRAME SENT WHOLE TAKEN SHOWN MISSING APART TRIP WIDTH HEIGHT CODEC COLOUR BYTES
//       when it was handed to the screen. NUMBER: of this connection. FRAME: the host's number of it. SENT: when the host began to send it, by the host's clock. APART: this clock less the
//       host's, right to within half of TRIP, the shortest way there and back lately. 0 where something is not known
//   agreed AT WIDTH HEIGHT RATE BYTES     what the host says that it will send (Agreement), when that is another: pictures in 1000 s, and bytes of one at most
//   seen NUMBER AT              the screen began with it then; 0: never
//   mark NUMBER real FRAME 0 0 SHOWN AT BAR WIDE WORST
//   mark NUMBER made FRAME BEFORE PHASE SHOWN AT BAR WIDE WORST     as PictureMark has it; BAR and WIDE in cells, "-": there is none
//   mark NUMBER none|broken - - - - - BAR WIDE -                    there is no strip, or it cannot be read
//
// One caller at a time.
class MarksFile {
public:
	static constexpr uint64_t MOST_LINES = 3000000; // some hours; after it nothing more is written

	MarksFile() = default;
	explicit MarksFile(std::FILE* file); // which is somebody else's; null: nothing is written
	[[nodiscard]] bool Is() const { return m_file != nullptr; }

	void Agreed(const Agreement& agreed, uint64_t at_us);
	void Picture(const PictureToShow& picture, uint64_t taken_us, uint64_t shown_us);
	void Seen(uint32_t number, uint64_t at_us);
	void Mark(uint32_t number, const MarkSeen& seen);

private:
	bool More();

	std::FILE* m_file  = nullptr;
	uint64_t   m_lines = 0;
	Agreement  m_agreed;
};

} // namespace KytyLink

#endif // KYTYLINK_SESSION_MARKSFILE_H_
