#include "app/player/decoderChoice.h"

#include "app/player/knownPicture.h"
#include "app/report/reportFile.h"

#include <algorithm>
#include <cstdio>
#include <fstream>
#include <utility>

namespace KytyLink {

namespace {

constexpr const char*                FILE_NAME = "decoder.txt";
constexpr std::array<const char*, 3> NAMES     = {"compute", "fragment", "full-colour"}; // (the last by one of the first two)
constexpr std::array<const char*, 5> STATES    = {"unknown", "right", "wrong", "cannot", "broke"};
constexpr const char*                NOTHING   = "-";
constexpr float                      BETTER    = 0.9f; // a way has to be that much quicker than the one that PyroWave's author prefers here

} // namespace

void DecoderChoice::Use(ReportFile* report, const std::filesystem::path& folder) {
	m_report = report;
	m_file   = folder.empty() ? folder : folder / FILE_NAME;
}

DecoderWay DecoderChoice::Preferred() const {
	return pyrowave_decoder_device_prefers_fragment_path(m_gpu->Pyro()) ? DecoderWay::Fragment : DecoderWay::Compute;
}

void DecoderChoice::Begin(Gpu& gpu) {
	End();
	if (m_file.empty()) {
		return;
	}
	m_gpu    = &gpu;
	m_sample = gpu.IsProcessor() ? PROCESSOR : CARD;
	m_card   = std::string("2 ") + gpu.Name() + ", " + gpu.Driver(); // 2: of this check
	Load();
	for (size_t i = 0; i < ALL && m_report != nullptr; i++) { // each report is to say it, not only that of the start that found it out
		if (!m_found[i].text.empty()) {
			m_report->Line("unpacking by %s, found out at an earlier start: %s", NAMES[i], m_found[i].text.c_str());
		}
	}
	m_at = 0;
	Next();
	Choose(); // until all is found out
}

void DecoderChoice::End() {
	if (m_step == Step::Unpacks || m_step == Step::Compares) { // the player leaves, and it is not its fault
		m_found[m_at].state = State::Unknown;
		Store();
	}
	m_decoder.End();
	m_copy.Release();
	m_times.clear();
	m_gpu  = nullptr;
	m_step = Step::Rests;
}

void DecoderChoice::LookAgain() {
	if (m_gpu != nullptr) {
		m_found = {};
		m_at    = 0;
		Next();
	}
}

void DecoderChoice::Load() {
	m_found = {};
	std::ifstream in(m_file);
	std::string   card;
	if (!std::getline(in, card) || card != m_card) {
		return;
	}
	for (Found& found: m_found) {
		std::string name;
		std::string state;
		std::string text;
		uint32_t    us = 0;
		if (!(in >> name >> state >> us)) {
			break;
		}
		std::getline(in, text);
		text.erase(0, 1);
		const auto at = std::ranges::find(STATES, state);
		found         = {at != STATES.end() ? static_cast<State>(at - STATES.begin()) : State::Unknown, us, text == NOTHING ? "" : text};
	}
}

void DecoderChoice::Store() const {
	std::ofstream out(m_file, std::ios::trunc);
	out << m_card << '\n';
	for (size_t i = 0; i < ALL; i++) {
		out << NAMES[i] << ' ' << STATES[static_cast<size_t>(m_found[i].state)] << ' ' << m_found[i].us << ' ' << (m_found[i].text.empty() ? NOTHING : m_found[i].text) << '\n';
	}
}

// To the first that nothing is known of.
void DecoderChoice::Next() {
	m_decoder.End();
	m_times.clear();
	m_unpacked = 0;
	while (m_at < ALL && m_found[m_at].state != State::Unknown) {
		m_at++;
	}
	m_step = m_at < ALL ? Step::Begins : Step::Rests;
	if (m_step == Step::Rests) {
		m_copy.Release();
		Choose();
		Tell();
	}
}

void DecoderChoice::Choose() {
	const auto preferred = Preferred();
	const auto is_right  = [this](DecoderWay way) { return m_found[static_cast<size_t>(way)].state == State::Right; };
	const auto us        = [this](DecoderWay way) { return static_cast<float>(m_found[static_cast<size_t>(way)].us); };
	const auto other     = preferred == DecoderWay::Compute ? DecoderWay::Fragment : DecoderWay::Compute;
	const auto state     = m_found[static_cast<size_t>(preferred)].state;
	m_way = is_right(other) && (is_right(preferred) ? us(other) < us(preferred) * BETTER : state != State::Unknown) ? other : preferred;
}

void DecoderChoice::Tell() const {
	if (m_report != nullptr) {
		m_report->Line("pictures are unpacked by %s (%s %s, %s %s)", NAMES[static_cast<size_t>(m_way)], NAMES[0], STATES[static_cast<size_t>(m_found[0].state)], NAMES[1],
		               STATES[static_cast<size_t>(m_found[1].state)]);
		if (m_found[static_cast<size_t>(m_way)].state != State::Right) {
			m_report->Fault("this graphics card unpacks no picture right");
		}
		if (m_found[FULL].state != State::Right) {
			m_report->Line("not in full colour (%s): it is not asked for", STATES[static_cast<size_t>(m_found[FULL].state)]);
		}
	}
}

void DecoderChoice::Note(State state, const char* text) {
	m_found[m_at].state = state;
	m_found[m_at].text  = text;
	Store();
	if (m_report != nullptr) {
		m_report->Line("unpacking by %s: %s", NAMES[m_at], text);
	}
	Next();
}

VkResult DecoderChoice::Unpack(bool copy) {
	VkResult r = m_copy.AtLeast(*m_gpu, KnownPicture::Bytes(m_at == FULL), VK_BUFFER_USAGE_TRANSFER_DST_BIT, true);
	if (r != VK_SUCCESS || (r = m_gpu->BeginFrame()) != VK_SUCCESS) {
		return r;
	}
	m_gpu->Mark(Gpu::Moment::Begin);
	const bool done = m_decoder.Record() == PictureDecoder::Got::Picture;
	m_gpu->Mark(Gpu::Moment::Decoded);
	VkDeviceSize at = 0;
	for (const auto& plane: m_decoder.Planes()) {
		if (!copy || !done) {
			break;
		}
		VkBufferImageCopy all {};
		all.bufferOffset     = at;
		all.imageSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1};
		all.imageExtent      = {plane.Width(), plane.Height(), 1};
		Barrier(m_gpu->Commands(), plane.Image(), VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL);
		vkCmdCopyImageToBuffer(m_gpu->Commands(), plane.Image(), VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, m_copy.Buffer(), 1, &all);
		at += VkDeviceSize {plane.Width()} * plane.Height();
	}
	const VkMemoryBarrier2 seen {VK_STRUCTURE_TYPE_MEMORY_BARRIER_2, nullptr, VK_PIPELINE_STAGE_2_COPY_BIT, VK_ACCESS_2_TRANSFER_WRITE_BIT, VK_PIPELINE_STAGE_2_HOST_BIT,
	                             VK_ACCESS_2_HOST_READ_BIT};
	VkDependencyInfo       info {VK_STRUCTURE_TYPE_DEPENDENCY_INFO};
	info.memoryBarrierCount = 1;
	info.pMemoryBarriers    = &seen;
	vkCmdPipelineBarrier2(m_gpu->Commands(), &info);
	m_gpu->Mark(Gpu::Moment::End);
	if ((r = m_gpu->Submit(VK_NULL_HANDLE, VK_NULL_HANDLE)) == VK_SUCCESS) {
		r = m_gpu->Finish();
	}
	return r != VK_SUCCESS || done ? r : VK_ERROR_UNKNOWN;
}

