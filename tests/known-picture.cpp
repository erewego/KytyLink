#ifdef _WIN32
#define _CRT_SECURE_NO_WARNINGS // for fopen
#endif
// Makes app/player/knownPicture.bits: known_picture FILE [bytes], and knownPictureFull.bits: known_picture FILE 200000 full. To be run again only when app/player/knownPicture.cpp makes another picture.
#include "app/player/knownPicture.h"

#include <volk.h>

#include <pyrowave.h>

#include <cstdio>
#include <cstdlib>
#include <vector>

using namespace KytyLink;

int main(int argc, char** argv) {
	if (argc < 2) {
		std::printf("known_picture FILE [bytes [full]]\n");
		return 2;
	}
	const size_t        bytes = argc > 2 ? std::strtoul(argv[2], nullptr, 10) : 150000;
	pyrowave_device     device = nullptr;
	pyrowave_encoder    coder  = nullptr;
	const bool          full   = argc > 3;
	auto                planes = KnownPicture::Planes(full);
	pyrowave_cpu_buffer from {};
	constexpr size_t    POINTS = size_t {KnownPicture::WIDTH} * KnownPicture::HEIGHT;
	for (size_t i = 0; i < 3; i++) {
		from.data[i]                = planes.data() + (i == 0 ? 0 : POINTS + (i - 1) * POINTS / (full ? 1 : 4));
		from.row_stride_in_bytes[i] = i == 0 || full ? KnownPicture::WIDTH : KnownPicture::WIDTH / 2;
		from.plane_size_in_bytes[i] = i == 0 || full ? POINTS : POINTS / 4;
	}
	from.width  = KnownPicture::WIDTH;
	from.height = KnownPicture::HEIGHT;
	from.format = full ? PYROWAVE_CPU_BUFFER_FORMAT_YUV444P : PYROWAVE_CPU_BUFFER_FORMAT_YUV420P;
	const pyrowave_rate_control rate {bytes};
	size_t                      count = 0;
	bool                        ok    = pyrowave_create_default_device(&device) == PYROWAVE_SUCCESS;
	const pyrowave_encoder_create_info info {device, KnownPicture::WIDTH, KnownPicture::HEIGHT, full ? PYROWAVE_CHROMA_SUBSAMPLING_444 : PYROWAVE_CHROMA_SUBSAMPLING_420};
	ok = ok && pyrowave_encoder_create(&info, &coder) == PYROWAVE_SUCCESS && pyrowave_encoder_encode_cpu(coder, &from, &rate) == PYROWAVE_SUCCESS &&
	     pyrowave_encoder_compute_num_packets(coder, bytes, &count) == PYROWAVE_SUCCESS;
	std::vector<pyrowave_packet> packets(count);
	std::vector<uint8_t>         bits(bytes * 2);
	ok = ok && pyrowave_encoder_packetize(coder, packets.data(), bytes, &count, bits.data(), bits.size()) == PYROWAVE_SUCCESS && count == 1;
	std::FILE* file = ok ? std::fopen(argv[1], "wb") : nullptr;
	ok              = file != nullptr && std::fwrite(bits.data() + packets[0].offset, 1, packets[0].size, file) == packets[0].size;
	if (file != nullptr) {
		std::fclose(file);
	}
	std::printf(ok ? "%zu bytes\n" : "it does not work\n", ok ? packets[0].size : 0);
	if (coder != nullptr) {
		pyrowave_encoder_destroy(coder);
	}
	if (device != nullptr) {
		pyrowave_device_destroy(device);
	}
	return ok ? 0 : 1;
}
