#include "app/player/decoderChoice.h"
#include "app/player/gpu.h"
#include "app/player/gpuMemory.h"
#include "app/player/hdrScreen.h"
#include "app/player/layer.h"
#include "app/player/menuPicture.h"
#include "app/player/pagesDrawing.h"
#include "app/player/pictureDecoder.h"
#include "app/player/player.h"
#include "app/player/swapchain.h"
#include "app/report/reportFile.h"
#include "transport/sleeper.h"

#include <SDL3/SDL_video.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstring>
#include <optional>
#include <span>
#include <utility>
#include <vector>

namespace KytyLink {

namespace {

constexpr uint64_t SECOND_US    = 1000000;
constexpr uint64_t AGAIN_US     = 500000; // when nothing changes it is still drawn so often, should the system have lost it
constexpr size_t   MOST_LOST    = 3;      // times the graphics card is made anew
constexpr uint64_t LOST_WITHIN  = 60 * SECOND_US;
constexpr uint64_t SOONER_US    = 1000;   // before it was handed over the screen has never begun with a picture, but for what the clocks are apart
constexpr uint64_t LATER_US     = 500000;
constexpr VkDeviceSize MOST_FKAT_BYTES = 2u << 20u; // the strip of 7680x4320 in 16 bits is 1.1 MB, the bar at its edge 0.9
constexpr int      MOST_TRIES   = 3;      // to get an image of a window that is just being changed
constexpr VkFormat MEMORY_IMAGE = VK_FORMAT_R8G8B8A8_UNORM;
constexpr VkFormat MEMORY_HDR   = VK_FORMAT_A2B10G10R10_UNORM_PACK32;

// Without room for it a picture is not seen, and that is no reason to end.
VkResult UnlessNoRoom(VkResult result) {
	return result == VK_ERROR_OUT_OF_DEVICE_MEMORY || result == VK_ERROR_OUT_OF_HOST_MEMORY ? VK_SUCCESS : result;
}

class ScreenVulkan final: public PlayerScreen {
public:
	explicit ScreenVulkan(const ScreenWish& wish): m_wish(wish) {}
	~ScreenVulkan() override { End(); }

	bool Begin(SDL_Window* window, PlayerFeed& feed, Error& error) override {
		End();
		m_window = window;
		m_feed   = &feed;
		if (!Start(error)) {
			End();
			return false;
		}
		return true;
	}
	void End() override {
		Stop();
		m_feed    = nullptr;
		m_window  = nullptr;
		m_picture = nullptr;
		m_holds   = false;
		m_lost.fill(0);
	}
	PlayerCan Can() override;
	bool      Draw(bool title, ImDrawData* pages, Error& error) override;

	void                        Set(const ScreenWish& wish) override { m_wish = wish; }
	[[nodiscard]] ScreenFigures Figures() const override { return m_figures; }
	bool                        Pixels(std::vector<uint8_t>& rgba, uint32_t& width, uint32_t& height) override;
	bool                        HdrPixels(std::vector<uint16_t>& rgb, uint32_t& width, uint32_t& height) override;
	void                        PretendLost() override { m_gpu.PretendLost(); }
	void                        DrawAnew() override { m_due = true; }
	void                        TryFullColourAgain() override { m_decoder.TryFullColourAgain(); }
	void                        PretendNoRoom() override { m_decoder.PretendNoRoom(); }
	void                        PretendHdr(bool on) override { m_hdr_screen.Pretend(on); }
	void                        Use(ReportFile* report, const std::filesystem::path& folder) override {
		m_report = report;
		m_choice.Use(report, folder);
	}
	void                        LookAgain() override {
		m_choice.LookAgain();
		m_figures.looks = m_choice.Looks();
	}

private:
	bool     Start(Error& error);
	void     Stop();
	bool     StartAgain(Error& error);
	VkResult Once(bool title, ImDrawData* pages);
	VkResult LookAtCard();
	bool     FitImage(VkResult& result);
	bool     FitWindow(VkResult& result);
	void     ChooseColour(bool title);
	bool     ColourFits(VkResult& result);
	void     WaitForTurn(bool title);
	void     TellSeen();
	VkResult TakeAll(bool title, bool& changed);
	VkResult Place(const PictureFacts& facts, std::span<const uint8_t> tables);
	VkResult PlaceHeld();
	VkResult PlaceMenu();
	VkResult PlacePages(ImDrawData*& pages);
	void     RecordPages(ImDrawData& pages);
	bool     FindImage(VkResult& result);
	VkResult Record(bool title, ImDrawData* pages);
	void     RecordCopy(VkImage image, VkFormat format);
	void     RecordFkat();
	void     TellFkat();

	[[nodiscard]] bool     HasTitle() const { return m_holds && m_decoder.Filled(); }
	[[nodiscard]] bool     ScreenCanHdr() const { return m_window != nullptr ? m_hdr_screen.Can() : m_wish.memory_hdr; }
	[[nodiscard]] VkFormat Format() const { return m_window != nullptr ? m_swapchain.Format() : m_memory.Format(); }