VkResult DecoderChoice::Look() {
	// Whatever is not the card's loss is this way's fault, and the other one may do.
	const auto fails = [this](VkResult r) {
		if (r == VK_ERROR_DEVICE_LOST) { // it stays marked
			m_step = Step::Rests;
			if (m_report != nullptr) {
				m_report->Fault("the graphics card was lost by it");
			}
			return r;
		}
		std::array<char, 60> text;
		std::snprintf(text.data(), text.size(), "it does not work here (%d)", static_cast<int>(r));
		Note(State::Cannot, text.data());
		return VK_SUCCESS;
	};
	VkResult r = VK_SUCCESS;
	switch (m_step) {
		case Step::Rests: break;
		case Step::Begins: {
			if (m_report != nullptr) {
				constexpr std::array<const char*, ALL> STEPS = {"try unpacking by compute", "try unpacking by fragment", "try unpacking in full colour"};
				m_report->Step(STEPS[m_at]);
			}
			m_found[m_at].state = State::Broke; // until it is through
			Store();
			m_decoder.Begin(*m_gpu);
			if (m_at == FULL) {
				Choose();
			}
			m_decoder.Set(m_at == FULL ? m_way : static_cast<DecoderWay>(m_at));
			m_times.reserve(m_sample.pictures);
			m_step = Step::Unpacks;
			break;
		}
		case Step::Unpacks: {
			const auto got = m_decoder.Prepare(KnownPicture::Coded(m_at == FULL), r);
			if (got != PictureDecoder::Got::Picture) {
				return fails(r != VK_SUCCESS ? r : VK_ERROR_FORMAT_NOT_SUPPORTED);
			}
			const bool last = m_unpacked + 1 == m_sample.warm + m_sample.pictures;
			if ((r = Unpack(last)) != VK_SUCCESS) {
				return fails(r);
			}
			if (m_unpacked++ >= m_sample.warm) {
				m_times.push_back(m_gpu->TookUs(Gpu::Moment::Begin, Gpu::Moment::Decoded));
			}
			m_step = last ? Step::Compares : m_step;
			break;
		}
		case Step::Compares: {
			const std::vector<uint8_t> seen(m_copy.Bytes().begin(), m_copy.Bytes().begin() + static_cast<std::ptrdiff_t>(KnownPicture::Bytes(m_at == FULL))); // (this memory may be slow to read twice)
			const auto                 close = KnownPicture::Compare(seen, KnownPicture::Planes(m_at == FULL), m_at == FULL);
			std::ranges::sort(m_times);
			const auto ms = [this](size_t at) { return static_cast<double>(m_times[at]) / 1000.0; };
			m_found[m_at].us = m_times[m_times.size() / 2];
			std::array<char, 200> text;
			std::snprintf(text.data(), text.size(), "%s, %ux%u: %.1f %.1f %.1f dB, worst spot %.1f; %.2f ms, 95 of 100 within %.2f, most %.2f", close.Right() ? "right" : "WRONG",
			              KnownPicture::WIDTH, KnownPicture::HEIGHT, static_cast<double>(close.planes[0]), static_cast<double>(close.planes[1]), static_cast<double>(close.planes[2]),
			              static_cast<double>(close.spot), ms(m_times.size() / 2), ms(m_times.size() * 95 / 100), ms(m_times.size() - 1));
			Note(close.Right() ? State::Right : State::Wrong, text.data());
			break;
		}
	}
	return VK_SUCCESS;
}

} // namespace KytyLink
