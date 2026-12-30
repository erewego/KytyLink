#ifndef KYTYLINK_APP_PLAYER_DECODERCHOICE_H_
#define KYTYLINK_APP_PLAYER_DECODERCHOICE_H_

#include "app/player/pictureDecoder.h"

#include <array>
#include <cstdint>
#include <filesystem>
#include <string>
#include <vector>

namespace KytyLink {

class ReportFile;

// Which of PyroWave's ways this graphics card unpacks by: the quicker one of those that are right. It is found out once for each card and driver with a picture
// that is known (knownPicture.h), a little of it between two refreshes, and kept in a file. A way that the program did not survive stays marked in there and
// is not tried again by itself. After that the same is looked at in full colour (4:4:4), by the way that was chosen: whether it is right there as well.
class DecoderChoice {
public:
	// Before Begin. Without a folder it is Compute, and nothing is found out.
	void Use(ReportFile* report, const std::filesystem::path& folder);
	void Begin(Gpu& gpu); // the card is there, or another one
	void End();           // it goes. No frame may be out

	[[nodiscard]] DecoderWay Way() const { return m_way; }
	[[nodiscard]] bool       MayFullColour() const { return m_found[FULL].state == State::Right; } // not before it was looked at: 4:2:0 is always there in its place
	[[nodiscard]] bool       Looks() const { return m_step != Step::Rests; } // something is still to be found out
	void                     LookAgain();                                    // from the beginning, also at what the program did not survive
	// The next piece of it, some milliseconds. No frame may be out, and none is after it, unless the card is lost. Way() may be another then.
	VkResult Look();

private:
	enum class Step : uint8_t { Rests, Begins, Unpacks, Compares };
	enum class State : uint8_t { Unknown, Right, Wrong, Cannot, Broke }; // Broke: it was begun, and never ended

	struct Found {
		State    state = State::Unknown;
		uint32_t us    = 0; // of the card's time, the middle one
		std::string text = {}; // all that was measured, for the report
	};
	static constexpr size_t WAYS     = 2;
	static constexpr size_t FULL     = WAYS; // what is looked at after them
	static constexpr size_t ALL      = WAYS + 1;
	struct Sample {
		size_t warm;     // pictures at the beginning that are not measured: the card is still slow and makes its programs
		size_t pictures; // that are
	};
	static constexpr Sample CARD      = {20, 60};
	static constexpr Sample PROCESSOR = {2, 10}; // each picture takes it some tenths of a second

	void               Load();
	void               Store() const;
	void               Next();
	void               Choose();
	void               Tell() const;
	void               Note(State state, const char* text);
	VkResult           Unpack(bool copy);
	[[nodiscard]] DecoderWay Preferred() const;

	ReportFile*                   m_report = nullptr;
	std::filesystem::path         m_file;
	Gpu*                          m_gpu = nullptr;
	std::string                   m_card; // the first line of the file: for another one what is in it does not count
	std::array<Found, ALL>        m_found;
	DecoderWay                    m_way  = DecoderWay::Compute;
	Step                          m_step = Step::Rests;
	Sample                        m_sample = CARD;
	size_t                        m_at   = 0; // the way that is looked at, or FULL
	PictureDecoder                m_decoder;
	GpuBuffer                     m_copy;
	std::vector<uint32_t>         m_times;
	uint32_t                      m_unpacked = 0;
};

} // namespace KytyLink

#endif // KYTYLINK_APP_PLAYER_DECODERCHOICE_H_
