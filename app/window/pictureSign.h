#ifndef KYTYLINK_APP_WINDOW_PICTURESIGN_H_
#define KYTYLINK_APP_WINDOW_PICTURESIGN_H_

#include <cstdint>

namespace KytyLink {

// Whether the player is to be told that pictures come and none can be shown: the last one that could stays, or the screen is black, and nothing else says why. It takes a second of them, for a
// host that is asked for less first sends a few more of the old kind. It is over with the first one that is shown, or with the connection.
class PictureSign {
public:
	static constexpr uint64_t LASTS_US = 1000000;

	void Begin() { // a new connection
		m_since = 0;
		m_is    = false;
	}
	// `refused`: how many could not be shown since the last one that could.
	void Look(uint64_t now_us, uint32_t refused) {
		if (refused < m_refused) {
			Begin();
		}
		if (refused != m_refused && refused != 0) {
			m_since = m_since != 0 ? m_since : now_us;
			m_is    = m_is || now_us >= m_since + LASTS_US;
		}
		m_refused = refused;
	}

	[[nodiscard]] bool Is() const { return m_is; }

private:
	uint64_t m_since   = 0; // the first of them; 0: there is none
	uint32_t m_refused = 0;
	bool     m_is      = false;
};

} // namespace KytyLink

#endif // KYTYLINK_APP_WINDOW_PICTURESIGN_H_
