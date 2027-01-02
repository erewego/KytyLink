#ifndef KYTYLINK_PROTOCOL_GREETING_H_
#define KYTYLINK_PROTOCOL_GREETING_H_

#include "protocol/bytes.h"
#include "protocol/control.h"

#include <cstddef>
#include <cstdint>
#include <span>

// The first message of each side is its greeting: what it can do, as a list of (id, value). There is no version that has to match:
// an id that the other side does not know is skipped by its size, and one that is not there means "cannot". An id keeps its
// meaning for ever; what changes gets a new one.
namespace KytyLink {

// Numbers unless something else is said.
enum class Capability : uint16_t {
	Padding        = 0,  // zeros that say nothing (GreetingWriter::Finish)
	Name           = 1,  // text, for the log and the list of devices
	Codecs         = 2,  // list of 16-bit numbers (Codec), the best first
	Colours        = 3,  // list (Colour)
	PictureWidth   = 4,  // the most the app can use: the host sends no more
	PictureHeight  = 5,
	PictureRate    = 6,  // in 1000 s, the most that the app wants: its screen's refreshes, or fewer when its player says so
	PicturePieces  = 7,  // of the largest picture that the app has room for, its facts' included: PictureReceiver::RoomNow
	PictureBytes   = 8,  // wanted for one picture at most
	SoundFormats   = 9,  // list (SoundCoding)
	Pads           = 10, // so many at once
	Head           = 11, // not 0: it has a head pose
	Eyes           = 12, // not 0: it follows the eyes
	TwoEyes        = 13, // not 0: it shows a picture for each eye
	Instance       = 14, // 16 bytes, random and new each time the app starts: the same one again is an app that is back before the host noticed that it was gone
	EyesWidth      = 15, // as PictureWidth, of both eyes side by side: a flat picture that hangs in the room needs far fewer pixels. Not there: PictureWidth counts
	EyesHeight     = 16,
	Ceiling        = 17, // the most that the pictures may take of the network, in kbit/s; 0 or not there: as much as they need (wishes.h)
	SdrWhite       = 18, // for SDR made of an HDR picture: SdrLook::white_nits
	Tone           = 19, // the same: ToneMapping
	Light          = 20, // of the app's screen, which shows HDR: ScreenLight, its three numbers with 4 bytes each
	Player         = 21, // the app: which one its player wants to be, 1 or 2, or 0: none, he only watches; not there: 1. The host: the last one that can be asked for; not there: there is no choice
	Fine           = 22, // not 0: SDR pictures with more than 8 bits a colour are of use to it (Fact::Bits); not there: it gets 8
	Choice         = 23, // the app: another number each time that its player has chosen Player, so that the same one chosen again counts as well; not there: only another one does
	Watch          = 24, // the host, not 0: an app can say 0 there. One without it would take that for 1
	SoundChannels  = 25, // the app: its sound device has so many loudspeakers, 6 or 8, and the title's sound may come for them (SoundKind::Surround). Not there: two
	DueTimes       = 26, // not 0: the app can use the time at which a picture is due (Fact::Due); not there: it gets none
	Recentres      = 27, // not 0: the app has a headset and moves the seat to the head when the host says Recentre
	Apart          = 28, // not 0: the app can hang the emulator's performance figures at a hand or a sleeve, when they have a place of their own (OverlayHead::apart)
	TvPicture      = 29, // the app, with Head: its player can choose what the TV shows while he sees a title with two eyes, and it takes the message TvPicture. 0, or a TvShows in the one greeting that says that he has just chosen it
	Room           = 30  // the app, with Head: how wide and how deep the free floor around the room's middle is, in millimetres with 4 bytes each. Not there: not known
};

// Every greeting is as long as this, or twice or three times that: whoever listens would else see by its size how long the device's name is.
inline constexpr size_t GREETING_BYTES = 512;

// Writes a greeting into the caller's memory, which has room for whole GREETING_BYTES.
class GreetingWriter {
public:
	explicit GreetingWriter(std::span<uint8_t> out);

	void Number(Capability id, uint64_t value);
	void Text(Capability id, std::span<const char> value);
	void List(Capability id, std::span<const uint16_t> values);
	void Bytes(Capability id, std::span<const uint8_t> value);

	// The greeting's size, or 0: something did not fit.
	size_t Finish();

private:
	ByteWriter m_writer;
	bool       m_ok = true;
};

// Reads one. The bytes must stay for as long as the reader is used.
class GreetingReader {
public:
	// False: broken or something else, and nothing can be read from it.
	bool Read(std::span<const uint8_t> greeting);

	// Of an id that is there twice the first one counts.
	[[nodiscard]] bool Find(Capability id, std::span<const uint8_t>& value) const;
	[[nodiscard]] bool Has(Capability id) const;
	// `otherwise` also when the value is not a number of 1 to 8 bytes.
	[[nodiscard]] uint64_t Number(Capability id, uint64_t otherwise) const;
	// As PlainText has it.
	size_t Text(Capability id, std::span<char> text) const;
	// How many entries were written.
	size_t List(Capability id, std::span<uint16_t> values) const;

private:
	std::span<const uint8_t> m_entries;
};

} // namespace KytyLink

#endif // KYTYLINK_PROTOCOL_GREETING_H_
