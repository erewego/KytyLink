#ifndef KYTYLINK_TESTS_PROCESSOR_CODER_H_
#define KYTYLINK_TESTS_PROCESSOR_CODER_H_

#include <volk.h>

#include <pyrowave.h>

#include <cstddef>
#include <cstdint>
#include <vector>

// PyroWave's coder once more, on the processor and slowly (0.1 s for 1280x720), for tests on a machine whose graphics card cannot code, or that has none. Its steps are those of
// PyroWave's shaders (wavelet_quant, analyze_rate_control, resolve_rate_control and block_packing, by Hans-Kristian Arntzen, MIT), so that a picture of few bytes loses here what it loses
// there; not bit by bit, for the numbers of a graphics card are not those of a processor. PyroWave unpacks what it makes.
//
// At most `bytes` for all, in packets of at most `most_packet`, but for a block that is larger. `from`: 4:2:0 or 4:4:4, of 8 bits or 16.
std::vector<std::vector<uint8_t>> CodeOnProcessor(const pyrowave_cpu_buffer& from, uint32_t sequence, size_t bytes, size_t most_packet);

#endif // KYTYLINK_TESTS_PROCESSOR_CODER_H_
