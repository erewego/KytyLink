#include "transport/udpSocket.h"

#include <algorithm>

namespace KytyLink {

namespace {

constexpr uint32_t MOST_BAD_GROUPS = 3; // then this system, or its network card, cannot do it

} // namespace

size_t UdpSocket::GroupAt(const DatagramBatch& batch, size_t first, size_t groups_from) const {
	const size_t size = batch[first].size();
	size_t       end  = first + 1;
	while (m_as_one && first >= groups_from && end < batch.Count() && batch[end].size() <= size && batch[end - 1].size() == size) {
		end++;
	}
	return end - first;
}

size_t UdpSocket::SendTo(const Address* to, const DatagramBatch& batch, Error& error) {
	const auto address     = to != nullptr ? System::ToSystem(*to) : System::SocketAddress {};
	size_t     done        = 0;
	size_t     went        = 0;
	size_t     alone_until = 0; // the datagrams of a group that was refused
	bool       all_alone   = false;
	for (bool more = true; more && done < batch.Count();) {
		size_t count = 0;
		int    code  = 0;
		switch (SendSome(address, batch, done, alone_until, count, code)) {
			case Sent::Some:
				done += count;
				went += count;
				break;
			case Sent::Group:
				alone_until = done + count;
				all_alone   = true;
				break;
			case Sent::TooLarge: { // those behind it may be smaller
				const size_t size = batch[done++].size();
				m_too_large       = m_too_large == 0 ? size : std::min(m_too_large, size);
				m_counts.too_large++;
				all_alone = false;
				break;
			}
			case Sent::Failed: error.Set("sending failed", code); [[fallthrough]];
			case Sent::Full: more = false; break;
		}
		if (all_alone && done >= alone_until) {
			all_alone = false;
			m_as_one  = ++m_bad_groups < MOST_BAD_GROUPS;
		}
	}
	m_counts.sent += went;
	m_counts.not_sent += batch.Count() - done;
	return went;
}

} // namespace KytyLink
