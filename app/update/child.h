#ifndef KYTYLINK_APP_UPDATE_CHILD_H_
#define KYTYLINK_APP_UPDATE_CHILD_H_

#include <atomic>
#include <cstdint>
#include <functional>
#include <span>
#include <string>
#include <vector>

// Linux: another program, started without a shell. It gets the words as they are, nothing to read, and none of this program's files.
namespace KytyLink {

struct Child {
	std::vector<std::string> words;     // the program by its whole path, and what it is told
	std::vector<std::string> variables; // "NAME=value": its whole environment
	std::function<bool(std::span<const uint8_t> piece)> out; // what it writes; false: it is ended. None: thrown away
	int  keeps = -1;    // a file of this program's that it has open too, for as long as it runs: a lock
	bool stays = false; // `stop` leaves it running and only waits no longer for it
	uint32_t most_ms = 0; // after that it is ended, whatever it is at. 0: it has all the time it wants

	// Of the last run.
	std::string says; // what it has written beside that, the first 400 bytes of it
	bool        refused = false; // `out` has said no
	bool        stopped = false;
	bool        late    = false; // ended after `most_ms`

	static constexpr int NOT_STARTED = -1; // or ended by a signal
	// Waits for its end, and returns what it ended with. It and those that it has started are ended when `stop` comes.
	int Run(const std::atomic<bool>& stop);
};

// This program's own environment.
std::vector<std::string> OwnVariables();

} // namespace KytyLink

#endif // KYTYLINK_APP_UPDATE_CHILD_H_
