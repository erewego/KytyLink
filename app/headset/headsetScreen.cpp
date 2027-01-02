#include "app/headset/headsetScreen.h"

#include "app/headset/eyeSize.h"
#include "app/headset/handControls.h"
#include "app/headset/handModels.h"
#include "app/headset/handsLayer.h"
#include "app/headset/hdrWay.h"
#include "app/headset/headset.h"
#include "app/headset/headsetImage.h"
#include "app/headset/roomPipes.h"
#include "app/player/decoderChoice.h"
#include "app/player/gpu.h"
#include "app/player/gpuMemory.h"
#include "app/headset/overlayPlace.h"
#include "app/player/menuPicture.h"
#include "app/player/pagesDrawing.h"
#include "app/player/pictureDecoder.h"
#include "app/report/reportFile.h"
#include "app/system/thisSystem.h"
#include "app/ui/sizes.h"
#include "transport/sleeper.h"

#include <SDL3/SDL_stdinc.h>
#include <imgui.h>

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <iterator>
#include <span>
#include <utility>
#include <vector>

namespace KytyLink {

namespace {

constexpr uint64_t SECOND_US = 1000000;
constexpr uint64_t REST_US   = 50000;           // between two looks while nobody wears it
constexpr uint64_t PATIENCE  = 60 * SECOND_US;  // a headset that was lost is looked for so long
constexpr uint32_t ANY_RATE  = 120000;          // as long as the headset's own is not known: the title gives what it can

// These were tried in a headset. A flat picture is 65 degrees wide, and what hangs before it covers the same part of the view, as on a screen. In a title
// that is all around it hangs nearer: the title's own things, a dashboard at 0.7 m, are nearer still and it is drawn over them, which the eyes mind less
// the smaller the step is.
constexpr float FLAT_AWAY_M  = 2.5f;
constexpr float FLAT_WIDTH_M = 3.2f;
constexpr float NEAR_AWAY_M  = PAGES_AWAY_M; // of what hangs before a flat picture
constexpr float ROOM_AWAY_M  = 1.5f; // and in a title that is all around
constexpr float VIEW         = FLAT_WIDTH_M / FLAT_AWAY_M;
// The edges for the performance figures in a title that is all around, as tangents from straight ahead: 36 degrees to the side, 27 up and 32 down. Farther out the eyes do not go without the head. In a
// headset that shows less it is this part of what both eyes see.
constexpr float EDGE_SIDE = 0.72f, EDGE_UP = 0.50f, EDGE_DOWN = 0.62f, EDGE_OF_VIEW = 0.85f;
constexpr float EDGE_FLAT = 0.98f; // of a flat picture's half

constexpr float    RAY_WIDTH_M = 0.006f;
constexpr uint32_t RAY_WIDTH   = 16;
constexpr uint32_t RAY_HEIGHT  = 256;
constexpr uint32_t DOT_SIZE    = 32;     // (as wide as it is seen it has about 20 of a headset's own pixels)
constexpr float    DOT_WIDTH   = 0.017f; // of its distance from the eyes: about 1 degree
constexpr float    DOT_PRESSED = 0.7f;   // it is so much smaller then

constexpr uint32_t MOST_EYE     = 4096;
constexpr uint32_t EVEN_EYE     = ~15u;
constexpr uint32_t USUAL_EYES   = 12; // EyeSize
constexpr size_t   MOST_LINE    = 360; // of the report
constexpr uint64_t TEST_US      = 20 * SECOND_US; // the picture test is seen
constexpr VkFormat TEST_FORMAT  = VK_FORMAT_R16G16B16A16_SFLOAT;
constexpr VkFormat PAGES_FORMAT = VK_FORMAT_R8G8B8A8_UNORM;

VkResult UnlessNoRoom(VkResult result) {
	return result == VK_ERROR_OUT_OF_DEVICE_MEMORY || result == VK_ERROR_OUT_OF_HOST_MEMORY ? VK_SUCCESS : result;
}

// KYTYLINK_EYES: how large the images of the title's eyes may become, in percent of what the headset's software asks for, from 100 to 200; 150 by itself. "plain": as
// it was before that: 100, and without the better filter.
struct EyesWish {
	uint32_t eighths = USUAL_EYES;
	bool     sharp   = true;
};
EyesWish WishForEyes() {
	const std::string v = ThisSystem::Switch("KYTYLINK_EYES");
	if (v.empty()) {
		return {};
	}
	if (v == "plain") {
		return {EyeSize::OWN, false};
	}
	return {static_cast<uint32_t>(std::clamp(std::strtol(v.c_str(), nullptr, 10), 100L, 200L)) * EyeSize::OWN / 100, true};
}

// KYTYLINK_BITS=8: a title's picture is unpacked with 8 bits a colour, also when it had more.
bool WantsFine() {
	return ThisSystem::Switch("KYTYLINK_BITS") != "8";
}

// KYTYLINK_HANDS: how the controllers are seen with the pages. By itself as the headset has them; "plain": the app's own shape; "off": the beam alone.
enum class HandsWish : uint8_t { Own, Plain, Off };
HandsWish WishForHands() {
	const std::string v = ThisSystem::Switch("KYTYLINK_HANDS");
	return v == "off" ? HandsWish::Off : v == "plain" ? HandsWish::Plain : HandsWish::Own;
}

class HeadsetVulkan final: public HeadsetScreen {
public:
	explicit HeadsetVulkan(XrWay way): m_runtime(way) {}
	~HeadsetVulkan() override { End(); }

	Found Find(Error& error) override { return m_runtime.Is() || m_runtime.Begin(error) ? Found::Yes : m_runtime.IsAway() ? Found::NotNow : Found::No; }
	void WaitForOne() override { m_waits = true; }
	void PretendTook(uint32_t unpack_us, uint32_t draw_us) override { m_pretend_took = {unpack_us, draw_us}; }


	bool Begin(SDL_Window* window, PlayerFeed& feed, Error& error) override;
	void End() override;
	bool Look(HeadsetLook& look, Error& error) override;
	bool Draw(bool title, ImDrawData* pages, Error& error) override;

	void                        Use(ReportFile* report, const std::filesystem::path& folder) override {
		m_report = report;
		m_choice.Use(report, folder);
	}
	void                        LookAgain() override {
		m_choice.LookAgain();
		m_figures.looks = m_choice.Looks();
	}
	void                        Pace(uint32_t title) override { m_headset.Pace(title, m_choice.Looks()); } // (what is measured at rest would say too much)
	void                        MayFollow(bool may) override { m_headset.MayFollow(may); }
	void                        Recentre() override { m_headset.Recentre(); }
	void                        FiguresAt(const FigurePlaces& places) override { m_figures_place.Use(places); }
	bool                        Rest(bool& worn) override;
	void                        Shake(const std::array<float, 2>& strengths) override;
	void                        Show(const std::optional<Ray>& ray, bool hands) override {
		m_ray        = ray;
		m_with_hands = hands;
	}
	PlayerCan                   Can() override;
	[[nodiscard]] PictureSize   PagesSize() const override;
	[[nodiscard]] Plane         PagesPlane() const override;
	[[nodiscard]] bool          FollowsEyes() const override { return m_runtime.FollowsEyes(); }
	[[nodiscard]] std::string   Name() const override { return m_runtime.Name(); }
	void                        Set(const ScreenWish& wish) override;
	[[nodiscard]] ScreenFigures Figures() const override { return m_figures; }
	bool                        Pixels(std::vector<uint8_t>&, uint32_t&, uint32_t&) override { return false; } // they are the runtime's
	bool                        HdrPixels(std::vector<uint16_t>&, uint32_t&, uint32_t&) override { return false; }
	void                        PretendHdr(bool) override {} // (tests/made-up-headset.h has one)
	void                        PretendLost() override { m_gpu.PretendLost(); }

private:
	bool Start(Error& error);
	void DescribeDisplay();
	void NameColours();
	bool StartDrawing(Error& error); // with a session
	void Stop();
	void StopDrawing();
	void Lose();
	bool StartAgain(Error& error);
	void Step(const char* what) { m_report != nullptr ? m_report->Step(what) : void(); }
	void Describe();
	void DescribeRates();
	void DescribeColours(const std::vector<int64_t>& formats);
	void TellFacts();
	void FollowTime();
	bool ReadyEyes();
	bool ReadyTest();

