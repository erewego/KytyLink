#ifndef KYTYLINK_PROTOCOL_FIGURES_H_
#define KYTYLINK_PROTOCOL_FIGURES_H_

#include "protocol/control.h"
#include "protocol/times.h"

#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>

namespace KytyLink {

// What only the app can know of how the title is seen there: it tells the host about once a second, for the emulator's own display of such figures. A host that
// does not know the message skips it, and without it a host says nothing of these. Nothing else hangs on it.
struct AppFigures {
	uint32_t period_us = 0; // it is about so long, up to now

	uint32_t             shown   = 0;  // pictures of the title's that were handed to the screen, each once
	uint32_t             damaged = 0;  // of these, that had holes
	std::optional<Times> display = {}; // from a picture being whole to handing it to the screen. Not of damaged ones: they never were
	std::optional<Times> total   = {}; // from the title's picture being ready at the host (PictureFacts::code_us) to handing it to the screen
	uint32_t             longest_gap_us = 0; // between two that were shown one after the other, or since the last one; 0: there were none

	// Those that were not shown. The app sees by their numbers that they were sent.
	uint32_t lost  = 0; // not one piece came, or not enough of them in time
	uint32_t late  = 0; // it was whole, a newer one took its place, and the screen would have had time for both
	uint32_t spare = 0; // the same, but there was a picture for each refresh: the title makes more than the screen shows, and that is no fault

	uint32_t sound_gaps = 0; // so often a piece of the title's sound was not there when its turn came

	struct Headset {
		uint32_t             frames = 0;  // that it showed while it was worn, whether the title had a new picture for them or not
		std::optional<Times> pose   = {}; // from asking it where the head is to handing it the picture that was drawn for that

		bool operator==(const Headset&) const = default;
	};
	std::optional<Headset> headset = {};

	bool operator==(const AppFigures&) const = default;
};

// A whole message; 0: a number in it cannot be, or it does not fit. Reading refuses the same, and leaves an empty one.
size_t WriteAppFigures(const AppFigures& figures, std::span<uint8_t> out);
bool   ReadAppFigures(std::span<const uint8_t> message, AppFigures& figures);

// The other way: what only the host can know of the network. A slow one loses little, because the pictures become smaller and fewer until they fit, and the app sees neither. The host
// tells it about once a second while the title draws. An app that does not know the message skips it.
struct NetworkFigures {
	uint32_t share    = 100; // so many per cent of Agreement::picture_bytes was a picture allowed on average. A lack of memory is not in it: then it is 100
	uint32_t pictures = 0;   // that were sent,
	uint32_t left_out = 0;   // and that were not, since the network was still busy with those before

	bool operator==(const NetworkFigures&) const = default;
};

// As with those above.
size_t WriteNetworkFigures(const NetworkFigures& figures, std::span<uint8_t> out);
bool   ReadNetworkFigures(std::span<const uint8_t> message, NetworkFigures& figures);

} // namespace KytyLink

#endif // KYTYLINK_PROTOCOL_FIGURES_H_
