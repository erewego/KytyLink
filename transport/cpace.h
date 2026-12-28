#ifndef KYTYLINK_TRANSPORT_CPACE_H_
#define KYTYLINK_TRANSPORT_CPACE_H_

#include "transport/keys.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <span>

// CPace, as draft-irtf-cfrg-cpace-21 has it: two that know the same short code get a strong key out of it, each with one message. Who listens learns nothing
// by which he could try codes at home, and who takes part can try one code each time and no more. Suite CPACE-RISTR255-SHA512, first speaker and second speaker
// ("initiator-responder"). Names are the draft's, so that the two can be read side by side. It knows nothing of KytyLink; CodeExchange does.
//
// Why ristretto255: libsodium has all of it ready, the way from a hash to a point included. The draft's first choice, X25519, needs Elligator 2 to a point's
// u-coordinate, which libsodium does not offer by itself; that would be mathematics of our own.
namespace KytyLink::CPace {

inline constexpr size_t SHARE_BYTES = 32;
inline constexpr size_t ISK_BYTES   = 64;
inline constexpr size_t TAG_BYTES   = 64;

using Share = std::array<uint8_t, SHARE_BYTES>;
using Isk   = SecretBytes<ISK_BYTES>;
using Tag   = std::array<uint8_t, TAG_BYTES>;

using Bytes = std::span<const uint8_t>;

// What both have to have the same. `sid` is not secret, and another one each time.
struct Input {
	Bytes prs; // the code
	Bytes ci;  // what this is about, and who the two are
	Bytes sid;
};

// Each side's message: its share, and what it wants to have confirmed with it.
struct Said {
	Bytes share;
	Bytes ad;
};

// One side of one run. The scalar is used once.
class Run {
public:
	Run()                      = default;
	Run(const Run&)            = delete;
	Run& operator=(const Run&) = delete;
	~Run() { Forget(); }

	// False: only with random numbers that do not come up in the life of a star.
	bool Begin(const Input& input, Share& own);
	// `a` is what the first one said, `b` the second; `theirs` is one of the two. False: that is no point, or one whose result anybody can foresee. The run is
	// over then as well.
	bool Finish(Bytes sid, Bytes theirs, const Said& a, const Said& b, Isk& isk);
	void Forget();

private:
	friend struct FixedScalar; // the tests: the published values say what it is

	bool Multiply(const Input& input, Share& own);

	Key  m_scalar;
	bool m_begun = false;
};

// 10.4: that the one who said this has the same key.
void MakeTag(Bytes sid, const Isk& isk, const Said& said, Tag& tag);

// 10.6: a number of this run that is not secret, and another one each time.
std::array<uint8_t, 64> SidOutput(const Said& a, const Said& b);

// 7.2's G.scalar_mult_vfy. False: the neutral element.
bool ScalarMultVfy(const Key& scalar, Bytes point, Key& out);
// 8.3's G.calculate_generator.
void CalculateGenerator(const Input& input, Key& generator);

} // namespace KytyLink::CPace

#endif // KYTYLINK_TRANSPORT_CPACE_H_