	void     SetWay();
	VkResult LookAtCard();
	VkResult Fill(bool title, ImDrawData* pages);
	VkResult TakeTitle();
	VkResult TakeMenu();
	bool     MakeRoomForPages(const ImDrawData& pages);
	bool     Ready(HeadsetImage& image, uint32_t width, uint32_t height, uint32_t layers = 1);
	bool     ReadyTitle(HeadsetImage& image, uint32_t width, uint32_t height, uint32_t layers);
	void     TellLight(HeadsetImage& image) const;
	void     DrawPages(ImDrawData& pages);
	bool     ReadyHands(VkResult& result);
	void     TellHands();
	[[nodiscard]] bool ShowsRay() const;
	[[nodiscard]] float DotWidth(const Ray& ray) const;
	void     HangRay(const Ray& ray, const std::array<float, 4>& page); // `page`: how that is turned where it ends
	void     Compose(bool title, bool pages);
	void     Add(const XrCompositionLayerQuad& quad); // to the layers

	struct MenuShown {
		OverlayArea apart;
		bool        open = false; // the emulator's menu takes the pads
		float       width = 0, height = 0; // that it is a part of
	};
	void                HangMenu(const Plane& plane, bool pages);
	[[nodiscard]] Vector3 InView(const Plane& plane, OverlayAt at, float width, float height) const;
	[[nodiscard]] MenuShown MenuNow() const { return {m_menu.Apart(), m_menu.IsOpen(), static_cast<float>(m_menu.Image().Width()), static_cast<float>(m_menu.Image().Height())}; }
	[[nodiscard]] std::optional<OverlayPlace::Look> HeadLook() const;
	[[nodiscard]] float EyeAcross(float tangent) const; // the headset's own pixels across a part of the view; 0: not known yet
	[[nodiscard]] bool  AllAround() const { return m_shows_title && m_held.flat_width == 0; }
	[[nodiscard]] XrCompositionLayerQuad Hang(const HeadsetImage& image, const Pose& where, float width, float height, bool clear) const;

	Runtime       m_runtime;
	ScreenFigures m_figures;
	PlayerFeed*   m_feed   = nullptr;
	ReportFile*   m_report = nullptr;
	Sleeper       m_sleeper;

	std::optional<std::pair<uint32_t, uint32_t>> m_pretend_took;

	bool          m_waits   = false;
	bool          m_is_lost = false;
	bool          m_rests   = false; // Rest: there is a session, and nothing to draw with
	uint64_t      m_lost_at  = 0; // since then no picture was shown any more; 0: it was not lost
	uint64_t      m_began_at = 0; // the last time that it could be begun
	uint64_t      m_try_at   = 0;

	Gpu            m_gpu; // before all that lives on it, so that it ends after them
	Headset        m_headset;
	HdrWay         m_hdr;
	RoomPipes      m_pipes;
	ScreenWish     m_wish;
	EyeSize        m_eye_size;
	uint32_t       m_most_eighths = EyeSize::OWN;
	DecoderChoice  m_choice;
	bool           m_in_hdr = false; // the title's image is, whatever its picture is
	bool           m_unpacks_ten = false; // the card has planes for more than 8 bits a colour. While it is lost: the last one had
	PictureDecoder m_decoder;
	MenuPicture    m_menu;
	PagesDrawing   m_pages;
	GpuImage       m_pages_picture;
	HeadsetImage   m_eyes; // two layers
	HeadsetImage   m_flat;
	HeadsetImage   m_menu_image;
	HeadsetImage   m_pages_image;
	HeadsetImage   m_ray_image;
	HeadsetImage   m_dot_image; // where the ray meets the pages
	HeadsetImage   m_test_image;
	uint64_t       m_test_until = 0; // 0: it was not seen yet
	bool           m_can_test   = false;
	VkFormat       m_format = VK_FORMAT_UNDEFINED;

	const PictureToShow* m_picture     = nullptr; // the last one: the feed keeps it, and a new graphics card needs it again
	bool                 m_undecoded   = false;   // it is still to be unpacked
	PictureFacts         m_held;                  // of the one that is in m_eyes or m_flat
	bool                 m_holds       = false;   // it is what the title shows now, and not black
	bool                 m_draws_title = false;   // in this frame
	bool                 m_takes_menu  = false;   // something of it is new, and goes to the graphics card in this frame whatever else happens
	bool                 m_menu_due    = false;   // it is not yet in all of m_menu_image as it is now
	PictureSize          m_menu_size;
	MenuShown            m_menu_shown; // what belongs to the picture that is in m_menu_image: the next one may be here and not in it yet
	OverlayPlace         m_figures_place;
	bool                 m_shows_title = false; // in the last frame
	std::array<bool, 2>  m_said_panel  = {}; // that it is not, and that it is
	bool                 m_said_fine   = false; // that pictures come with more than 8 bits a colour
	bool                 m_due         = false; // Look has waited for a picture, and Draw has to make it
	bool                 m_decoded     = false; // the frame that is out unpacks a picture
	uint64_t             m_printed     = 0;     // PagesDrawing::Print of what is in m_pages_image

