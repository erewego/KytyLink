#ifndef KYTYLINK_APP_PLAYER_LOUDSPEAKERS_H_
#define KYTYLINK_APP_PLAYER_LOUDSPEAKERS_H_

#include "protocol/sound.h"

#include <algorithm>
#include <cstdint>
#include <map>
#include <string>
#include <vector>

namespace KytyLink {

// What the system says of a sound output.
struct SoundOutput {
	std::string name;
	int         channels = 2;
};

// How many loudspeakers the output in use has, from what the system says of it at different times, which is not always the same:
//   with PipeWire an output that is closed says what it has, and one that is open what we have opened it with;
//   on Windows one that is open says what it has, and one that is closed what it had when it was found, even if that has been set anew since.
// So an open one that says another number than ours is right, and stays right until a closed one says something new.
class Loudspeakers {
public:
	void Closed(const SoundOutput& output) {
		const uint8_t now = Checked(output.channels);
		const auto [one, first] = m_closed.try_emplace(output.name, now);
		if (!first && one->second != now) {
			one->second = now;
			m_open.erase(output.name);
		}
	}
	void Open(const SoundOutput& output, int opened_with) {
		m_name = output.name;
		if (output.channels != opened_with) {
			m_open[output.name] = Checked(output.channels);
		}
	}
	// Those that are not there any more are forgotten.
	void Only(const std::vector<SoundOutput>& all) {
		const auto gone = [&](const auto& one) { return one.first != m_name && std::none_of(all.begin(), all.end(), [&](const auto& o) { return o.name == one.first; }); };
		std::erase_if(m_closed, gone);
		std::erase_if(m_open, gone);
	}
	[[nodiscard]] const std::string& Name() const { return m_name; }
	[[nodiscard]] uint8_t            Now() const { // two, as long as nothing is known
		if (const auto one = m_open.find(m_name); one != m_open.end()) {
			return one->second;
		}
		const auto one = m_closed.find(m_name);
		return one != m_closed.end() ? one->second : uint8_t {2};
	}

private:
	static uint8_t Checked(int channels) { return CheckedSoundChannels(static_cast<uint64_t>(std::max(channels, 0))); }

	std::string                    m_name; // of the one in use
	std::map<std::string, uint8_t> m_closed, m_open;
};

} // namespace KytyLink

#endif // KYTYLINK_APP_PLAYER_LOUDSPEAKERS_H_
