#ifndef KYTYLINK_APP_HEADSET_EYESIZE_H_
#define KYTYLINK_APP_HEADSET_EYESIZE_H_

#include <array>
#include <cstddef>
#include <cstdint>

namespace KytyLink {

// How large the images are that the title's eyes are drawn into. A runtime asks for a size that it takes a title to have the time for; ours is drawn already, and
// is finer than that in its middle, so more of it is seen in larger ones. As large as the graphics card has the time for besides unpacking: it begins with the
// runtime's own size, and goes up and down by what was measured. Sums alone.
class EyeSize {
public:
	static constexpr uint32_t OWN = 8; // the runtime's size: all is counted in eighths of it, each way

	void Begin(uint32_t most); // eighths; OWN: it stays at that
	// So long the card took for one picture of the headset's `refresh_us`, unpacking it and drawing it at this size. True: the next one has another size.
	bool Took(uint32_t unpack_us, uint32_t draw_us, uint32_t refresh_us, uint64_t now_us);
	[[nodiscard]] uint32_t Eighths() const { return m_now; }
	// Of the last round, for the report.
	[[nodiscard]] uint32_t UnpackUs() const { return m_unpack_us; }
	[[nodiscard]] uint32_t DrawUs() const { return m_draw_us; }

private:
	static constexpr size_t   ROUND        = 32;        // pictures that are judged together
	static constexpr uint64_t FIRST_REST   = 30000000;  // after it was too much, so long until more is tried again, and each time twice as long
	static constexpr uint64_t LONGEST_REST = 960000000;

	uint32_t                    m_most      = OWN;
	uint32_t                    m_now       = OWN;
	uint32_t                    m_refresh   = 0;
	uint32_t                    m_unpack_us = 0;
	uint32_t                    m_draw_us   = 0;
	uint64_t                    m_rests     = 0; // until then
	uint64_t                    m_rest      = FIRST_REST;
	size_t                      m_count     = 0;
	std::array<uint32_t, ROUND> m_unpack    = {};
	std::array<uint32_t, ROUND> m_draw      = {};
};

} // namespace KytyLink

#endif // KYTYLINK_APP_HEADSET_EYESIZE_H_