	ScreenWish    m_wish;
	ScreenFigures m_figures;
	SDL_Window*   m_window = nullptr;
	PlayerFeed*   m_feed   = nullptr;
	ReportFile*   m_report = nullptr;
	Sleeper       m_sleeper;

	Gpu            m_gpu; // before all that lives on it, so that it ends after them
	HdrScreen      m_hdr_screen;
	Swapchain      m_swapchain;
	GpuImage       m_memory; // without a window: what is drawn on
	LayerPipes     m_pipes;
	DecoderChoice  m_choice;
	PictureDecoder m_decoder;
	MenuPicture    m_menu;
	Layer          m_title_layer;
	Layer          m_menu_layer;
	PagesDrawing   m_pages;
	GpuImage       m_pages_image; // on an HDR screen they are drawn here, as SDR, and laid over the picture like the menu
	Layer          m_pages_layer;
	GpuBuffer      m_copy;

	VkExtent2D m_size      = {}; // of the screen's picture
	Layer::Target m_target;      // and its colour
	bool       m_wants_hdr = false;
	VkFormat   m_pages_as  = VK_FORMAT_B8G8R8A8_UNORM; // the last format for SDR: with another one ImGui's renderer would have to be made anew
	// The strip of the picture that the frame that is out unpacks.
	GpuBuffer  m_fkat;
	FkatPlace  m_fkat_place;
	size_t     m_fkat_edge   = 0;     // from here on the bar at the edge, behind the strip
	bool       m_fkat_wide   = false; // 16 bits
	uint32_t   m_fkat_number = 0;     // of that picture; 0: none is read
	VkExtent2D m_copied    = {};
	VkFormat   m_copied_as = VK_FORMAT_UNDEFINED;

	const PictureToShow* m_picture      = nullptr; // the last one: the feed keeps it, and a new graphics card needs it again
	PictureFacts         m_held;                   // of the one that the planes hold: the last one may have been refused
	std::vector<uint8_t> m_held_tables;
	bool                 m_holds        = false;   // it is what the title shows now, and not black
	bool                 m_undecoded    = false;   // it is still to be unpacked
	bool                 m_prepared     = false;   // and its place on the screen is known
	bool                 m_unshown      = false;   // and nobody was told yet that it is seen
	bool                 m_decoded_last = false;   // the frame that is out unpacks a picture
	bool                 m_menu_new     = false;   // the menu is to be placed anew
	bool                 m_due          = true;    // something is to be seen that was not drawn yet
	bool                 m_had_title    = false;
	bool                 m_had_pages    = false;
	uint64_t             m_printed      = 0;       // PagesDrawing::Print of the pages that were drawn last, alone. 0: they are to be drawn whatever they look like
	uint64_t             m_drawn_at     = 0;
	uint64_t             m_turn_at      = 0;
	uint64_t             m_refresh_us   = 0;

	// Pictures that went to the screen, by the number of their Present.
	struct Gone {
		uint64_t present = 0;
		uint64_t at_us   = 0;
		uint32_t number  = 0;
	};
	std::array<Gone, 64> m_gone    = {};
	size_t               m_gone_at = 0;

