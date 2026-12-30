#include "app/player/pictureDecoder.h"

#include <utility>

namespace KytyLink {

namespace {

// 10 bits need more than 8.
VkFormat PlaneFormat(bool wide) {
	return wide ? VK_FORMAT_R16_UNORM : VK_FORMAT_R8_UNORM;
}

} // namespace

void PictureDecoder::End() {
	if (m_decoder != nullptr) {
		pyrowave_decoder_destroy(m_decoder);
		m_decoder = nullptr;
	}
	for (auto& plane: m_planes) {
		plane.Release();
	}
	m_width  = 0;
	m_height = 0;
	m_filled = false;
}

bool PictureDecoder::CanHdr(const Gpu& gpu, DecoderWay way) {
	const VkFormatFeatureFlags need = VK_FORMAT_FEATURE_SAMPLED_IMAGE_BIT | VK_FORMAT_FEATURE_SAMPLED_IMAGE_FILTER_LINEAR_BIT |
	                                  (way == DecoderWay::Fragment ? VK_FORMAT_FEATURE_COLOR_ATTACHMENT_BIT : VK_FORMAT_FEATURE_STORAGE_IMAGE_BIT);
	VkFormatProperties format;
	vkGetPhysicalDeviceFormatProperties(gpu.Physical(), PlaneFormat(true), &format);
	return (format.optimalTilingFeatures & need) == need;
}

void PictureDecoder::Set(DecoderWay way) {
	if (way != m_way) {
		End();
		m_way = way;
	}
}

// Planes of this size.
PictureDecoder::Got PictureDecoder::Fit(const PictureFacts& f, VkResult& result) {
	const uint32_t shown = f.flat_width != 0 ? f.flat_width : f.eye_width;
	const bool     full  = IsFullColour(f.codec);
	if ((f.codec != Codec::PyroWave1 && !full) || (f.colour != Colour::Sdr709 && f.colour != Colour::Hdr10)) {
		return Refuse("this version does not know its coding or its colours");
	}
	if (shown == 0 || f.coded_width % 2 != 0 || f.coded_height % 2 != 0) {
		return Refuse("no such size can be");
	}
	if (f.coded_width > m_gpu->MostSize() || f.coded_height > m_gpu->MostSize() || uint64_t {f.coded_width} * f.coded_height > (full ? MOST_FULL_COLOUR_PIXELS : MOST_CODED_PIXELS)) {
		return Refuse("it is too large");
	}
	const uint64_t pixels = uint64_t {f.coded_width} * f.coded_height;
	const VkFormat format = PlaneFormat(f.colour == Colour::Hdr10 || (m_fine && f.bits > USUAL_BITS));
	m_no_room_full        = pixels < m_no_room_full ? 0 : m_no_room_full;
	if (m_decoder != nullptr && m_width == f.coded_width && m_height == f.coded_height && m_full == full && m_planes[0].Format() == format) {
		return Got::Picture;
	}
	End();
	const pyrowave_decoder_create_info info {m_gpu->Pyro(), static_cast<int>(f.coded_width), static_cast<int>(f.coded_height),
	                                         full ? PYROWAVE_CHROMA_SUBSAMPLING_444 : PYROWAVE_CHROMA_SUBSAMPLING_420, m_way == DecoderWay::Fragment};
	if (pyrowave_decoder_create(&info, &m_decoder) != PYROWAVE_SUCCESS) {
		m_decoder      = nullptr;
		m_no_room_full = full ? pixels : m_no_room_full; // (it has one word for all that fails)
		return Refuse("no decoder can be made for it");
	}
	for (size_t i = 0; i < m_planes.size(); i++) {
		const uint32_t          half = i == 0 || full ? 1 : 2;
		const VkImageUsageFlags made = m_way == DecoderWay::Fragment ? VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT : VK_IMAGE_USAGE_STORAGE_BIT;
		result = m_planes[i].Make(*m_gpu, f.coded_width / half, f.coded_height / half, format, made | VK_IMAGE_USAGE_SAMPLED_BIT | VK_IMAGE_USAGE_TRANSFER_SRC_BIT);
		result = std::exchange(m_pretend_no_room, false) ? VK_ERROR_OUT_OF_DEVICE_MEMORY : result;
		if (result != VK_SUCCESS) {
			End();
			m_no_room_full = full ? pixels : m_no_room_full;
			return result == VK_ERROR_DEVICE_LOST ? Got::Failed : Refuse("the graphics card has no room for it"); // the next may be smaller
		}
	}
	m_width  = f.coded_width;
	m_height = f.coded_height;
	m_full   = full;
	return Got::Picture;
}

PictureDecoder::Got PictureDecoder::Prepare(const PictureToShow& picture, VkResult& result) {
	result = VK_SUCCESS;
	if (const auto got = Fit(picture.facts, result); got != Got::Picture) {
		return got;
	}
	pyrowave_decoder_clear(m_decoder);
	bool any = false;
	for (const auto packet: picture.packets) {
		if (!packet.empty()) {
			if (pyrowave_decoder_push_packet(m_decoder, packet.data(), packet.size()) != PYROWAVE_SUCCESS) {
				return Refuse("its pieces cannot be read");
			}
			any = true;
		}
	}
	return any ? Got::Picture : Refuse("none of its pieces came");
}

PictureDecoder::Got PictureDecoder::Record() {
	pyrowave_gpu_buffers to {};
	for (size_t i = 0; i < m_planes.size(); i++) {
		const auto& plane = m_planes[i];
		Barrier(m_gpu->Commands(), plane.Image(), VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_GENERAL);
		to.planes[i] = {plane.Image(), plane.Width(), plane.Height(), plane.Format(), plane.Format(), 0, 0, VK_IMAGE_ASPECT_COLOR_BIT, VK_COMPONENT_SWIZZLE_IDENTITY,
		                VK_IMAGE_LAYOUT_GENERAL};
	}
	pyrowave_device_set_command_buffer(m_gpu->Pyro(), m_gpu->Commands());
	const auto done = pyrowave_decoder_decode_gpu_buffer(m_decoder, nullptr, nullptr, &to);
	pyrowave_device_set_command_buffer(m_gpu->Pyro(), VK_NULL_HANDLE);
	for (const auto& plane: m_planes) {
		Barrier(m_gpu->Commands(), plane.Image(), VK_IMAGE_LAYOUT_GENERAL, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
	}
	m_filled = done == PYROWAVE_SUCCESS;
	return m_filled ? Got::Picture : Refuse("it cannot be unpacked");
}

} // namespace KytyLink
