#ifndef KYTYLINK_PROTOCOL_ROOM_H_
#define KYTYLINK_PROTOCOL_ROOM_H_

#include <cstddef>
#include <cstdint>
#include <memory>
#include <new>
#include <type_traits>
#include <utility>

namespace KytyLink {

// Memory for so many of one kind, or a "no". The standard's containers end the program when there is none left, since this library
// is built without exceptions, and beside a title that takes nearly all of it that can happen.
template <typename T>
class Room {
	static_assert(std::is_trivially_destructible_v<T>);

public:
	// What was in it is lost when it has to grow. False: there is no memory, and it stays as it was.
	bool AtLeast(size_t count) {
		if (count <= m_count) {
			return true;
		}
		std::unique_ptr<T[]> more(new (std::nothrow) T[count]);
		if (more == nullptr) {
			return false;
		}
		m_data  = std::move(more);
		m_count = count;
		return true;
	}

	void Release() {
		m_data.reset();
		m_count = 0;
	}

	T&                     operator[](size_t i) { return m_data[i]; }
	const T&               operator[](size_t i) const { return m_data[i]; }
	T*                     Data() { return m_data.get(); }
	[[nodiscard]] const T* Data() const { return m_data.get(); }
	[[nodiscard]] size_t   Count() const { return m_count; }
	[[nodiscard]] size_t   Bytes() const { return m_count * sizeof(T); }

private:
	std::unique_ptr<T[]> m_data;
	size_t               m_count = 0;
};

// When memory was short it is tried again after so long, then after twice as long each time.
inline constexpr uint64_t ROOM_AGAIN_US      = 1000000;
inline constexpr uint64_t MOST_ROOM_AGAIN_US = 64000000;
inline constexpr uint32_t ROOM_STEPS         = 16; // how closely it is looked for how much there is

// Pictures become bigger in small steps. With this much more than asked for, few of them need new memory.
constexpr size_t WithSpare(size_t count, size_t most) {
	return count + count / 8 < most ? count + count / 8 : most;
}

} // namespace KytyLink

#endif // KYTYLINK_PROTOCOL_ROOM_H_