	std::array<uint64_t, MOST_LOST> m_lost = {}; // when it was, 0: it was not
};

bool ScreenVulkan::Start(Error& error) {
	if (!m_gpu.Begin(m_window, error)) {
		return false;
	}
	m_figures.card = m_gpu.Name();
	if (m_report != nullptr) {
		m_report->Line("graphics card: %s, %s", m_gpu.Name(), m_gpu.Driver().c_str());
	}
	m_choice.Begin(m_gpu);
	m_decoder.Begin(m_gpu);
	m_decoder.Set(m_choice.Way());
	m_menu.Begin(m_gpu);
	VkResult r = m_pipes.Begin(m_gpu);
	if (r != VK_SUCCESS || (r = m_title_layer.Begin(m_gpu, m_pipes)) != VK_SUCCESS || (r = m_menu_layer.Begin(m_gpu, m_pipes)) != VK_SUCCESS ||
	    (r = m_pages_layer.Begin(m_gpu, m_pipes)) != VK_SUCCESS) {
		SayResult(error, "No GPU memory", r);
		return false;
	}
	if (m_window != nullptr) {
		m_swapchain.Begin(m_gpu, m_window);
		m_hdr_screen.Begin(m_gpu, m_window);
	}
	m_undecoded = m_picture != nullptr;
	m_prepared  = false;
	m_due       = true;
	m_printed   = 0;
	return true;
}

void ScreenVulkan::Stop() {
	if (m_gpu.Device() != VK_NULL_HANDLE) {
		vkDeviceWaitIdle(m_gpu.Device());
	}
	m_pages.End();
	m_copy.Release();
	m_fkat.Release();
	m_fkat_number = 0;
	m_title_layer.End();
	m_menu_layer.End();
	m_pages_layer.End();
	m_pages_image.Release();
	m_menu.End();
	m_decoder.End();
	m_choice.End();
	m_pipes.End();
	m_memory.Release();
	if (m_window != nullptr) {
		m_swapchain.End();
	}
	m_gpu.End();
	m_size   = {};
	m_copied = {};
}

// Everything on it is gone, but what the feed still has can be made again.
bool ScreenVulkan::StartAgain(Error& error) {
	const uint64_t now = NowUs();
	auto&          oldest = *std::min_element(m_lost.begin(), m_lost.end());
	if (oldest != 0 && now - oldest < LOST_WITHIN) {
		error.Set("GPU lost");
		return false;
	}
	oldest = now;
	m_figures.lost++;
	Stop();
	m_feed->TakeOverlayAgain();
	return Start(error);
}

PlayerCan ScreenVulkan::Can() {
	PlayerCan can;
	can.two_eyes    = true; // the left one
	can.full_colour = m_choice.MayFullColour() && m_decoder.HasRoomForFullColour();
	if (m_window == nullptr) {
		can.width  = m_wish.memory_width;
		can.height = m_wish.memory_height;
		can.hdr    = m_wish.memory_hdr;
		return can;
	}
	m_hdr_screen.Look(NowUs());
	can.hdr = m_hdr_screen.Can() && PictureDecoder::CanHdr(m_gpu, m_choice.Way());
	const SDL_DisplayMode* mode = SDL_GetDesktopDisplayMode(SDL_GetDisplayForWindow(m_window));
	if (mode != nullptr) { // the whole screen: the window can be made as large at any time
		can.width  = static_cast<uint32_t>(std::lround(static_cast<float>(mode->w) * mode->pixel_density));
		can.height = static_cast<uint32_t>(std::lround(static_cast<float>(mode->h) * mode->pixel_density));
		if (mode->refresh_rate_numerator > 0 && mode->refresh_rate_denominator > 0) {
			can.rate = static_cast<uint32_t>(int64_t {mode->refresh_rate_numerator} * 1000 / mode->refresh_rate_denominator);
		}
	}
	return can;
}

// The size of what is drawn on. False with VK_SUCCESS: nothing can be seen.
bool ScreenVulkan::FitImage(VkResult& result) {
	result             = VK_SUCCESS;
	const auto was     = m_size;
	const auto before  = m_target;
	m_target           = {.hdr = m_wants_hdr && ScreenCanHdr(), .white_nits = m_window != nullptr ? m_hdr_screen.White() : m_wish.memory_white};
	if (m_window != nullptr) {
		if (!FitWindow(result)) {
			return false;
		}
		m_size = m_swapchain.Size();
	} else {
		const VkFormat format = m_target.hdr ? MEMORY_HDR : MEMORY_IMAGE;
		m_size = {std::clamp(m_wish.memory_width, 1u, m_gpu.MostSize()), std::clamp(m_wish.memory_height, 1u, m_gpu.MostSize())};
		if (m_memory.Width() != m_size.width || m_memory.Height() != m_size.height || m_memory.Format() != format) {
			result = m_memory.Make(m_gpu, m_size.width, m_size.height, format, VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_TRANSFER_SRC_BIT);
			if (result != VK_SUCCESS) {
				m_size = {};
				return false;
			}
		}
	}
	m_pages_as = m_target.hdr ? m_pages_as : Format();
	if ((result = m_pipes.Onto(Format())) != VK_SUCCESS) {
		return false;
	}
	if (was.width == m_size.width && was.height == m_size.height && before == m_target) {
		return true;
	}
	m_due      = true;
	m_menu_new = true;
	if ((result = m_prepared ? Place(m_picture->facts, m_picture->tables) : PlaceHeld()) != VK_SUCCESS) {
		return false;
	}
	return true;
}

// The window's images in the wanted colour, or, when the system does not give them after all, in SDR.
bool ScreenVulkan::FitWindow(VkResult& result) {
	const Swapchain::Wish wish {.showing = m_wish.showing, .hdr = m_target.hdr, .copies = m_wish.copies};
	const uint32_t made = m_swapchain.Made();
	bool           fits = m_swapchain.Fit(wish, result);
	if (fits && !m_swapchain.Tell(m_target.hdr ? m_wish.title_light : std::nullopt)) {
		fits = m_swapchain.Fit(wish, result);
	}
	if (made != m_swapchain.Made()) {
		m_due  = true; // nothing is on these yet
		m_gone = {};   // and their pictures are counted anew
	}
	if (fits) {
		return true;
	}
	if (!wish.hdr || (result != VK_ERROR_FORMAT_NOT_SUPPORTED && result != VK_ERROR_INITIALIZATION_FAILED)) {
		return false;
	}
	m_hdr_screen.Refused();
	m_target.hdr = false;
	m_due        = true;
	return m_swapchain.Fit({.showing = m_wish.showing, .copies = m_wish.copies}, result);
}

// The screen's colour is the title's while that is seen. The pages alone are SDR, and black has no colour: then it stays as it is.
void ScreenVulkan::ChooseColour(bool title) {
	if (!title) {
		m_wants_hdr = false;
	} else if (m_prepared || HasTitle()) {
		m_wants_hdr = (m_prepared ? m_picture->facts : m_held).colour == Colour::Hdr10;
	}
}

// Before the picture that was just taken is drawn: it may be the first one of another colour. False as with FitImage.
bool ScreenVulkan::ColourFits(VkResult& result) {
	result = VK_SUCCESS;
	if (m_target.hdr == (m_wants_hdr && ScreenCanHdr())) {
		return true;
	}
	if (!FitImage(result)) {
		return false;
	}
	if (std::exchange(m_menu_new, false)) {
		result = PlaceMenu();
	}
	return result == VK_SUCCESS;
}

// One refresh after the last one, or at once when the title has something new: then it is on the screen as early as it can be.
void ScreenVulkan::WaitForTurn(bool title) {
	if (m_window != nullptr) {
		m_swapchain.WaitUntilShown();
	}
	const uint64_t turn = m_turn_at + m_refresh_us;
	if (title) {
		m_feed->Wait(turn);
	} else {
		m_sleeper.Until(turn);
	}
	// Even steps as long as nothing pushes it: what one wait is too long the next one is shorter.
	const uint64_t now = NowUs();
	m_turn_at          = now >= turn && now - turn < m_refresh_us / 2 ? turn : now;
}

// What the driver knows by now of the pictures that went out.
void ScreenVulkan::TellSeen() {
	for (Swapchain::Seen seen; m_window != nullptr && m_swapchain.TakeSeen(seen);) {
		for (auto& gone: m_gone) {
			if (gone.present == seen.number) {
				// There are drivers that say, in full screen, that a picture was seen long before it was there. Then nothing is known.
				if (seen.at_us == 0 || (seen.at_us + SOONER_US >= gone.at_us && seen.at_us <= gone.at_us + LATER_US)) {
					m_feed->Seen(gone.number, seen.at_us, seen.at_us != 0);
				}
				gone = {};
				break;
			}
		}
	}
}

VkResult ScreenVulkan::TakeAll(bool title, bool& changed) {
	VkResult r = VK_SUCCESS;
	if (title) {
		const uint64_t now = NowUs();
		if (const auto* next = m_feed->TakePicture(now, now + m_refresh_us); next != nullptr) {
			m_picture   = next;
			m_undecoded = true;
			m_unshown   = true;
		}
	}
	if (m_undecoded && m_picture->facts.flat_width == 0 && m_picture->facts.eye_width == 0) { // there is nothing to show: black
		m_undecoded           = false;
		m_holds               = false;
		m_figures.refused_now = 0;
		m_title_layer.Hide();
		changed = true;
	}
	if (m_undecoded) {
		m_undecoded = m_prepared = false;
		const auto got           = m_decoder.Prepare(*m_picture, r);
		if (got == PictureDecoder::Got::Failed) {
			return r;
		}
		if (got == PictureDecoder::Got::Picture) {
			if ((r = Place(m_picture->facts, m_picture->tables)) != VK_SUCCESS) {
				return r;
			}
			m_undecoded = m_prepared = true;
		} else {
			m_figures.Refuse(m_picture->facts, m_decoder.Why());
			m_unshown = false;
			if ((r = PlaceHeld()) != VK_SUCCESS) { // (one before it may have been placed and not drawn)
				return r;
			}
		}
		changed = true;
	}
	if (title) {
		if (m_menu.Take(*m_feed, r)) {
			m_menu_new = true;
			changed    = true;
		}
		if (r == VK_ERROR_DEVICE_LOST) {
			return r;
		}
	}
	if (m_menu_new) {
		m_menu_new = false;
		return PlaceMenu();
	}
	return VK_SUCCESS;
}

VkResult ScreenVulkan::PlaceHeld() {
	if (!HasTitle()) {
		m_title_layer.Hide();
		return VK_SUCCESS;
	}
	return Place(m_held, m_held_tables);
}

VkResult ScreenVulkan::Place(const PictureFacts& f, std::span<const uint8_t> tables) {
	Layer::Source source;
	source.planes = true;
	source.views  = {m_decoder.Planes()[0].View(), m_decoder.Planes()[1].View(), m_decoder.Planes()[2].View()};
	source.colour = f.colour;
	source.full_colour = IsFullColour(f.codec);
	if (f.flat_width != 0) {
		source.width  = f.flat_width;
		source.height = f.flat_height;
	} else { // the left eye, spread out evenly
		source.width  = f.eye_width;
		source.height = f.eye_height;
		source.beside = true;
		if (tables.size() >= f.Tables() * 2) {
			source.columns = tables.first(size_t {f.columns} * 2);
			source.rows    = tables.subspan(source.columns.size(), size_t {f.rows} * 2);
		}
	}
	return UnlessNoRoom(m_title_layer.Set(source, FitInto(m_size.width, m_size.height, source.ShapeWidth(), source.ShapeHeight()), m_target));
}

VkResult ScreenVulkan::PlaceMenu() {
	if (!m_menu.Shown()) {
		m_menu_layer.Hide();
		return VK_SUCCESS;
	}
	Layer::Source source;
	source.views  = {m_menu.Image().View()};
	source.width  = m_menu.Image().Width();
	source.height = m_menu.Image().Height();
	m_menu_layer.Changed();
	return UnlessNoRoom(m_menu_layer.Set(source, FitInto(m_size.width, m_size.height, source.width, source.height), m_target));
}

// Makes ready what they are drawn with; null after it: they cannot be drawn now.
VkResult ScreenVulkan::PlacePages(ImDrawData*& pages) {
	if (pages == nullptr || !m_target.hdr) {
		m_pages_image.Release();
	}
	if (pages != nullptr && !m_pages.Prepare(m_gpu, m_target.hdr ? m_pages_as : Format())) {
		pages = nullptr;
	}
	if (pages == nullptr || !m_target.hdr) {
		return VK_SUCCESS;
	}
	if (m_pages_image.Width() != m_size.width || m_pages_image.Height() != m_size.height || m_pages_image.Format() != m_pages_as) {
		if (const VkResult r = m_pages_image.Make(m_gpu, m_size.width, m_size.height, m_pages_as, VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_SAMPLED_BIT); r != VK_SUCCESS) {
			m_pages.KeepUp(*pages);
			pages = nullptr;
			return UnlessNoRoom(r);
		}
	}
	Layer::Source source;
	source.views  = {m_pages_image.View()};
	source.width  = m_size.width;
	source.height = m_size.height;
	return m_pages_layer.Set(source, {0, 0, m_size.width, m_size.height}, m_target);
}

// The window's next image. While its size is being changed the first one may be out of date already.
bool ScreenVulkan::FindImage(VkResult& result) {
	result = VK_SUCCESS;
	if (m_window == nullptr) {
		return true;
	}
	for (int i = 0; i < MOST_TRIES; i++) {
		if (m_swapchain.Acquire(result)) {
			return true;
		}
		if (result != VK_SUCCESS || !FitImage(result)) {
			break;
		}
		if (m_menu_new && (m_menu_new = false, result = PlaceMenu()) != VK_SUCCESS) {
			break;
		}
	}
	if (result == VK_TIMEOUT || result == VK_NOT_READY) {
		result = VK_SUCCESS;
	}
	return false;
}

// Whatever goes wrong after BeginFrame is told after the frame is out (Gpu::Commands).
VkResult ScreenVulkan::Record(bool title, ImDrawData* pages) {
	const bool copies = m_wish.copies && (m_window == nullptr || m_swapchain.CanCopy());
	VkResult   r      = VK_SUCCESS;
	if ((copies && (r = m_copy.AtLeast(m_gpu, VkDeviceSize {m_size.width} * m_size.height * 4, VK_BUFFER_USAGE_TRANSFER_DST_BIT, true)) != VK_SUCCESS) ||
	    (m_wish.fkat && (r = m_fkat.AtLeast(m_gpu, MOST_FKAT_BYTES, VK_BUFFER_USAGE_TRANSFER_DST_BIT, true)) != VK_SUCCESS) || (r = m_gpu.BeginFrame()) != VK_SUCCESS) {
		return r;
	}
	VkCommandBuffer commands = m_gpu.Commands();
	m_gpu.Mark(Gpu::Moment::Begin);
	if (m_undecoded) {
		m_undecoded = m_prepared = false;
		if (m_decoder.Record() == PictureDecoder::Got::Picture) {
			m_held = m_picture->facts;
			m_held_tables.assign(m_picture->tables.begin(), m_picture->tables.end());
			m_holds = true;
			m_figures.pictures++;
			m_figures.refused_now = 0;
			m_figures.holes += m_picture->missing != 0 ? 1 : 0;
			m_title_layer.Changed();
			RecordFkat();
		} else {
			m_figures.Refuse(m_picture->facts, m_decoder.Why());
			m_unshown = false;
			m_title_layer.Hide(); // the planes were written to
		}
	}
	m_gpu.Mark(Gpu::Moment::Decoded);
	m_menu.Record();
	if (title) {
		m_title_layer.Prepare();
		m_menu_layer.Prepare();
	}
	if (pages != nullptr && m_target.hdr) {
		RecordPages(*pages);
	}

	VkImage     image = m_window != nullptr ? m_swapchain.Image() : m_memory.Image();
	VkImageView view  = m_window != nullptr ? m_swapchain.View() : m_memory.View();
	Barrier(commands, image, VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL);
	VkRenderingAttachmentInfo onto {VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_INFO};
	onto.imageView        = view;
	onto.imageLayout      = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
	onto.loadOp           = VK_ATTACHMENT_LOAD_OP_CLEAR;
	onto.storeOp          = VK_ATTACHMENT_STORE_OP_STORE;
	onto.clearValue.color = {{0.0f, 0.0f, 0.0f, 1.0f}};
	VkRenderingInfo info {VK_STRUCTURE_TYPE_RENDERING_INFO};
	info.renderArea           = {{0, 0}, m_size};
	info.layerCount           = 1;
	info.colorAttachmentCount = 1;
	info.pColorAttachments    = &onto;
	vkCmdBeginRendering(commands, &info);
	if (title) {
		if (HasTitle()) {
			m_title_layer.Draw();
		}
		m_menu_layer.Draw();
	}
	if (pages != nullptr && m_target.hdr) {
		m_pages_layer.Draw();
	} else if (pages != nullptr) {
		m_pages.Draw(*pages, commands);
	}
	vkCmdEndRendering(commands);
	m_gpu.Mark(Gpu::Moment::End);
	if (copies) {
		Barrier(commands, image, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL);
		RecordCopy(image, Format());
	}
	if (m_window != nullptr) {
		Barrier(commands, image, copies ? VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL : VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL, VK_IMAGE_LAYOUT_PRESENT_SRC_KHR);
	}
	return VK_SUCCESS;
}

// Onto nothing: ImGui's renderer mixes so that colours multiplied by their alpha are left.
void ScreenVulkan::RecordPages(ImDrawData& pages) {
	VkCommandBuffer commands = m_gpu.Commands();
	Barrier(commands, m_pages_image.Image(), VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL);
	VkRenderingAttachmentInfo onto {VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_INFO};
	onto.imageView   = m_pages_image.View();
	onto.imageLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
	onto.loadOp      = VK_ATTACHMENT_LOAD_OP_CLEAR;
	onto.storeOp     = VK_ATTACHMENT_STORE_OP_STORE;
	VkRenderingInfo info {VK_STRUCTURE_TYPE_RENDERING_INFO};
	info.renderArea           = {{0, 0}, m_size};
	info.layerCount           = 1;
	info.colorAttachmentCount = 1;
	info.pColorAttachments    = &onto;
	vkCmdBeginRendering(commands, &info);
	m_pages.Draw(pages, commands);
	vkCmdEndRendering(commands);
	Barrier(commands, m_pages_image.Image(), VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
}

void ScreenVulkan::RecordCopy(VkImage image, VkFormat format) {
	VkBufferImageCopy all {};
	all.imageSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1};
	all.imageExtent      = {m_size.width, m_size.height, 1};
	vkCmdCopyImageToBuffer(m_gpu.Commands(), image, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, m_copy.Buffer(), 1, &all);
	const VkMemoryBarrier2 seen {VK_STRUCTURE_TYPE_MEMORY_BARRIER_2, nullptr, VK_PIPELINE_STAGE_2_COPY_BIT, VK_ACCESS_2_TRANSFER_WRITE_BIT, VK_PIPELINE_STAGE_2_HOST_BIT,
	                             VK_ACCESS_2_HOST_READ_BIT};
	VkDependencyInfo       info {VK_STRUCTURE_TYPE_DEPENDENCY_INFO};
	info.memoryBarrierCount = 1;
	info.pMemoryBarriers    = &seen;
	vkCmdPipelineBarrier2(m_gpu.Commands(), &info);
	m_copied    = m_size;
	m_copied_as = format;
}

// The strip and the bar at the edge out of the brightness of the picture that was just unpacked: before anything is drawn from it, so that neither the window's size nor its colour is in it.
void ScreenVulkan::RecordFkat() {
	const auto&     plane = m_decoder.Planes()[0];
	const FkatPlace place {.width = m_held.flat_width, .height = m_held.flat_height};
	const auto      strip = place.Whole(), edge = place.Edge();
	const uint32_t  one  = plane.Format() == VK_FORMAT_R16_UNORM ? 2 : 1;
	const auto      bytes = [&](const FkatPlace::Area& a) { return VkDeviceSize {a.width} * a.height * one; };
	const VkDeviceSize behind = (bytes(strip) + 3) / 4 * 4; // (where a copy may begin)
	if (!m_wish.fkat || !place.Fits() || strip.x + strip.width > plane.Width() || edge.height > plane.Height() || behind + bytes(edge) > MOST_FKAT_BYTES) {
		return;
	}
	const auto from = [](const FkatPlace::Area& a, VkDeviceSize to) {
		VkBufferImageCopy copy {};
		copy.bufferOffset     = to;
		copy.imageSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1};
		copy.imageOffset      = {static_cast<int32_t>(a.x), static_cast<int32_t>(a.y), 0};
		copy.imageExtent      = {a.width, a.height, 1};
		return copy;
	};
	const VkBufferImageCopy copies[] = {from(strip, 0), from(edge, behind)};
	Barrier(m_gpu.Commands(), plane.Image(), VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL);
	vkCmdCopyImageToBuffer(m_gpu.Commands(), plane.Image(), VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, m_fkat.Buffer(), 2, copies);
	Barrier(m_gpu.Commands(), plane.Image(), VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
	const VkMemoryBarrier2 seen {VK_STRUCTURE_TYPE_MEMORY_BARRIER_2, nullptr, VK_PIPELINE_STAGE_2_COPY_BIT, VK_ACCESS_2_TRANSFER_WRITE_BIT, VK_PIPELINE_STAGE_2_HOST_BIT,
	                             VK_ACCESS_2_HOST_READ_BIT};
	VkDependencyInfo       info {VK_STRUCTURE_TYPE_DEPENDENCY_INFO};
	info.memoryBarrierCount = 1;
	info.pMemoryBarriers    = &seen;
	vkCmdPipelineBarrier2(m_gpu.Commands(), &info);
	m_fkat_place  = place;
	m_fkat_edge   = behind;
	m_fkat_wide   = one == 2;
	m_fkat_number = m_picture->number;
}

// After Finish: the frame before this one is through.
void ScreenVulkan::TellFkat() {
	if (const uint32_t number = std::exchange(m_fkat_number, 0); number != 0) {
		const size_t one  = m_fkat_wide ? 2 : 1;
		const auto   seen = ReadFkat(m_fkat_place, {.bytes = m_fkat.Bytes().data(), .stride = m_fkat_place.Whole().width * one, .wide = m_fkat_wide});
		m_feed->SawFkat(number, seen, ReadFkatEdge(m_fkat_place, {.bytes = m_fkat.Bytes().data() + m_fkat_edge, .stride = m_fkat_place.Edge().width * one, .wide = m_fkat_wide}, seen));
	}
}

// While nothing else is wanted of it.
VkResult ScreenVulkan::LookAtCard() {
	const VkResult r = m_choice.Look();
	if (r == VK_SUCCESS && !m_choice.Looks()) {
		m_decoder.Set(m_choice.Way());
		m_undecoded = m_picture != nullptr; // for when the title is seen again
		m_prepared  = false;
	}
	return r;
}

VkResult ScreenVulkan::Once(bool title, ImDrawData* pages) {
	VkResult r = m_gpu.Finish();
	if (r != VK_SUCCESS || (!title && m_choice.Looks() && (r = LookAtCard()) != VK_SUCCESS)) {
		return r;
	}
	TellFkat();
	m_figures.looks = m_choice.Looks();
	const PlayerCan can  = Can(); // the window may be on another screen now
	const uint32_t  rate = m_window != nullptr ? can.rate : m_wish.memory_rate;
	m_figures.hdr_why    = m_window == nullptr ? "there is no screen" : m_hdr_screen.Can() && !can.hdr ? "the graphics card cannot unpack it" : m_hdr_screen.Why();
	m_figures.sdr_nits   = !can.hdr ? 0 : m_window != nullptr ? m_hdr_screen.White() : m_wish.memory_white;
	m_refresh_us        = rate == 0 ? 0 : std::clamp<uint64_t>(SECOND_US * 1000 / rate, 1000, 100000);
	if (const uint32_t took = m_gpu.TookUs(Gpu::Moment::Decoded, Gpu::Moment::End); took != 0) {
		m_figures.draw_us = took;
	}
	if (m_decoded_last) {
		m_figures.decode_us = m_gpu.TookUs(Gpu::Moment::Begin, Gpu::Moment::Decoded);
	}
	ChooseColour(title);
	if (!FitImage(r)) {
		if (r == VK_SUCCESS) { // hidden: the title's newest picture stays with the feed, and costs nothing until it can be seen
			if (pages != nullptr) {
				m_pages.KeepUp(*pages);
			}
			m_turn_at            = m_sleeper.Until(m_turn_at + m_refresh_us);
			m_due                = true;
			m_figures.same_since = 0;
		}
		return r;
	}
	TellSeen();
	WaitForTurn(title);
	// The pages alone are drawn only when they look otherwise than the last time: whoever only looks at a page wants its battery to last. With a title under them, or while the card is looked at, always.
	const uint64_t print = pages != nullptr && !title && !m_wish.always && !m_choice.Looks() ? PagesDrawing::Print(*pages) : 0;
	const bool     same  = print != 0 && print == m_printed && !m_due;
	m_figures.same_since = !same ? 0 : m_figures.same_since != 0 ? m_figures.same_since : NowUs();
	bool changed         = m_due || (pages != nullptr ? !same : m_had_pages) || title != m_had_title || NowUs() - m_drawn_at >= AGAIN_US;
	if ((r = TakeAll(title, changed)) != VK_SUCCESS) {
		return r;
	}
	m_had_title = title;
	if (!changed) {
		return VK_SUCCESS;
	}
	m_due = true; // until it is drawn
	ChooseColour(title);
	if (!ColourFits(r) || !FindImage(r) || (r = PlacePages(pages)) != VK_SUCCESS) {
		return r;
	}
	m_decoded_last = m_undecoded;
	if ((r = Record(title, pages)) != VK_SUCCESS) {
		return r;
	}
	if (m_window == nullptr) {
		r = m_gpu.Submit(VK_NULL_HANDLE, VK_NULL_HANDLE);
	} else {
		r = m_gpu.Submit(m_swapchain.Acquired(), m_swapchain.Drawn());
		if (r == VK_SUCCESS || r == VK_ERROR_DEVICE_LOST) { // (lost: it may be out or not, and must not be waited for a second time)
			m_swapchain.Submitted();
		}
		if (r == VK_SUCCESS) {
			r = m_swapchain.Present();
		}
	}
	if (r != VK_SUCCESS || (r = UnlessNoRoom(PagesDrawing::Result())) != VK_SUCCESS) {
		return r;
	}
	m_drawn_at  = NowUs();
	m_due       = false;
	m_had_pages = pages != nullptr;
	m_printed   = m_had_pages ? print : 0;
	m_figures.tells = m_gpu.TellsLight();
	m_figures.made = m_swapchain.Made();
	m_figures.width = m_size.width;
	m_figures.height = m_size.height;
	m_figures.showing = m_window == nullptr ? "into memory" : m_swapchain.InWords();
	m_figures.told = m_window != nullptr ? m_swapchain.Told() : std::nullopt;
	m_figures.hdr = title && HasTitle() && m_held.colour == Colour::Hdr10 && m_target.hdr;
	m_figures.frames++;
	if (m_unshown && title) {
		m_unshown = false;
		m_feed->Shown(m_picture->number, m_drawn_at);
		if (m_window != nullptr) {
			m_gone[m_gone_at++ % m_gone.size()] = {m_swapchain.Number(), m_drawn_at, m_picture->number};
		}
	}
	return VK_SUCCESS;
}

bool ScreenVulkan::Draw(bool title, ImDrawData* pages, Error& error) {
	if (m_feed == nullptr) {
		error.Set("No screen");
		return false;
	}
	while (true) {
		const VkResult r = Once(title, pages);
		if (r == VK_SUCCESS) {
			return true;
		}
		if (r != VK_ERROR_DEVICE_LOST) {
			SayResult(error, "Drawing failed", r);
			return false;
		}
		if (!StartAgain(error)) {
			return false;
		}
	}
}

bool ScreenVulkan::Pixels(std::vector<uint8_t>& rgba, uint32_t& width, uint32_t& height) {
	if (m_copied.width == 0 || m_gpu.Finish() != VK_SUCCESS) {
		return false;
	}
	width  = m_copied.width;
	height = m_copied.height;
	rgba.resize(size_t {width} * height * 4);
	std::memcpy(rgba.data(), m_copy.Bytes().data(), rgba.size());
	if (HdrScreen::IsFormat(m_copied_as)) {
		for (size_t i = 0; i < rgba.size(); i += 4) {
			uint32_t all = 0;
			std::memcpy(&all, &rgba[i], sizeof(all));
			const uint32_t low = all >> 2u & 0xffu, high = all >> 22u & 0xffu;
			const bool     red_low = m_copied_as == VK_FORMAT_A2B10G10R10_UNORM_PACK32;
			rgba[i]                = static_cast<uint8_t>(red_low ? low : high);
			rgba[i + 1]            = static_cast<uint8_t>(all >> 12u & 0xffu);
			rgba[i + 2]            = static_cast<uint8_t>(red_low ? high : low);
			rgba[i + 3]            = 255;
		}
	}
	if (m_copied_as == VK_FORMAT_B8G8R8A8_UNORM) {
		for (size_t i = 0; i < rgba.size(); i += 4) {
			std::swap(rgba[i], rgba[i + 2]);
		}
	}
	return true;
}

bool ScreenVulkan::HdrPixels(std::vector<uint16_t>& rgb, uint32_t& width, uint32_t& height) {
	if (m_copied.width == 0 || !HdrScreen::IsFormat(m_copied_as) || m_gpu.Finish() != VK_SUCCESS) {
		return false;
	}
	width               = m_copied.width;
	height              = m_copied.height;
	const size_t count  = size_t {width} * height;
	const bool   red_low = m_copied_as == VK_FORMAT_A2B10G10R10_UNORM_PACK32;
	rgb.resize(count * 3);
	for (size_t i = 0; i < count; i++) {
		uint32_t all = 0;
		std::memcpy(&all, &m_copy.Bytes()[i * 4], sizeof(all));
		const auto low = static_cast<uint16_t>(all & 0x3ffu), high = static_cast<uint16_t>(all >> 20u & 0x3ffu);
		rgb[i * 3]     = red_low ? low : high;
		rgb[i * 3 + 1] = static_cast<uint16_t>(all >> 10u & 0x3ffu);
		rgb[i * 3 + 2] = red_low ? high : low;
	}
	return true;
}

} // namespace

std::unique_ptr<PlayerScreen> MakeScreen(const ScreenWish& wish) {
	return std::make_unique<ScreenVulkan>(wish);
}

void ReadyForPages(ImGuiContext& context) {
	PagesDrawing::Announce(context);
}

} // namespace KytyLink