	std::optional<Ray>                                 m_ray;
	HandsWish                                          m_hands_wish = HandsWish::Own;
	HandModels                                         m_hand_models;
	HandsLayer                                         m_hands;
	ControllersNow                                     m_controllers; // of the last Look
	bool                                               m_with_hands = false;
	std::array<XrCompositionLayerProjectionView, 2>    m_views = {};
	XrCompositionLayerProjection                       m_around {};
	std::array<XrCompositionLayerQuad, 7>              m_quads = {};
	size_t                                             m_quad  = 0; // so many of them are used
	std::vector<const XrCompositionLayerBaseHeader*>   m_layers;
};

bool HeadsetVulkan::Begin(SDL_Window* /*window*/, PlayerFeed& feed, Error& error) {
	if (std::exchange(m_rests, false) && m_feed == &feed && StartDrawing(error)) {
		return true;
	}
	error.Clear();
	if (m_feed != nullptr) {
		End();
	}
	m_feed = &feed;
	if (Start(error)) {
		return true;
	}
	if (m_waits && m_runtime.IsAway()) {
		error.Clear();
		Lose();
		return true;
	}
	End();
	return false;
}

void HeadsetVulkan::End() {
	Stop();
	m_headset.NewPlayer();
	m_headset.Facts().Finish();
	TellFacts();
	m_runtime.End();
	m_feed    = nullptr;
	m_picture = nullptr;
	m_ray.reset();
	m_undecoded = m_holds = m_is_lost = m_rests = false;
	m_lost_at                         = 0;
}

bool HeadsetVulkan::Start(Error& error) {
	Step("the headset's software");
	if (Find(error) != Found::Yes) {
		return false;
	}
	Step("the graphics card");
	const bool begun = m_gpu.Begin(m_runtime.Wish(), error);
	m_figures.card   = m_gpu.Name();
	Describe(); // also what is there and does not do
	if (!begun) {
		return false;
	}
	Step("a session with the headset");
	if (!m_headset.Begin(m_runtime, m_gpu, error)) {
		return false;
	}
	DescribeRates();
	const auto formats = HeadsetImage::Formats(m_runtime.Calls(), m_headset.Session());
	m_format           = HeadsetImage::FormatOf(formats);
	m_can_test         = std::ranges::find(formats, int64_t {TEST_FORMAT}) != formats.end();
	DescribeDisplay();
	NameColours();
	DescribeColours(formats);
	if (m_format == VK_FORMAT_UNDEFINED) {
		error.Set("Headset unsuited");
		return false;
	}
	m_hands_wish = WishForHands();
	m_hand_models.Begin(m_runtime, m_headset.Session(), m_hands_wish == HandsWish::Own ? HandModels::Wish::Own : HandModels::Wish::Plain);
	m_hdr.Look(m_runtime.Calls(), m_headset.Session(), m_runtime.Has(XR_SONY_SWAPCHAIN_COLOR_SPACE_EXTENSION_NAME), formats);
	m_report != nullptr ? m_report->Line("HDR: %s", m_hdr.Says().c_str()) : void();
	return StartDrawing(error);
}

bool HeadsetVulkan::StartDrawing(Error& error) {
	m_choice.Begin(m_gpu);
	m_figures.looks = m_choice.Looks();
	m_decoder.Begin(m_gpu);
	SetWay();
	m_menu.Begin(m_gpu);
	if (const VkResult r = m_pipes.Begin(m_gpu, m_format); r != VK_SUCCESS) {
		SayResult(error, "No GPU memory", r);
		return false;
	}
	if (m_hdr.Is() && !m_unpacks_ten && m_report != nullptr) {
		m_report->Line("HDR: the graphics card cannot unpack pictures in HDR: a flat title comes in SDR");
	}
	if (m_hdr.Is()) {
		if (const VkResult r = m_pipes.AlsoHdr(m_hdr.Format()); r == VK_ERROR_DEVICE_LOST) {
			SayResult(error, "Graphics card", r);
			return false;
		} else if (r != VK_SUCCESS) {
			m_hdr.NotDrawn();
			m_report != nullptr ? m_report->Line("HDR: %s", m_hdr.Says().c_str()) : void();
		}
	}
	if (m_hands_wish != HandsWish::Off) {
		m_hands.Begin(m_runtime, m_headset.Session(), m_gpu, m_format);
		TellHands();
	}
	const auto eyes = WishForEyes();
	m_most_eighths  = eyes.eighths;
	m_eye_size.Begin(m_most_eighths);
	m_pipes.Sharp(eyes.sharp);
	m_pipes.OfPanel(m_wish.panel);
	m_pipes.Brighter(m_wish.brightness);
	m_pipes.White(m_wish.sdr_white);
	m_undecoded = m_picture != nullptr;
	m_began_at  = NowUs();
	return true;
}

void HeadsetVulkan::Describe() {
	if (m_report == nullptr) {
		return;
	}
	m_report->Line("headset: %s; %ux%u for an eye, %u at most%s%s", m_runtime.Name().c_str(), m_runtime.EyeWidth(), m_runtime.EyeHeight(), m_runtime.MostWidth(),
	               m_runtime.FollowsEyes() ? ", follows the eyes" : "", m_runtime.KnowsWorn() ? ", knows whether it is worn" : "");
	m_report->Line("it has %s", m_runtime.Extensions().c_str());
	m_report->Line("graphics card: %s, %s", m_gpu.Name(), m_gpu.Driver().c_str());
}

void HeadsetVulkan::DescribeRates() {
	if (m_report == nullptr) {
		return;
	}
	std::string rates;
	for (const float rate: m_headset.Rates()) {
		rates += " " + std::to_string(std::lround(rate));
	}
	m_report->Line("rates to choose from:%s", rates.empty() ? " none" : rates.c_str());
}

// Where the headset's software says which colours its display has (XR_FB_color_space). Nothing is set.
void HeadsetVulkan::DescribeDisplay() {
	if (m_report != nullptr && m_runtime.Colours()) {
		m_report->Line("the display's own colours: %d of XrColorSpaceFB", static_cast<int>(*m_runtime.Colours()));
	}
}

// KYTYLINK_COLOURS=709: a headset that asks (XR_FB_color_space) is told that the pictures are made for BT.709's colours, as all of them are. By itself it is told nothing, because none has shown yet
// what it makes of that.
void HeadsetVulkan::NameColours() {
	if (!m_runtime.Colours() || m_runtime.Calls().SetColorSpaceFB == nullptr || ThisSystem::Switch("KYTYLINK_COLOURS") != "709") {
		return;
	}
	const XrResult r = m_runtime.Calls().SetColorSpaceFB(m_headset.Session(), XR_COLOR_SPACE_REC709_FB);
	m_report != nullptr ? m_report->Line("KYTYLINK_COLOURS=709: the pictures are said to have BT.709's colours: %s", XR_SUCCEEDED(r) ? "taken" : m_runtime.Calls().Name(m_runtime.Instance(), r).c_str()) : void();
}

// For whoever reads the report: what the headset's software has, whether this app uses it or not. HDR would have to be in it.
void HeadsetVulkan::DescribeColours(const std::vector<int64_t>& formats) {
	if (m_report == nullptr) {
		return;
	}
	std::string line = "the headset's software offers " + std::to_string(m_runtime.Offers().size()) + ":";
	for (const auto& name: m_runtime.Offers()) {
		if (line.size() + name.size() > MOST_LINE) {
			m_report->Line("%s", line.c_str());
			line = "and";
		}
		line += " " + name;
	}
	m_report->Line("%s", line.c_str());
	line = "kinds of images:";
	for (const int64_t format: formats) {
		line += " " + std::to_string(format);
	}
	m_report->Line("%.300s; used: %d", line.c_str(), static_cast<int>(m_format));
	if (!m_runtime.Has(XR_SONY_SWAPCHAIN_COLOR_SPACE_EXTENSION_NAME)) {
		return;
	}
	for (const VkFormat format: {VK_FORMAT_R8G8B8A8_SRGB, VK_FORMAT_A2B10G10R10_UNORM_PACK32, VK_FORMAT_R16G16B16A16_SFLOAT}) {
		if (std::ranges::find(formats, int64_t {format}) == formats.end()) {
			continue;
		}
		line = "colour spaces of images of kind " + std::to_string(static_cast<int>(format)) + ":";
		for (const auto space: HeadsetImage::Spaces(m_runtime.Calls(), m_headset.Session(), format)) {
			line += " " + std::to_string(static_cast<int>(space));
		}
		m_report->Line("%.300s", line.c_str());
	}
}

// What the headset's software does, as it changes.
void HeadsetVulkan::TellFacts() {
	for (const auto& line: m_headset.Facts().Take()) {
		m_report != nullptr ? m_report->Line("runtime: %s", line.c_str()) : void();
	}
}

void HeadsetVulkan::StopDrawing() {
	if (m_gpu.Device() != VK_NULL_HANDLE) {
		vkDeviceWaitIdle(m_gpu.Device());
	}
	m_pages.End();
	m_pages_picture.Release();
	for (auto* const image: {&m_eyes, &m_flat, &m_menu_image, &m_pages_image, &m_ray_image, &m_dot_image, &m_test_image}) {
		image->Release();
	}
	m_hands.End();
	m_menu.End();
	m_decoder.End();
	m_choice.End();
	m_pipes.End();
	m_holds = m_due = m_decoded = m_shows_title = m_menu_due = false;
	m_menu_size                                              = {};
	m_printed                                                = 0;
}

void HeadsetVulkan::Stop() {
	StopDrawing();
	m_hand_models.End();
	m_headset.End();
	TellFacts();
	m_gpu.End();
	m_hdr                 = {}; // (as long as a session lasts it stays, and so does what the headset has refused)
	m_figures.hdr_refused = false;
}

bool HeadsetVulkan::Rest(bool& worn) {
	worn = false;
	if (m_feed == nullptr || m_is_lost) {
		return false;
	}
	if (!std::exchange(m_rests, true)) {
		if (m_due && m_headset.BeginPicture()) { // what was waited for has to be ended
			m_headset.EndPicture({});
		}
		StopDrawing();
		m_picture   = nullptr; // the feed gives it to another screen now
		m_undecoded = false;
	}
	// The software goes on asking for pictures, with some headsets also while nobody wears them. It gets empty ones.
	auto state = m_headset.Listen();
	if (state == Headset::State::Runs) {
		m_headset.Pace(0, false);
		const bool goes_on = m_headset.Wait() && (!m_headset.BeginPicture() || m_headset.EndPicture({}));
		state              = goes_on ? state : Headset::State::Lost;
	}
	ControllersNow nobodys;
	worn = m_headset.Read(nobodys).worn;
	TellFacts();
	return state != Headset::State::Over && state != Headset::State::Lost;
}

// The headset, its software or the graphics card. All of it is made anew, and what the feed still has is shown again.
void HeadsetVulkan::Lose() {
	Stop();
	if (!m_runtime.IsAway()) {
		m_runtime.End();
	}
	const uint64_t now = NowUs();
	const bool     new_loss = !m_is_lost && now - m_began_at > PATIENCE; // it had been there for long, if perhaps nobody wore it
	m_is_lost               = true;
	m_lost_at               = m_lost_at == 0 || new_loss ? now : m_lost_at;
	m_try_at                = now + SECOND_US;
}

bool HeadsetVulkan::StartAgain(Error& error) {
	const uint64_t now = NowUs();
	if (now < m_try_at) {
		return true;
	}
	Error why;
	why.Set("Headset lost");
	if (Start(why)) {
		m_is_lost = false;
		m_figures.lost += m_waits && m_figures.frames == 0 ? 0 : 1;
		m_feed->TakeOverlayAgain();
		return true;
	}
	const bool waits = m_waits && m_figures.frames == 0 && m_runtime.IsAway();
	Lose();
	if (!waits && now - m_lost_at > PATIENCE) {
		error = why;
		return false;
	}
	return true;
}

bool HeadsetVulkan::Look(HeadsetLook& look, Error& error) {
	look = {};
	if (m_feed == nullptr) {
		error.Set("No headset");
		return false;
	}
	if (m_due) { // Draw was not called, and what was waited for has to be ended
		m_due = false;
		if (m_headset.BeginPicture()) {
			m_headset.EndPicture({});
		}
	}
	if (m_is_lost && !StartAgain(error)) {
		return false;
	}
	Headset::State state = m_is_lost ? Headset::State::Lost : m_headset.Listen();
	if (state == Headset::State::Runs && !m_headset.Wait()) {
		state = Headset::State::Lost;
	}
	m_figures.rate      = m_headset.Rate();
	m_figures.said_rate = m_headset.SaidRate();
	if (const auto news = m_headset.TakeRateNews(); m_report != nullptr && !news.empty()) {
		m_report->Line("the headset's rate: %s", news.c_str());
	}
	for (const auto& news: m_headset.Hands().TakeNews()) {
		m_report != nullptr ? m_report->Line("controllers: %s", news.c_str()) : void();
	}
	look.over = state == Headset::State::Over;
	m_due     = state == Headset::State::Runs;
	if (state == Headset::State::Lost && !m_is_lost) {
		Lose();
	}
	look.lost     = m_is_lost;
	look.state    = m_headset.Read(look.controllers);
	look.covered  = m_headset.Covered(look.state.worn, NowUs());
	m_controllers = look.controllers;
	look.figures  = m_figures_place.Take(look.controllers) ? std::optional(m_figures_place.Places()) : std::nullopt;
	TellFacts();
	if (!m_due) {
		m_sleeper.Until(NowUs() + REST_US);
		return true;
	}
	look.focused   = m_headset.Focused();
	look.recentred = m_headset.TakeRecentred();
	return true;
}

void HeadsetVulkan::Set(const ScreenWish& wish) {
	if (!std::exchange(m_said_panel[wish.panel ? 1 : 0], true) && m_report != nullptr) {
		m_report->Line(wish.panel ? "a title's pictures are read by gamma 2.2, and the eyes of a VR title in the PS VR2's colours" : "a title's pictures are read as sRGB");
	}
	if (wish.brightness != m_wish.brightness || wish.hdr != m_wish.hdr || wish.panel != m_wish.panel || wish.sdr_white != m_wish.sdr_white) {
		m_pipes.Brighter(wish.brightness);
		m_pipes.White(wish.sdr_white);
		m_pipes.OfPanel(wish.panel);
		m_undecoded = m_picture != nullptr; // the one that is seen now, too: the title may stand still
	}
	m_wish = wish;
}

void HeadsetVulkan::Shake(const std::array<float, 2>& strengths) {
	if (m_due) {
		m_headset.Hands().Shake(strengths, NowUs());
	}
}

float HeadsetVulkan::EyeAcross(float tangent) const {
	const auto& lenses = m_headset.Glasses();
	return lenses.out + lenses.in > 0.1f ? static_cast<float>(m_runtime.EyeWidth()) * tangent / (lenses.out + lenses.in) : 0.0f;
}

PlayerCan HeadsetVulkan::Can() {
	PlayerCan can;
	can.two_eyes = true;
	can.room     = m_headset.Room();
	can.fine     = WantsFine() && m_unpacks_ten;
	can.hdr      = m_hdr.Is() && m_unpacks_ten; // a flat title that is HDR then comes so. (How bright the display goes it does not say: can.light stays empty)
	can.rate     = m_headset.MostRate() != 0 ? m_headset.MostRate() : m_headset.Rate() != 0 ? m_headset.Rate() : ANY_RATE;
	if (!m_runtime.Is()) {
		return can;
	}
	// Half as much again as the headset has: eyes that are squeezed at their edges have more in the middle than an even picture of that size.
	can.eyes_width  = std::min(m_runtime.EyeWidth() * 3 / 2, MOST_EYE) * 2;
	can.eyes_height = std::min(m_runtime.EyeHeight() * 3 / 2, MOST_EYE);
	// The flat picture: of the usual sizes the first that has about as many pixels as the headset has for it.
	const float across = EyeAcross(VIEW);
	can.width          = 1920;
	can.height         = 1080;
	for (const auto& size: PICTURE_SIZES) {
		if (size.width >= 1920 && across > 0) {
			can.width  = size.width;
			can.height = size.height;
			if (static_cast<float>(size.width) * 1.15f >= across) {
				break;
			}
		}
	}
	return can;
}

PictureSize HeadsetVulkan::PagesSize() const {
	const float across = EyeAcross(VIEW);
	return across >= 1920 ? PictureSize {1920, 1080} : across >= 1600 ? PictureSize {1600, 900} : PictureSize {1280, 720};
}

Plane HeadsetVulkan::PagesPlane() const {
	const float away = AllAround() ? ROOM_AWAY_M : NEAR_AWAY_M;
	return {.centre = {{0, 0, 0, 1}, {0, 0, -away}}, .width = VIEW * away, .height = VIEW * away * 9 / 16};
}

// Of this size, and the next one of its images ours. False: not in this frame.
bool HeadsetVulkan::Ready(HeadsetImage& image, uint32_t width, uint32_t height, uint32_t layers) {
	const uint32_t most_width  = m_runtime.MostWidth();
	const uint32_t most_height = m_runtime.MostHeight();
	XrResult       r           = image.Fit(m_runtime.Calls(), m_headset.Session(), m_gpu, m_format, std::min(width, most_width), std::min(height, most_height), layers);
	return XR_SUCCEEDED(r) && image.Take(r);
}

// The same for the title's picture, which goes out in HDR where the headset and the player want it.
bool HeadsetVulkan::ReadyTitle(HeadsetImage& image, uint32_t width, uint32_t height, uint32_t layers) {
	const uint64_t now = NowUs();
	if (!m_hdr.Is() || !m_wish.hdr || m_hdr.Rests(now)) {
		return Ready(image, width, height, layers);
	}
	XrResult r = image.Fit(m_runtime.Calls(), m_headset.Session(), m_gpu, m_hdr.Format(), std::min(width, m_runtime.MostWidth()), std::min(height, m_runtime.MostHeight()), layers, HdrWay::SPACE);
	if (XR_SUCCEEDED(r)) {
		m_hdr.Worked();
		TellLight(image);
		return image.Take(r);
	}
	if (r == XR_ERROR_SESSION_LOST || r == XR_ERROR_INSTANCE_LOST || (r == XR_ERROR_OUT_OF_MEMORY && layers == 2 && m_most_eighths > EyeSize::OWN)) {
		return false; // (that is not about HDR; smaller images are tried first)
	}
	m_hdr.Failed(r, m_runtime.Calls().Name(m_runtime.Instance(), r), now);
	m_figures.hdr_refused = m_hdr.Refused();
	m_report != nullptr ? m_report->Line("HDR: %s", m_hdr.Says().c_str()) : void();
	return Ready(image, width, height, layers);
}

void HeadsetVulkan::TellLight(HeadsetImage& image) const {
	const auto& f = m_picture->facts;
	if (f.colour != Colour::Hdr10) {
		image.Tell(NitsOf(f.flat_width == 0, m_wish.brightness), 0, 0);
	} else if (m_wish.title_light) {
		image.Tell(m_wish.title_light->Peak(), m_wish.title_light->Frame(), m_wish.title_light->Least());
	} else {
		image.Tell(0, 0, 0); // it is not known, and what was said of another picture does not count for this one
	}
}

// The images are made once, in the largest size that they may get, and as much of them is used as there is time for: another size then costs nothing.
bool HeadsetVulkan::ReadyEyes() {
	const auto width  = [this](uint32_t eighths) { return std::min({m_runtime.EyeWidth() * eighths / EyeSize::OWN, m_runtime.MostWidth(), MOST_EYE}) & EVEN_EYE; };
	const auto height = [this](uint32_t eighths) { return std::min({m_runtime.EyeHeight() * eighths / EyeSize::OWN, m_runtime.MostHeight(), MOST_EYE}) & EVEN_EYE; };
	const auto finest = [](float pixels) { return (static_cast<uint32_t>(pixels) + ~EVEN_EYE) & EVEN_EYE; };
	if (!ReadyTitle(m_eyes, width(m_most_eighths), height(m_most_eighths), 2)) {
		if (m_eyes.Width() == 0 && m_most_eighths > EyeSize::OWN) { // there are none: smaller ones may still have room
			m_most_eighths = EyeSize::OWN;
			m_eye_size.Begin(EyeSize::OWN);
			m_report != nullptr ? m_report->Line("no room for larger images of the eyes") : void();
		}
		return false;
	}
	// More than the title's picture has where it is finest shows nothing more, and less than its runtime wants would be made larger there without our filter.
	const uint32_t now = m_eye_size.Eighths();
	m_eyes.Use(std::max(std::min(width(now), finest(m_pipes.FinestWidth())), width(EyeSize::OWN)), std::max(std::min(height(now), finest(m_pipes.FinestHeight())), height(EyeSize::OWN)));
	return true;
}

// Its image has light as it is, finer than a screen's numbers and with room above them: only so can be seen what becomes of that.
bool HeadsetVulkan::ReadyTest() {
	std::string why;
	if (!m_can_test) {
		why = "the headset takes no images of kind " + std::to_string(static_cast<int>(TEST_FORMAT));
	} else if (const VkResult drawn = m_pipes.ForTest(TEST_FORMAT); drawn != VK_SUCCESS) {
		why = "the graphics card does not draw into images of kind " + std::to_string(static_cast<int>(TEST_FORMAT)) + " (" + std::to_string(static_cast<int>(drawn)) + ")";
	} else if (XrResult r = m_test_image.Fit(m_runtime.Calls(), m_headset.Session(), m_gpu, TEST_FORMAT, 1280, 720); XR_FAILED(r)) {
		why = "the headset gave no image for it (" + m_runtime.Calls().Name(m_runtime.Instance(), r) + ")";
	} else {
		return m_test_image.Take(r);
	}
	m_test_until = NowUs();
	m_report != nullptr ? m_report->Line("no picture test: %s", why.c_str()) : void();
	return false;
}

void HeadsetVulkan::FollowTime() {
	const uint32_t refresh = static_cast<uint32_t>(SECOND_US * 1000 / std::max(m_headset.Rate(), 1000u));
	const uint32_t before  = m_eye_size.Eighths();
	const auto [unpack_us, draw_us] = m_pretend_took.value_or(std::pair(m_figures.decode_us, m_figures.draw_us));
	if (m_eye_size.Took(unpack_us, draw_us, refresh, NowUs()) && m_report != nullptr) {
		const auto ms = [](uint32_t us) { return static_cast<double>(us) / 1000; };
		m_report->Line("the eyes are drawn at %u %% of the headset's size and not at %u: at that one it took %.2f ms to unpack and %.2f to draw, of %.2f", m_eye_size.Eighths() * 100 / EyeSize::OWN,
		               before * 100 / EyeSize::OWN, ms(m_eye_size.UnpackUs()), ms(m_eye_size.DrawUs()), ms(refresh));
	}
}

VkResult HeadsetVulkan::TakeTitle() {
	const uint64_t now = NowUs();
	if (const auto* next = m_feed->TakePicture(now, now + SECOND_US * 1000 / std::max(m_headset.Rate(), 1000u)); next != nullptr) {
		m_picture   = next;
		m_undecoded = true;
	}
	if (!m_undecoded) {
		return VK_SUCCESS;
	}
	const auto& f = m_picture->facts;
	if (f.flat_width == 0 && f.eye_width == 0) { // there is nothing to show: black
		m_undecoded           = false;
		m_holds               = false;
		m_figures.refused_now = 0;
		return VK_SUCCESS;
	}
	VkResult r = VK_SUCCESS;
	switch (m_decoder.Prepare(*m_picture, r)) {
		case PictureDecoder::Got::Failed: return r;
		case PictureDecoder::Got::Refused:
			m_figures.Refuse(f, m_decoder.Why());
			m_undecoded = false;
			return VK_SUCCESS;
		case PictureDecoder::Got::Picture: break;
	}
	if ((r = UnlessNoRoom(m_pipes.SetTitle(f, m_picture->tables, m_decoder.Planes()))) != VK_SUCCESS) {
		return r;
	}
	if (f.bits > USUAL_BITS && !std::exchange(m_said_fine, true) && m_report != nullptr) {
		m_report->Line("the title's pictures have %u bits a colour, unpacked with %s", f.bits, m_decoder.Planes()[0].Format() == VK_FORMAT_R16_UNORM ? "16; what the headset's images cannot hold is dithered" : "8");
	}
	m_draws_title = f.flat_width != 0 ? ReadyTitle(m_flat, f.flat_width, f.flat_height, 1)
	                                  : ReadyEyes();
	return VK_SUCCESS;
}

VkResult HeadsetVulkan::TakeMenu() {
	VkResult r = VK_SUCCESS;
	if (m_menu.Take(*m_feed, r)) {
		m_takes_menu = true;
		m_menu_image.IsNew();
	}
	if (r == VK_ERROR_DEVICE_LOST) {
		return r;
	}
	if (!m_menu.Shown()) {
		m_menu_due = false;
		m_menu_image.Release(); // so that nothing of it is seen when the next one comes
		return VK_SUCCESS;
	}
	const PictureSize size = RoomPipes::SizeFor({m_menu.Image().Width(), m_menu.Image().Height()}, EyeAcross(VIEW));
	if (size != std::exchange(m_menu_size, size)) {
		m_menu_image.IsNew();
	}
	m_menu_due = m_menu_image.Lacks();
	if (m_menu_due) {
		m_pipes.SetPicture(RoomPipes::Hanging::Menu, m_menu.Image());
	}
	return VK_SUCCESS;
}

bool HeadsetVulkan::MakeRoomForPages(const ImDrawData& pages) {
	const auto width  = static_cast<uint32_t>(pages.DisplaySize.x * pages.FramebufferScale.x);
	const auto height = static_cast<uint32_t>(pages.DisplaySize.y * pages.FramebufferScale.y);
	if (width == 0 || height == 0 || !m_pages.Prepare(m_gpu, PAGES_FORMAT)) {
		return false;
	}
	if (m_pages_picture.Width() != width || m_pages_picture.Height() != height) {
		if (m_pages_picture.Make(m_gpu, width, height, PAGES_FORMAT, VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_SAMPLED_BIT) != VK_SUCCESS) {
			return false;
		}
		m_pipes.SetPicture(RoomPipes::Hanging::Pages, m_pages_picture);
	}
	return true;
}

// By the screen's numbers and on nothing, as ImGui mixes them: then its colours are multiplied by the alpha that is left.
void HeadsetVulkan::DrawPages(ImDrawData& pages) {
	VkCommandBuffer commands = m_gpu.Commands();
	Barrier(commands, m_pages_picture.Image(), VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL);
	VkRenderingAttachmentInfo onto {VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_INFO};
	onto.imageView   = m_pages_picture.View();
	onto.imageLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
	onto.loadOp      = VK_ATTACHMENT_LOAD_OP_CLEAR;
	onto.storeOp     = VK_ATTACHMENT_STORE_OP_STORE;
	VkRenderingInfo info {VK_STRUCTURE_TYPE_RENDERING_INFO};
	info.renderArea           = {{0, 0}, {m_pages_picture.Width(), m_pages_picture.Height()}};
	info.layerCount           = 1;
	info.colorAttachmentCount = 1;
	info.pColorAttachments    = &onto;
	vkCmdBeginRendering(commands, &info);
	m_pages.Draw(pages, commands);
	vkCmdEndRendering(commands);
	Barrier(commands, m_pages_picture.Image(), VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
}

void HeadsetVulkan::SetWay() {
	m_unpacks_ten = PictureDecoder::CanHdr(m_gpu, m_choice.Way());
	m_decoder.Set(m_choice.Way());
	m_decoder.Fine(WantsFine() && m_unpacks_ten);
}

// While no title is shown.
VkResult HeadsetVulkan::LookAtCard() {
	const VkResult r = m_choice.Look();
	if (r == VK_SUCCESS && !m_choice.Looks()) {
		SetWay();
		m_undecoded = m_picture != nullptr;
	}
	return r;
}

// The controllers, as they are to be seen in this picture. True: there is something to be drawn for them.
bool HeadsetVulkan::ReadyHands(VkResult& result) {
	if (m_hands_wish == HandsWish::Off || !m_hands.Works()) {
		return false;
	}
	if (m_headset.TakeOtherHands()) {
		m_hand_models.Others();
	}
	HandsLayer::View view {.eye_width = m_runtime.EyeWidth(), .page = PagesPlane()};
	const bool       seen = m_headset.Focused() && m_headset.EyesFromSeat(view.eyes); // (the headset's own menu brings its own hands)
	m_hand_models.Follow(m_controllers, m_headset.Seat(), m_headset.Time(), NowUs());
	const bool draws = m_hands.Prepare(seen ? m_hand_models.All() : std::span<const HandModels::Placed>(), view, result);
	TellHands();
	return draws;
}

void HeadsetVulkan::TellHands() {
	auto news = m_hand_models.TakeNews();
	if (auto more = m_hands.TakeNews(); !more.empty()) {
		news.push_back(std::move(more));
	}
	for (const auto& line: news) {
		m_report != nullptr ? m_report->Line("controllers: %s", line.c_str()) : void();
	}
}

// It begins at a controller that is seen, or that is only out of view. While that one's model is on its way, or nobody knows where it is, there is no beam either.
bool HeadsetVulkan::ShowsRay() const {
	return m_ray && m_ray_image.Shown() && (m_hands_wish == HandsWish::Off || !m_hands.Works() || m_hands.IsReady(m_ray->hand));
}

// In metres. It looks as large everywhere on the page, from wherever the player looks at it.
float HeadsetVulkan::DotWidth(const Ray& ray) const {
	std::array<XrView, 2> eyes  = {};
	const bool            known = m_headset.EyesFromSeat(eyes); // (else they are taken to be at the seat, whence it is all placed)
	const XrVector3f      left  = known ? eyes[0].pose.position : XrVector3f {};
	const XrVector3f      right = known ? eyes[1].pose.position : XrVector3f {};
	const float           away  = std::hypot(ray.to[0] - (left.x + right.x) / 2, ray.to[1] - (left.y + right.y) / 2, ray.to[2] - (left.z + right.z) / 2);
	return DOT_WIDTH * away * (ray.pressed ? DOT_PRESSED : 1);
}

// All that is new, into the headset's images.
VkResult HeadsetVulkan::Fill(bool title, ImDrawData* pages) {
	VkResult r = m_gpu.Finish();
	if (r != VK_SUCCESS || (!title && m_choice.Looks() && (r = LookAtCard()) != VK_SUCCESS)) {
		return r;
	}
	m_figures.looks = m_choice.Looks();
	if (const uint32_t took = m_gpu.TookUs(Gpu::Moment::Decoded, Gpu::Moment::End); took != 0) {
		m_figures.draw_us = took;
	}
	if (m_decoded) {
		m_figures.decode_us = m_gpu.TookUs(Gpu::Moment::Begin, Gpu::Moment::Decoded);
		if (AllAround()) {
			FollowTime();
		}
	}
	m_draws_title = m_takes_menu = m_decoded = false;
	if (title && ((r = TakeTitle()) != VK_SUCCESS || (r = TakeMenu()) != VK_SUCCESS)) {
		return r;
	}
	const bool     menu        = m_menu_due && Ready(m_menu_image, m_menu_size.width, m_menu_size.height);
	const uint64_t print       = pages != nullptr ? PagesDrawing::Print(*pages) : 0;
	const bool     same        = print != 0 && print == m_printed && !m_pages_image.Lacks(); // whoever only looks at a page wants its battery to last
	const bool     has_pages   = pages != nullptr && !same && MakeRoomForPages(*pages);
	if (has_pages && (print == 0 || print != m_printed)) {
		m_pages_image.IsNew();
	}
	const bool     hangs       = has_pages && Ready(m_pages_image, m_pages_picture.Width(), m_pages_picture.Height());
	const bool     rays        = (m_ray && pages != nullptr) || m_figures_place.IsOpen();
	const bool     ray         = rays && m_ray_image.Lacks() && Ready(m_ray_image, RAY_WIDTH, RAY_HEIGHT);
	const bool     dot         = rays && m_dot_image.Lacks() && Ready(m_dot_image, DOT_SIZE, DOT_SIZE);
	const bool     test        = m_wish.picture_test && m_test_until == 0 && ReadyTest();
	const bool     hands       = pages != nullptr && m_with_hands && ReadyHands(r);
	if (r != VK_SUCCESS || (!m_draws_title && !m_takes_menu && !menu && !has_pages && !ray && !dot && !test && !hands)) {
		return r;
	}

	if ((r = m_gpu.BeginFrame()) != VK_SUCCESS) {
		return r;
	}
	m_gpu.Mark(Gpu::Moment::Begin);
	bool shows = false;
	if (m_draws_title) {
		m_undecoded = false;
		m_decoded   = true;
		shows       = m_decoder.Record() == PictureDecoder::Got::Picture;
		if (shows) {
			m_figures.refused_now = 0;
		} else {
			m_figures.Refuse(m_picture->facts, m_decoder.Why());
		}
	}
	m_gpu.Mark(Gpu::Moment::Decoded);
	HeadsetImage& to = m_draws_title && m_picture->facts.flat_width != 0 ? m_flat : m_eyes;
	if (shows) {
		m_pipes.DrawTitle(to);
	}
	m_menu.Record();
	if (menu) {
		m_pipes.DrawPicture(RoomPipes::Hanging::Menu, m_menu.Image(), m_menu_image);
	}
	if (has_pages) { // also when they cannot be seen now: ImGui brings its textures along with them
		DrawPages(*pages);
	}
	if (hangs) {
		m_pipes.DrawPicture(RoomPipes::Hanging::Pages, m_pages_picture, m_pages_image);
	}
	if (ray) {
		m_pipes.DrawRay(m_ray_image);
	}
	if (dot) {
		m_pipes.DrawDot(m_dot_image);
	}
	if (test) {
		m_pipes.DrawTest(m_test_image);
	}
	if (hands) {
		m_hands.Record(m_gpu.Commands());
	}
	m_gpu.Mark(Gpu::Moment::End);
	r = m_gpu.Submit(VK_NULL_HANDLE, VK_NULL_HANDLE);

	// What was drawn into is given to the runtime. An image that was taken and could not be drawn into stays ours for the next picture.
	if (shows && XR_SUCCEEDED(to.Give())) {
		m_held  = m_picture->facts;
		if (to.Layers() == 2) {
			m_figures.eyes_width  = to.UsedWidth();
			m_figures.eyes_height = to.UsedHeight();
		}
		m_holds = true;
		m_figures.hdr = to.IsHdr() && m_held.colour == Colour::Hdr10; // (a VR title's eyes, or an SDR title, are no HDR, however bright the image can go)
		if (const bool hdr = to.IsHdr(); hdr != std::exchange(m_in_hdr, hdr) && m_report != nullptr) {
			m_report->Line(hdr ? "HDR: the title is shown in it; the brightest of a VR title is put at %.0f nits. How bright the display goes no headset says" : "HDR: the title is shown without it",
			               static_cast<double>(NitsOf(true, m_wish.brightness)));
		}
		m_figures.pictures++;
		m_figures.holes += m_picture->missing != 0 ? 1 : 0;
		if (r == VK_SUCCESS) {
			m_feed->Shown(m_picture->number, NowUs());
		}
	}
	if (menu && XR_SUCCEEDED(m_menu_image.Give())) {
		m_menu_due   = m_menu_image.Lacks();
		m_menu_shown = MenuNow();
	}
	if (hangs) {
		m_printed = XR_SUCCEEDED(m_pages_image.Give()) ? print : 0;
	}
	if (ray) {
		m_ray_image.Give();
	}
	if (dot) {
		m_dot_image.Give();
	}
	if (hands) {
		m_hands.Give();
	}
	if (test && XR_SUCCEEDED(m_test_image.Give())) {
		m_test_until = NowUs() + TEST_US;
		m_report != nullptr ? m_report->Line("the picture test is seen, in images of kind %d", static_cast<int>(TEST_FORMAT)) : void();
	}
	return r != VK_SUCCESS ? r : UnlessNoRoom(PagesDrawing::Result());
}

XrCompositionLayerQuad HeadsetVulkan::Hang(const HeadsetImage& image, const Pose& where, float width, float height, bool clear) const {
	XrCompositionLayerQuad quad {XR_TYPE_COMPOSITION_LAYER_QUAD};
	quad.layerFlags    = clear ? XR_COMPOSITION_LAYER_BLEND_TEXTURE_SOURCE_ALPHA_BIT : 0; // its colours are multiplied by it already
	quad.space         = m_headset.Seat();
	quad.eyeVisibility = XR_EYE_VISIBILITY_BOTH;
	quad.subImage      = image.What();
	quad.pose          = ToXr(where);
	quad.size          = {width, height};
	return quad;
}

void HeadsetVulkan::Add(const XrCompositionLayerQuad& quad) {
	m_quads[m_quad] = quad;
	m_layers.push_back(reinterpret_cast<const XrCompositionLayerBaseHeader*>(&m_quads[m_quad++]));
}

std::optional<OverlayPlace::Look> HeadsetVulkan::HeadLook() const {
	std::array<XrView, 2> eyes = {};
	if (!m_headset.EyesFromSeat(eyes)) {
		return std::nullopt;
	}
	OverlayPlace::Look look {.along = {}};
	for (const auto& eye: eyes) { // (each display may be turned outwards: between them is straight ahead)
		const Pose    pose  = FromXr(eye.pose);
		const Vector3 ahead = Turned(pose.orientation, {0, 0, -1});
		for (size_t i = 0; i < 3; i++) {
			look.from[i] += pose.position[i] / 2;
			look.along[i] += ahead[i];
		}
	}
	const float length = std::hypot(look.along[0], look.along[1], look.along[2]);
	if (length <= 0) {
		return std::nullopt;
	}
	for (float& v: look.along) {
		v /= length;
	}
	return look;
}

// The middle of the figures at an edge or a corner: of the flat picture, or of what the player sees of a title that is all around.
Vector3 HeadsetVulkan::InView(const Plane& plane, OverlayAt at, float width, float height) const {
	float side = plane.width / 2 * EDGE_FLAT, up = plane.height / 2 * EDGE_FLAT, down = up;
	if (AllAround()) {
		side = EDGE_SIDE;
		up   = EDGE_UP;
		down = EDGE_DOWN;
		std::array<XrView, 2> eyes = {};
		if (m_headset.EyesFromSeat(eyes)) {
			for (const auto& eye: eyes) {
				const auto& f = eye.fov;
				side          = std::min({side, -std::tan(f.angleLeft) * EDGE_OF_VIEW, std::tan(f.angleRight) * EDGE_OF_VIEW});
				up            = std::min(up, std::tan(f.angleUp) * EDGE_OF_VIEW);
				down          = std::min(down, -std::tan(f.angleDown) * EDGE_OF_VIEW);
			}
		}
		const float away = -plane.centre.position[2];
		side *= away;
		up *= away;
		down *= away;
	}
	const bool  left = at == OverlayAt::TopLeft || at == OverlayAt::BottomLeft, right = at == OverlayAt::TopRight || at == OverlayAt::BottomRight;
	const bool  low  = at == OverlayAt::BottomLeft || at == OverlayAt::BottomCenter || at == OverlayAt::BottomRight;
	const float x    = std::max(side - width / 2, 0.0f); // (one that is larger than that is in the middle)
	const auto& c    = plane.centre.position;
	return {c[0] + (left ? -x : right ? x : 0), c[1] + (low ? height / 2 - down : up - height / 2), c[2]};
}

// The emulator's menu, and its performance figures where the player wants them. Both are in one image.
void HeadsetVulkan::HangMenu(const Plane& plane, bool pages) {
	if (!m_menu_due) { // (where the figures are can change alone)
		m_menu_shown = MenuNow();
	}
	const auto& [a, open, across, down] = m_menu_shown;
	if (across <= 0 || a.width == 0) {
		m_figures_place.Nothing();
	}
	if (across <= 0) {
		return;
	}
	if (a.width == 0) {
		Add(Hang(m_menu_image, plane.centre, plane.width, plane.width * down / across, true));
		return;
	}
	const float metres = plane.width / across; // a pixel's
	const auto  add_menu = [&] {
		const float high = static_cast<float>(a.y) * metres;
		auto        menu = Hang(m_menu_image, plane.centre, plane.width, high, true);
		menu.subImage    = m_menu_image.Part(0, 0, 1, static_cast<float>(a.y) / down);
		Add(menu);
	};
	const auto& now   = m_figures_place.Step(a, open && !pages, m_controllers, HeadLook()); // (over the pages the hands are for those)
	const float shape = static_cast<float>(a.height) / static_cast<float>(a.width);
	if (a.y != 0 && now.is != OverlayPlace::Is::InView) {
		add_menu();
	}
	if (now.is == OverlayPlace::Is::Hidden) {
		return;
	}
	auto figures = Hang(m_menu_image, now.at, now.width_m, now.width_m * shape, true);
	if (now.is == OverlayPlace::Is::AtHand) {
		figures.space = m_headset.Hands().Grip(now.hand); // (the runtime knows where that is when the picture is seen)
	} else { // a hand that is not there: as large as the menu's letters
		const float away  = -plane.centre.position[2];
		const float width = !IsOnArm(a.at) && a.width_mm != 0 ? static_cast<float>(a.width_mm) / 1000 * away / FIGURES_AWAY_M : static_cast<float>(a.width) * metres;
		const auto  at    = InView(plane, IsOnArm(a.at) ? OverlayAt::TopCenter : a.at, width, width * shape);
		figures.pose      = ToXr({plane.centre.orientation, at});
		figures.size      = {width, width * shape};
	}
	figures.subImage = m_menu_image.Part(static_cast<float>(a.x) / across, static_cast<float>(a.y) / down, static_cast<float>(a.x + a.width) / across, static_cast<float>(a.y + a.height) / down);
	Add(figures);
	if (a.y != 0 && now.is == OverlayPlace::Is::InView) {
		add_menu(); // over them
	}
	if (now.ray && m_ray_image.Shown()) {
		HangRay(*now.ray, now.from_seat.orientation);
	}
}

void HeadsetVulkan::HangRay(const Ray& ray, const std::array<float, 4>& page) {
	float      length = 0;
	const Pose where  = Along(ray.from, ray.to, {}, length);
	if (length <= 0) {
		return;
	}
	Add(Hang(m_ray_image, where, RAY_WIDTH_M, length, true));
	if (ray.meets && m_dot_image.Shown()) {
		const float width = DotWidth(ray);
		Add(Hang(m_dot_image, {page, ray.to}, width, width, true));
	}
}

// The layers of this picture, from the farthest to the nearest.
void HeadsetVulkan::Compose(bool title, bool pages) {
	const auto hang = [&](const HeadsetImage& image, const Pose& where, float width, float height, bool clear) { Add(Hang(image, where, width, height, clear)); };
	const auto shape = [](const HeadsetImage& image) { return static_cast<float>(image.Height()) / static_cast<float>(image.Width()); };
	m_layers.clear();
	m_quad        = 0;
	m_shows_title = title && m_holds;
	m_shows_title = m_shows_title && (AllAround() ? m_eyes : m_flat).Shown(); // (one of another size begins without a picture)
	if (m_shows_title && !AllAround()) {
		hang(m_flat, {{0, 0, 0, 1}, {0, 0, -FLAT_AWAY_M}}, FLAT_WIDTH_M, FLAT_WIDTH_M * static_cast<float>(m_held.flat_height) / static_cast<float>(m_held.flat_width), false);
	} else if (m_shows_title) {
		std::array<XrPosef, 2> poses;
		std::array<XrFovf, 2>  views;
		m_around       = {XR_TYPE_COMPOSITION_LAYER_PROJECTION};
		m_around.space = m_headset.PlaceEyes(m_held.headset_state, m_held.head, m_held.lenses.value_or(Lenses {}), poses, views);
		for (uint32_t i = 0; i < 2; i++) {
			m_views[i] = {XR_TYPE_COMPOSITION_LAYER_PROJECTION_VIEW, nullptr, poses[i], views[i], m_eyes.What(i)};
		}
		m_around.viewCount = 2;
		m_around.views     = m_views.data();
		m_layers.push_back(reinterpret_cast<const XrCompositionLayerBaseHeader*>(&m_around));
	}
	const Plane plane = PagesPlane();
	if (title && m_menu.Shown() && m_menu_image.Shown()) { // also without a picture of the title
		HangMenu(plane, pages);
	} else {
		m_figures_place.Nothing();
	}
	if (pages && m_pages_image.Shown()) {
		hang(m_pages_image, plane.centre, plane.width, plane.width * shape(m_pages_image), true);
		if (ShowsRay()) {
			HangRay(*m_ray, plane.centre.orientation);
		}
		if (m_with_hands) {
			std::ranges::copy(m_hands.Layers(m_headset.Seat()), std::back_inserter(m_layers));
		}
	}
	if (m_test_image.Shown() && NowUs() < m_test_until) {
		hang(m_test_image, {{0, 0, 0, 1}, {0, 0, -1}}, 1, 9.0f / 16, false);
	}
}

bool HeadsetVulkan::Draw(bool title, ImDrawData* pages, Error& error) {
	if (m_feed == nullptr) {
		error.Set("No headset");
		return false;
	}
	if (!std::exchange(m_due, false)) { // nobody wears it
		if (pages != nullptr) {
			m_pages.KeepUp(*pages);
		}
		return true;
	}
	if (!m_headset.BeginPicture()) {
		Lose();
		return true;
	}
	VkResult r = VK_SUCCESS;
	m_layers.clear();
	if (m_headset.Shows()) {
		r = Fill(title, pages);
		if (r == VK_SUCCESS) {
			Compose(title, pages != nullptr);
		}
	} else if (pages != nullptr) {
		m_pages.KeepUp(*pages);
	}
	const bool goes_on = m_headset.EndPicture(m_layers);
	m_figures.frames += m_headset.Shows() ? 1 : 0;
	m_figures.missed = m_headset.Missed();
	if (r != VK_SUCCESS && r != VK_ERROR_DEVICE_LOST) {
		SayResult(error, "Drawing failed", r);
		return false;
	}
	if (r == VK_ERROR_DEVICE_LOST || !goes_on) {
		Lose();
	} else if (m_headset.Shows()) {
		m_lost_at = 0;
	}
	return true;
}

} // namespace

std::unique_ptr<HeadsetScreen> MakeHeadsetScreen(PFN_xrGetInstanceProcAddr way) {
	return std::make_unique<HeadsetVulkan>(way);
}

} // namespace KytyLink
