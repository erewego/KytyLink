#ifndef KYTYLINK_SESSION_PADPACE_H_
#define KYTYLINK_SESSION_PADPACE_H_

#include "protocol/pads.h"
#include "protocol/meanTurning.h"
#include "session/repeats.h"

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <utility>

namespace KytyLink {

// Which of a pad's states go out. A sensor for motion says something new 250 times a second and more, and so many small datagrams cost a Wi-Fi more than the pictures do: they come from the other side and take the
// air from them.
//
// What begins or ends goes out at once: a button, a finger that comes or goes, a trigger that is pulled or let go. What only flows, as motion, sticks, a finger that moves and the way of a trigger, waits for the
// others, up to EVERY_US (PadsEnd has one clock for all pads). The state that goes out is the whole of it, so whatever goes takes along what waits. After a rest
// the first move goes at once too: only the next one waits.
//
// Of its turning a state has the mean since the one before, so that none is lost. When the sensor says nothing more, its last value goes out after that by itself.
//
// Times in, states out: it has no clock.
class PadPace {
public:
	static constexpr uint64_t EVERY_US = 8000;

	// What the pad says now. True: something has begun or ended, and Next is due at once.
	bool Takes(uint64_t now_us, const PadState& state) {
		const bool first = !m_any;
		if (!first && state == m_now) {
			return false;
		}
		if (state.motion) {
			m_turned.Takes(*state.motion);
		} else {
			m_turned = {};
		}
		m_now             = state;
		m_any             = true;
		const auto before = m_pulled;
		for (size_t i = 0; i < 2; i++) {
			Pull(i, state.triggers[i]);
			Pull(2 + i, state.grips[i]);
			Pull(4 + i, state.second_stages[i]);
		}
		const auto other = [](const PadState::Touch& a, const PadState::Touch& b) { return a.down != b.down || a.count != b.count; };
		if (first || state.held != m_sent.held || state.presses != m_sent.presses || other(state.touches[0], m_sent.touches[0]) || other(state.touches[1], m_sent.touches[1]) || m_pulled != before) {
			return true;
		}
		m_gap_us = now_us - std::exchange(m_flowed_at, now_us);
		return false;
	}
	// Something is new since Next.
	[[nodiscard]] bool Waits() const { return m_any && (WithoutMotion(m_now) != WithoutMotion(m_sent) || !HasMotion()); }
	// What is to go out now. `at_once`: because Takes said so, and not because its time has come.
	const PadState& Next(bool at_once) {
		const auto before = m_sent.motion;
		m_sent            = m_now;
		if (!m_sent.motion) {
			return m_sent;
		}
		if (m_turned.Any() || !before) {
			m_sent.motion->gyro = m_turned.Mean();
		} else if (at_once) {
			m_sent.motion = before;
		} else { // the sensor says nothing more. (A host takes one with the time of the one before for no other)
			m_sent.motion->at_us = before->at_us + 1;
		}
		m_turned.Next();
		return m_sent;
	}
	// So long after Next it is time to say the same again, unless something newer has come: with something that flows that is on its way already.
	[[nodiscard]] uint64_t AgainUs(uint64_t now_us) const {
		return m_gap_us <= FLOWS_US && now_us - m_flowed_at <= FLOWS_US ? std::max(EVERY_US, m_gap_us) + Repeats::FIRST_US : Repeats::FIRST_US;
	}

private:
	static constexpr uint64_t FLOWS_US = 25000; // more than from one picture of a headset to the next
	static constexpr uint16_t PULLED   = 1024;  // of 32767: a trigger, and
	static constexpr uint16_t LET_GO   = 512;   // so that one that trembles at rest is not always pulled anew

	void Pull(size_t i, uint16_t value) { m_pulled[i] = value >= (m_pulled[i] ? LET_GO : PULLED); }
	static PadState WithoutMotion(PadState state) {
		state.motion.reset();
		return state;
	}
	[[nodiscard]] bool HasMotion() const { // the host has the newest of it
		return m_now.motion.has_value() == m_sent.motion.has_value() &&
		       (!m_now.motion || (!m_turned.Any() && m_now.motion->gyro == m_sent.motion->gyro && m_now.motion->acceleration == m_sent.motion->acceleration));
	}

	bool                m_any = false;
	PadState            m_now;
	PadState            m_sent;
	MeanTurning         m_turned;
	std::array<bool, 6> m_pulled    = {}; // triggers, grips, their second stages
	uint64_t            m_flowed_at = 0;
	uint64_t            m_gap_us    = NEVER; // from the time before to that
};

} // namespace KytyLink

#endif // KYTYLINK_SESSION_PADPACE_H_
