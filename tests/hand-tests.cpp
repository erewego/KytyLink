// The controllers beside the pages in a headset that is not there: where each eye sees them, by either way in which a headset gives their models, what is seen when there is none, and when nothing
// of them may be seen or asked for. The models are made by the test (made-up-model.h). And the gyro that one of them is for a flat title.
//
// Without a graphics card that can show it is skipped (77).
#include "app/headset/controllerPad.h"
#include "app/headset/handMotion.h"
#include "app/headset/handModels.h"
#include "app/headset/headsetScreen.h"
#include "app/player/player.h"
#include "app/report/reportFile.h"
#include "transport/sleeper.h"

#include "made-up-headset.h"
#include "made-up-model.h"
#include "made-up-parts.h"
#include "made-up-video.h"
#include "own-name.h"
#include "pads-check.h"
#include "some-of-them.h"

#include <SDL3/SDL.h>
#include <imgui.h>

#include <array>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <functional>
#include <sstream>
#include <string>
#include <utility>
#include <vector>

using namespace KytyLink;

extern const unsigned char ROBOTO[]; // the pages' letters (cmake/imgui.cmake)
extern const size_t        ROBOTO_BYTES;

namespace {

using Models = MadeUpHeadset::Wish::Models;
using Seen   = MadeUpHeadset::Seen;

constexpr uint64_t             SECOND_US   = 1000000;
constexpr uint32_t             SIDE        = 900; // pixels of what an eye sees
constexpr XrSpaceLocationFlags TRACKED     = XR_SPACE_LOCATION_ORIENTATION_TRACKED_BIT | XR_SPACE_LOCATION_POSITION_TRACKED_BIT;
constexpr XrSpaceLocationFlags PLACED_ONLY = XR_SPACE_LOCATION_ORIENTATION_VALID_BIT | XR_SPACE_LOCATION_POSITION_VALID_BIT;
constexpr ImU32                PAGE        = IM_COL32(24, 28, 44, 255);

const Pose HEAD       = Upright(0, {0, 1.6f, 0});
const Pose LEFT_HAND  = {{0, 0, 0, 1}, {-0.15f, 1.4f, -0.45f}};
const Pose RIGHT_HAND = {{0, 0, 0, 1}, {0.15f, 1.4f, -0.45f}};

MadeUpCoder g_coder;

bool Near(const Vector3& a, const Vector3& b, float off = 1e-3f) {
	return std::hypot(a[0] - b[0], a[1] - b[1], a[2] - b[2]) <= off;
}

Vector3 On(const Pose& pose, const Vector3& at) {
	return Joined(pose, {{0, 0, 0, 1}, at}).position;
}

// The player before a page of one colour, or in a title.
struct Room {
	MadeUpHeadset                  headset;
	MadeUpFeed                     feed;
	std::filesystem::path          folder = OwnName("hand-tests-report");
	ReportFile                     report;
	ImGuiContext*                  context = ImGui::CreateContext();
	std::unique_ptr<HeadsetScreen> screen  = MakeHeadsetScreen(MadeUpHeadset::Way());
	ControllerPad                  pad {4};
	MadeUpPadsLink                 link; // nobody is there until a test connects it
	HeadsetLook                    look;
	Error                          error;
	bool                           begun = false;
	ImU32                          colour = PAGE;

	explicit Room(const MadeUpHeadset::Wish& wish): headset(wish) {
		std::filesystem::create_directories(folder);
		CHECK(report.Open(folder));
		ImGui::SetCurrentContext(context);
		ImGui::GetIO().IniFilename = nullptr;
		ImFontConfig config;
		config.FontDataOwnedByAtlas = false;
		ImGui::GetIO().Fonts->AddFontFromMemoryTTF(const_cast<unsigned char*>(ROBOTO), static_cast<int>(ROBOTO_BYTES), 20, &config);
		ReadyForPages(*context);
		headset.Head(HEAD);
		headset.Hold(LEFT, LEFT_HAND);
		headset.Hold(RIGHT, RIGHT_HAND);
		screen->Use(&report, {});
		begun = screen->Begin(nullptr, feed, error);
		CHECK(begun);
	}
	~Room() {
		Told();
		ImGui::DestroyContext(context);
		CHECK(headset.Broken().empty());
	}
	// It ends, and this is what the report has of the controllers.
	std::string Told() {
		if (!std::exchange(begun, false)) {
			return {};
		}
		screen->End();
		const auto file = report.File();
		report.Close();
		std::ifstream in(file);
		std::string   said;
		for (std::string line; std::getline(in, line);) {
			if (const auto at = line.find("controllers: "); at != std::string::npos) {
				said += line.substr(at) + "\n";
			}
		}
		in.close();
		std::filesystem::remove_all(folder);
		std::printf("%s", said.c_str());
		return said;
	}

	bool Step(bool pages = true, bool title = false, bool hands = true) {
		if (!screen->Look(look, error)) {
			return false;
		}
		std::vector<PageEvent> events;
		pad.Take(look.controllers, look.focused, screen->PagesPlane(), NowUs(), events);
		pad.Serve(link);
		screen->Show(pages ? pad.Pointing() : std::nullopt, pages && hands);
		ImGui::SetCurrentContext(context);
		ImGui::GetIO().DisplaySize = {1280, 720};
		ImGui::GetIO().DeltaTime   = 0.016f;
		ImGui::NewFrame();
		ImGui::GetBackgroundDrawList()->AddRectFilled({0, 0}, {1280, 720}, colour);
		ImGui::Render();
		return screen->Draw(title, pages ? ImGui::GetDrawData() : nullptr, error);
	}
	void Steps(int count, bool pages = true, bool title = false) {
		for (int i = 0; i < count; i++) {
			CHECK(Step(pages, title));
		}
	}
	bool Until(const std::function<bool()>& is_so, uint64_t most_us = 10 * SECOND_US) {
		for (const uint64_t end = NowUs() + most_us; !is_so();) {
			if (NowUs() > end || !Step()) {
				return false;
			}
		}
		return true;
	}

	// Of the last picture: the controllers are the only layers of their kind that are no larger than this, and the beam's image is 16 wide.
	[[nodiscard]] size_t Hands() const {
		return static_cast<size_t>(std::ranges::count_if(headset.Layers(), [](const auto& l) { return l.around && l.width <= HandsLayer_MOST; }));
	}
	[[nodiscard]] std::optional<Vector3> Beam() const { // where it begins
		for (const auto& layer: headset.Layers()) {
			if (!layer.around && layer.width == 16) {
				return On(layer.pose, {0, -layer.size[1] / 2, 0});
			}
		}
		return std::nullopt;
	}
	[[nodiscard]] std::optional<MadeUpHeadset::Layer> Dot() const { // the only one that is so small
		for (const auto& layer: headset.Layers()) {
			if (!layer.around && layer.width == 32) {
				return layer;
			}
		}
		return std::nullopt;
	}
	// A place of the page in the room, 0 to 1 from its upper left corner.
	[[nodiscard]] Vector3 OnPage(float x, float y) const {
		const auto page = headset.Layers().at(0);
		return On(page.pose, {(x - 0.5f) * page.size[0], (0.5f - y) * page.size[1], 0});
	}
	void Aim(size_t hand, const Vector3& at) {
		const Vector3 from  = hand == LEFT ? LEFT_HAND.position : RIGHT_HAND.position;
		const Vector3 way   = {at[0] - from[0], at[1] - from[1], at[2] - from[2]};
		const float   pitch = std::atan2(way[1], std::hypot(way[0], way[2]));
		headset.Hold(hand, Joined(Upright(std::atan2(-way[0], -way[2]), from), {{std::sin(pitch / 2), 0, 0, std::cos(pitch / 2)}, {}}));
		Steps(3);
	}
	bool UntilHands(size_t count) {
		const bool is = Until([&] { return Hands() == count; }) && (Steps(6), Hands() == count);
		is ? void() : static_cast<void>(std::printf("%zu controllers are seen, not %zu\n", Hands(), count));
		return is;
	}

	static constexpr uint32_t HandsLayer_MOST = 640;
};

// What stands out at a place of the room, as an eye sees it: 'r', 'g', 'b', 'w' for bright without a colour, 'p' for the page or black.
char At(const MadeUpHeadset& headset, const Seen& seen, size_t eye, const Vector3& place) {
	const auto        where = headset.Find(eye, place);
	const auto* const p     = seen.At(where[0], where[1]);
	const int         r = p[0], g = p[1], b = p[2];
	const auto        most = std::max({r, g, b});
	const char        is   = most < 70 ? 'p' : r > g * 3 / 2 && r > b * 3 / 2 ? 'r' : g > r * 3 / 2 && g > b * 3 / 2 ? 'g' : b > r * 3 / 2 && b > g * 5 / 4 ? 'b' : 'w';
	return is;
}

struct Mark {
	Vector3 at;
	char    colour;
};
constexpr std::array<Mark, 3> MARKS = {{{{0, 0, 0}, 'r'}, {{0.05f, 0, 0}, 'g'}, {{0, 0, -0.05f}, 'b'}}}; // MadeUpModel's

// Both eyes see the marks of a model whose origin is there.
bool SeesMarks(Room& room, const Pose& origin) {
	bool all = true;
	for (size_t eye = 0; eye < 2; eye++) {
		const Seen seen = room.headset.See(eye, SIDE, SIDE);
		for (const auto& mark: MARKS) {
			const char is = At(room.headset, seen, eye, On(origin, mark.at));
			if (is != mark.colour) {
				std::printf("eye %zu: the mark %c is seen as %c\n", eye, mark.colour, is);
				all = false;
			}
		}
	}
	return all;
}

const Pose                 TURNED = {{0.2391176f, 0.3696438f, 0.0990458f, 0.8923991f}, {-0.12f, 1.42f, -0.5f}}; // about all axes
const std::vector<uint8_t> MARKED = MadeUpModel::Controller({.as_marks = true});

void PlacedByEither(Models way) {
	// Where the marks are is seen from the grip with XR_FB_render_model, and from the model's own place with the other one.
	const Pose at = way == Models::Moving ? Pose {{0, 0.7071068f, 0, 0.7071068f}, {0.01f, 0.02f, 0.03f}} : Pose {};
	for (const float turned_out: {0.0f, 0.12f}) {
		Room room({.turned_out = turned_out, .models = way});
		room.headset.Model(LEFT, MARKED, at);
		CHECK(room.UntilHands(2) && room.look.controllers.hands[LEFT].sure);
		room.headset.Head({{0.0995037f, 0.0995037f, 0, 0.9900495f}, {0.05f, 1.55f, 0.1f}});
		room.headset.Hold(LEFT, TURNED);
		room.Steps(4);
		CHECK(room.UntilHands(2) && SeesMarks(room, Joined(TURNED, at)));
		// The right one is still the right one: orange, and at its place.
		const Seen seen = room.headset.See(0, SIDE, SIDE);
		CHECK(At(room.headset, seen, 0, On(RIGHT_HAND, {-0.012f, 0.028f, -0.045f})) == 'r');
	}
}
void Moving() {
	PlacedByEither(Models::Moving);
}
void Whole() {
	PlacedByEither(Models::Whole);
}

void Sides() {
	for (const Models way: {Models::Moving, Models::Whole}) {
		{
			Room room({.models = way});
			CHECK(room.UntilHands(2));
			const auto sees = [&](const Pose& hand, char colour) {
				const Seen seen = room.headset.See(1, SIDE, SIDE);
				return At(room.headset, seen, 1, On(hand, {-0.012f, 0.026f, -0.045f})) == colour;
			};
			CHECK(sees(LEFT_HAND, 'b') && sees(RIGHT_HAND, 'r'));
			room.headset.Hold(LEFT, RIGHT_HAND); // crossed arms
			room.headset.Hold(RIGHT, LEFT_HAND);
			room.Steps(3);
			CHECK(sees(LEFT_HAND, 'r') && sees(RIGHT_HAND, 'b'));
		}
		Room other({.models = way}); // and it is known which hand each of them is
		other.headset.Model(LEFT, MadeUpModel::Controller({.left = true, .picture = false}));
		CHECK(other.UntilHands(2));
		std::istringstream lines(other.Told());
		bool               left = false, right = false;
		for (std::string line; std::getline(lines, line);) {
			left  = left || (line.find("left: ") != std::string::npos && line.find(" 0 pictures") != std::string::npos);
			right = right || (line.find("right: ") != std::string::npos && line.find(" 1 pictures") != std::string::npos);
		}
		CHECK(left && right);
	}
}

// The parts that the headset says are moved, and one that is not there.
void Buttons() {
	Room room({.models = Models::Moving});
	room.headset.Head({{-0.4617486f, 0, 0, 0.8870108f}, {0, 1.75f, -0.2f}}); // from above
	const Pose held = {{0.7071068f, 0, 0, 0.7071068f}, RIGHT_HAND.position}; // and its front looks up
	room.headset.Hold(RIGHT, held);
	CHECK(room.UntilHands(2));
	const Vector3 rests = {MadeUpModel::BUTTON_AT[0], MadeUpModel::BUTTON_AT[1], MadeUpModel::BUTTON_AT[2]};
	const Vector3 moved = {0.05f, 0.02f, -0.05f}; // beside the controller, where nothing else is
	const auto    sees  = [&](const Vector3& at) { return At(room.headset, room.headset.See(0, SIDE, SIDE), 0, On(held, at)); };
	CHECK(sees(moved) == 'p' && sees(rests) == 'w');
	room.headset.MovePart(RIGHT, 0, {{0, 0, 0, 1}, moved});
	room.Steps(3);
	CHECK(sees(moved) == 'w');
	room.headset.MovePart(RIGHT, 0, {{0, 0, 0, 1}, moved}, false);
	room.Steps(3);
	CHECK(sees(moved) == 'p');
	room.headset.MovePart(RIGHT, 0, {{NAN, 0, 0, 1}, moved}); // that cannot be: it rests
	room.Steps(3);
	CHECK(sees(moved) == 'p' && sees(rests) == 'w' && room.Hands() == 2);
	room.headset.MovePart(RIGHT, 0, {{0, 0, 0, 1}, {0, 0, -40}}); // nor that
	room.Steps(3);
	CHECK(sees(rests) == 'w' && room.Hands() == 2);
	room.headset.MovePart(RIGHT, 0, {{0, 0, 0, 1}, rests});
	room.Steps(3);
	CHECK(sees(moved) == 'p');
}

// The beam begins at the aim, which is not the grip, and the controller reaches to there.
void Beams() {
	const Pose aim = {{0.0436194f, 0, 0, 0.9990482f}, {0, -0.01f, -0.06f}}; // a little upwards
	for (const Models way: {Models::None, Models::Moving, Models::Whole}) {
		Room room({.models = way, .aim = aim});
		CHECK(room.UntilHands(2) && room.Until([&] { return room.Beam().has_value(); }));
		CHECK(Near(room.Beam().value_or(Vector3 {}), Joined(RIGHT_HAND, aim).position));
		// The controllers are nearer than the beam and its dot, and those than the page.
		const auto layers = room.headset.Layers();
		CHECK(layers.size() == 5 && layers[0].width == 1280 && layers[1].width == 16 && layers[2].width == 32 && layers[3].around && layers[4].around);
		if (way == Models::None) { // the plain one ends there: its tip is seen just behind that point
			const auto tip = On(Joined(RIGHT_HAND, aim), {0, 0.002f, 0.012f});
			CHECK(At(room.headset, room.headset.See(0, SIDE, SIDE), 0, tip) != 'p');
		}
		// The other hand takes the pointer over.
		room.headset.Set("left/input/trigger/value", 1);
		room.Steps(3);
		room.headset.Set("left/input/trigger/value", 0);
		room.Steps(3);
		CHECK(Near(room.Beam().value_or(Vector3 {}), Joined(LEFT_HAND, aim).position) && room.Hands() == 2);
	}
}

// The dot where the beam meets the page: there, on the page and as large to the eyes all over it, for either hand. Beside the page there is the beam alone.
void Dot() {
	const Pose elsewhere = Joined(Upright(0.5f, {0.3f, 1.5f, 0.2f}), {{0.0995037f, 0, 0, 0.9950372f}, {}}); // he has turned away: the page has not
	const auto away    = [](const Pose& head, const Vector3& at) { return std::hypot(at[0] - head.position[0], at[1] - head.position[1], at[2] - head.position[2]); };
	for (const bool turned: {false, true}) {
		Room room({});
		const Pose sits = turned ? Upright(-1.2f, HEAD.position) : HEAD; // as he sits down: the page hangs before him
		room.headset.Head(sits);
		room.Steps(3);
		CHECK(Near(Turned(room.headset.Layers().at(0).pose.orientation, {0, 0, 1}), Turned(sits.orientation, {0, 0, 1})));
		for (const size_t hand: {RIGHT, LEFT}) {
			if (hand == LEFT) { // it takes the pointer over
				room.Aim(LEFT, room.OnPage(0.5f, 0.5f));
				room.headset.Set("left/input/trigger/value", 1);
				room.Steps(3);
				room.headset.Set("left/input/trigger/value", 0);
				room.Steps(3);
			}
			for (const Pose& head: {sits, elsewhere}) {
				room.headset.Head(head);
				for (const auto& [x, y]: std::initializer_list<std::array<float, 2>> {{0.5f, 0.5f}, {0.002f, 0.5f}, {0.998f, 0.5f}, {0.5f, 0.002f}, {0.5f, 0.998f}, {0.998f, 0.998f}}) {
					const auto to = room.OnPage(x, y);
					room.Aim(hand, to);
					const auto dot  = room.Dot();
					const auto page = room.headset.Layers().at(0);
					const bool is   = dot && Near(dot->pose.position, to, 2e-3f) && Near(Turned(dot->pose.orientation, {0, 0, 1}), Turned(page.pose.orientation, {0, 0, 1})) &&
					                Near(Turned(dot->pose.orientation, {0, 1, 0}), Turned(page.pose.orientation, {0, 1, 0})) && dot->size[0] == dot->size[1] &&
					                std::abs(dot->size[0] / away(head, to) - 0.017f) < 2e-4f && room.Beam().has_value();
					is ? void() : static_cast<void>(std::printf("hand %zu, %.3f %.3f: %s\n", hand, static_cast<double>(x), static_cast<double>(y), dot ? "the dot is not as it should be" : "no dot"));
					CHECK(is);
				}
				for (const auto& [x, y]: std::initializer_list<std::array<float, 2>> {{-0.002f, 0.5f}, {1.002f, 0.5f}, {0.5f, -0.002f}, {0.5f, 1.002f}}) { // just beside it
					room.Aim(hand, room.OnPage(x, y));
					CHECK(!room.Dot() && room.Beam().has_value());
				}
			}
		}
		// It is smaller for as long as the trigger is held, and stays where it is.
		const auto to = room.OnPage(0.4f, 0.4f);
		room.Aim(LEFT, to);
		const float width = room.Dot().value_or(MadeUpHeadset::Layer {}).size[0];
		room.headset.Set("left/input/trigger/value", 1);
		room.Steps(3);
		const auto pressed = room.Dot().value_or(MadeUpHeadset::Layer {});
		CHECK(width > 0.03f && std::abs(pressed.size[0] / width - 0.7f) < 1e-3f && Near(pressed.pose.position, to, 2e-3f));
		room.headset.Set("left/input/trigger/value", 0);
		room.Steps(3);
		CHECK(room.Dot().value_or(MadeUpHeadset::Layer {}).size[0] == width);
		// Without the beam there is none.
		room.headset.Hold(LEFT, std::nullopt);
		room.headset.Hold(RIGHT, std::nullopt);
		room.Steps(3);
		CHECK(!room.Dot() && !room.Beam());
	}
}

// White with a dark edge, on a page of any colour; and nothing is drawn for it however it moves.
void DotSeen() {
	SDL_SetEnvironmentVariable(SDL_GetEnvironment(), "KYTYLINK_HANDS", "off", true);
	Room room({});
	for (const ImU32 colour: {PAGE, IM_COL32(236, 238, 244, 255), IM_COL32(200, 60, 40, 255)}) {
		room.colour = colour;
		room.Steps(3);
		const auto to = room.OnPage(0.5f, 0.45f);
		room.Aim(RIGHT, to);
		const auto  dot   = room.Dot().value_or(MadeUpHeadset::Layer {});
		const Seen  seen  = room.headset.See(0, 2700, 2700);
		const auto  light = [&](float across, float up) { // of the dot's radius
			const auto        at = room.headset.Find(0, On(dot.pose, {across * dot.size[0] / 2, up * dot.size[0] / 2, 0}));
			const auto* const p  = seen.At(at[0], at[1]);
			return std::array<int, 3> {p[0], p[1], p[2]};
		};
		const auto page  = light(1.6f, 0);
		const auto white = light(0, 0.1f);
		CHECK(std::min({white[0], white[1], white[2]}) > 240);
		for (const auto& [x, y]: std::initializer_list<std::array<float, 2>> {{0.86f, 0}, {-0.86f, 0}, {0, 0.86f}}) { // (below it is the beam)
			const auto edge = light(x, y);
			CHECK(std::max({edge[0], edge[1], edge[2]}) < 90);
		}
		for (const auto& [x, y]: std::initializer_list<std::array<float, 2>> {{0.95f, 0.95f}, {-0.95f, 0.95f}}) { // and it is round
			CHECK(light(x, y) == page);
		}
	}
	const auto drawn = room.headset.Drawn();
	for (int i = 0; i < 20; i++) {
		room.Aim(RIGHT, room.OnPage(0.3f + 0.02f * static_cast<float>(i), 0.6f));
		CHECK(room.Dot().has_value());
	}
	CHECK(room.headset.Drawn() == drawn);
	room.Steps(2, false);
	CHECK(room.headset.Layers().empty()); // with the pages it goes
	SDL_UnsetEnvironmentVariable(SDL_GetEnvironment(), "KYTYLINK_HANDS");
}

// No models, or none that can be read: the app's own shape at both grips, and one line for each hand.
void Fallback() {
	const auto shows_plain = [](Room& room) {
		const bool is = room.UntilHands(2) && room.Beam().has_value();
		const Seen seen = room.headset.See(0, SIDE, SIDE);
		return is && At(room.headset, seen, 0, On(LEFT_HAND, {0, 0.012f, 0.01f})) != 'p' && At(room.headset, seen, 0, On(RIGHT_HAND, {0, 0.012f, 0.01f})) != 'p';
	};
	const auto count = [](const std::string& in, const std::string& what) {
		size_t n = 0;
		for (size_t at = 0; (at = in.find(what, at)) != std::string::npos; at++) {
			n++;
		}
		return n;
	};
	const std::string PLAIN = ": the headset's own model was asked for, and the app's plain shape is shown: ";
	{
		Room room({});
		CHECK(shows_plain(room));
		room.Steps(20);
		const auto told = room.Told();
		CHECK(count(told, "left" + PLAIN + "the headset's software has no models of its controllers\n") == 1 && count(told, "right" + PLAIN) == 1 && room.headset.ModelCalls() == 0);
	}
	{ // It says that it has them, and does not start with them.
		Room room({.models = Models::Moving, .starts_with_models = false});
		CHECK(shows_plain(room) && count(room.Told(), PLAIN + "the headset's software has models of its controllers, and does not start for an app that asks for them\n") == 2);
	}
	{ // Or does not give them to every app, as a Quest where the package does not ask for the right.
		Room room({.models = Models::Whole, .gives_models = false});
		CHECK(shows_plain(room) && count(room.Told(), PLAIN + "the headset's software has models of its controllers, and does not give them to this app\n") == 2);
	}
	for (const Models way: {Models::Moving, Models::Whole}) {
		{ // Files that are none; and none at all.
			Room room({.models = way});
			room.headset.Model(LEFT, {'g', 'l', 'T', 'F', 2, 0, 0, 0});
			room.headset.Model(RIGHT, {});
			CHECK(shows_plain(room));
			const auto told = room.Told();
			CHECK(count(told, "left" + PLAIN + "its model cannot be shown: ") == 1 && count(told, "right" + PLAIN) == 1);
		}
		{ // One of them alone.
			Room room({.models = way});
			auto cut = MARKED;
			cut.resize(cut.size() - 40);
			room.headset.Model(RIGHT, cut);
			room.headset.Model(LEFT, MARKED);
			CHECK(shows_plain(room) || room.Hands() == 2);
			CHECK(SeesMarks(room, LEFT_HAND));
			const auto told = room.Told();
			CHECK(count(told, "left: the headset's own model was asked for, and it is shown: ") == 1 && count(told, "right" + PLAIN) == 1);
		}
		{ // Its picture is of a kind that is not read here.
			Room room({.models = way});
			room.headset.Model(LEFT, MadeUpModel::Controller({.left = true, .ktx2 = true}));
			CHECK(room.UntilHands(2) && count(room.Told(), "Left out: ") == 1);
		}
	}
	// The player's wish for that shape.
	SDL_SetEnvironmentVariable(SDL_GetEnvironment(), "KYTYLINK_HANDS", "plain", true);
	{
		Room room({.models = Models::Moving});
		CHECK(shows_plain(room) && room.headset.ModelCalls() == 0 && count(room.Told(), "the app's plain shape is shown: that is wanted\n") == 2);
	}
	SDL_SetEnvironmentVariable(SDL_GetEnvironment(), "KYTYLINK_HANDS", "off", true); // and for none at all
	{
		Room room({.models = Models::Moving});
		room.Steps(10);
		CHECK(room.Hands() == 0 && room.Beam().has_value() && room.headset.ModelCalls() == 0);
	}
	SDL_UnsetEnvironmentVariable(SDL_GetEnvironment(), "KYTYLINK_HANDS");
}

// A title has its own hands. Nothing of ours is seen, drawn or asked for over it, but with the panel.
void OverATitle() {
	for (const Models way: {Models::None, Models::Moving, Models::Whole}) {
		for (const bool eyes: {true, false}) {
			Room          room({.models = way});
			const auto    video = eyes ? MadeUpVideo {.width = 512, .height = 448, .eyes = true, .columns = 700, .rows = 600, .marks = false} : MadeUpVideo {.width = 1280, .height = 720, .marks = false};
			MadeUpPicture picture;
			CHECK(g_coder.Make(video, 30, size_t {32} << 20u, picture));
			room.Steps(3, false, true);
			room.feed.Put(picture);
			room.Steps(20, false, true);
			CHECK(room.headset.Layers().size() == 1 && room.headset.Layers()[0].around == eyes && room.headset.ModelCalls() == 0);
			const auto drawn = room.headset.Drawn();
			room.Steps(20, false, true);
			CHECK(room.headset.Drawn() == drawn && room.headset.ModelCalls() == 0);
			for (int i = 0; i < 20; i++) { // nor when the app has something to say before the title, and the controllers are the title's
				room.Step(true, true, false);
			}
			CHECK(room.Hands() == 0 && room.headset.Layers().size() >= 2 && room.headset.ModelCalls() == 0);
			// The panel opens over it.
			for (int i = 0; i < 2000 && room.Hands() < 2; i++) {
				room.Step(true, true);
			}
			room.Steps(5, true, true);
			CHECK(room.Hands() == 2 && room.headset.Layers().size() == 6 && room.Beam().has_value() && room.Dot().has_value()); // the title, the page, the beam, its dot and both controllers
			// And closes.
			room.Steps(1, false, true);
			const auto calls = room.headset.ModelCalls();
			const auto then  = room.headset.Drawn();
			room.Steps(20, false, true);
			CHECK(room.headset.Layers().size() == 1 && room.headset.ModelCalls() == calls && room.headset.Drawn() == then);
			// The second time they are there with the panel: nothing is read again.
			const auto read = room.headset.ModelsRead();
			room.Steps(2, true, true);
			CHECK(room.Hands() == 2 && room.headset.ModelsRead() == read);
		}
	}
}

// The page hides what is behind it, and a hand the other one behind it.
void Depth() {
	Room       room({.models = Models::Moving});
	const Pose through = {{0, 0, 0, 1}, {-0.1f, 1.6f, -2.375f}}; // the page is at 2.4 m: the blue mark is behind it
	room.headset.Model(LEFT, MARKED);
	room.headset.Model(RIGHT, MARKED);
	room.headset.Hold(RIGHT, std::nullopt);
	room.headset.Hold(LEFT, through);
	CHECK(room.UntilHands(1));
	// Seen from the side, so that the red mark is not before the blue one, and from near, so that they are large.
	room.headset.Head(Upright(-0.5f, {-0.4f, 1.6f, -1.9f}));
	room.Steps(3);
	const auto sees = [&](const Vector3& at) { return At(room.headset, room.headset.See(0, SIDE, SIDE), 0, On(through, at)); };
	CHECK(sees({0, 0, 0}) == 'r' && sees({0.05f, 0, 0}) == 'g' && sees({0, 0, -0.05f}) == 'p');
	room.headset.Hold(LEFT, Joined(through, {{0, 0, 0, 1}, {0, 0, 0.1f}})); // all of it before the page
	room.Steps(3);
	CHECK(sees({0, 0, 0.05f}) == 'b');

	// The green mark of the left one is just behind the red one of the right one, and then the other way round.
	room.headset.Head(HEAD);
	const Pose    nearer = {{0, 0, 0, 1}, {0.06f, 1.5f, -0.40f}};
	const Vector3 eye    = {-0.032f, 1.6f, 0};
	const auto    past   = [&](const Vector3& at, float by) { return Vector3 {eye[0] + (at[0] - eye[0]) * by, eye[1] + (at[1] - eye[1]) * by, eye[2] + (at[2] - eye[2]) * by}; };
	const auto    behind = past(nearer.position, 1.4f);
	room.headset.Hold(RIGHT, nearer);
	room.headset.Hold(LEFT, Pose {{0, 0, 0, 1}, {behind[0] - 0.05f, behind[1], behind[2]}});
	CHECK(room.UntilHands(2));
	CHECK(At(room.headset, room.headset.See(0, SIDE, SIDE), 0, nearer.position) == 'r');
	const auto close = past(nearer.position, 0.7f);
	room.headset.Hold(LEFT, Pose {{0, 0, 0, 1}, {close[0] - 0.05f, close[1], close[2]}});
	room.Steps(3);
	CHECK(At(room.headset, room.headset.See(0, SIDE, SIDE), 0, nearer.position) == 'g');
}

// One look in every kind of image that a headset may have, and over a title that is shown in HDR.
void Formats() {
	const auto see = [](const MadeUpHeadset::Wish& wish, bool title) {
		Room room(wish);
		if (title) {
			MadeUpPicture picture;
			CHECK(g_coder.Make({.width = 1280, .height = 720, .marks = false}, 30, size_t {32} << 20u, picture));
			room.screen->Set({.hdr = true});
			room.feed.Put(picture);
		}
		for (int i = 0; i < 2000 && room.Hands() < 2; i++) {
			room.Step(true, title);
		}
		room.Steps(6, true, title);
		CHECK(room.Hands() == 2 && (!title || room.headset.Nits(0, 0.5f, 0.5f).has_value()));
		return room.headset.See(0, SIDE, SIDE);
	};
	// Of the controllers, which are before the page: all that is not the page's own colour or black.
	const auto alike = [](const Seen& a, const Seen& b, const char* what) {
		int    most = 0;
		size_t all  = 0;
		for (size_t i = 0; i < a.rgba.size(); i += 4) {
			const auto x = i / 4 % SIDE;
			const auto y = i / 4 / SIDE;
			if (y > SIDE * 5 / 8 && y < SIDE * 7 / 8 && x > SIDE / 8 && x < SIDE * 7 / 8 && a.rgba[i] + a.rgba[i + 1] + a.rgba[i + 2] > 240) {
				all++;
				for (size_t k = 0; k < 3; k++) {
					most = std::max(most, std::abs(a.rgba[i + k] - b.rgba[i + k]));
				}
			}
		}
		std::printf("%s: %zu pixels, at most %d of 255 apart\n", what, all, most);
		return all > 500 && most <= 6;
	};
	const auto usual = see({.models = Models::Moving}, false);
	CHECK(alike(usual, see({.format = VK_FORMAT_B8G8R8A8_SRGB, .models = Models::Moving}, false), "blue first"));
	CHECK(alike(usual, see({.format = VK_FORMAT_R16G16B16A16_SFLOAT, .models = Models::Moving}, false), "half floats"));
	CHECK(alike(usual, see({.spaces = {XR_COLOR_SPACE_BT2020_PQ_SONY}, .models = Models::Moving}, true), "over a title in PQ, of ten bits"));
}

// A controller that nobody sees is not drawn, and one that comes back is there at once.
void ComingAndGoing() {
	for (const Models way: {Models::None, Models::Moving, Models::Whole}) {
		Room room({.models = way});
		CHECK(room.UntilHands(2));
		const auto read = room.headset.ModelsRead();
		room.headset.Flags(RIGHT, PLACED_ONLY); // it is guessed where it is
		room.Steps(3);
		CHECK(room.Hands() == 1 && !room.Beam());
		room.headset.Flags(RIGHT, PLACED_ONLY | TRACKED);
		room.Steps(3);
		CHECK(room.Hands() == 2 && room.Beam());
		room.headset.Hold(LEFT, std::nullopt); // it sleeps
		room.Steps(3);
		CHECK(room.Hands() == 1 && room.Beam());
		room.headset.Hold(LEFT, LEFT_HAND);
		CHECK(room.UntilHands(2) && room.headset.ModelsRead() == read);
		room.headset.Hold(LEFT, std::nullopt); // both
		room.headset.Hold(RIGHT, std::nullopt);
		room.Steps(3);
		CHECK(room.Hands() == 0 && !room.Beam() && room.headset.Layers().size() == 1);
		room.headset.Hold(LEFT, LEFT_HAND);
		room.headset.Hold(RIGHT, RIGHT_HAND);
		CHECK(room.UntilHands(2) && room.headset.ModelsRead() == read);
		room.headset.OwnMenu(true); // the headset's own menu has its own
		room.Steps(3);
		CHECK(room.Hands() == 0 && !room.Beam());
		room.headset.OwnMenu(false);
		CHECK(room.UntilHands(2));
		room.headset.Head(Upright(3.1415927f, {0, 1.6f, 0})); // they are behind the player
		room.Steps(3);
		CHECK(room.Hands() == 0);
	}
}

// The files are not there at the start; and then the headset has other controllers.
void Late() {
	for (const Models way: {Models::Moving, Models::Whole}) {
		Room room({.models = way});
		room.headset.ModelsLate(true);
		room.Steps(5);
		CHECK(room.Hands() == 0 && !room.Beam()); // no beam from nothing, and no shape that is another one in a moment
		const uint64_t from = NowUs();
		CHECK(room.UntilHands(2) && NowUs() - from < 3 * SECOND_US && NowUs() - from > SECOND_US / 2 && room.Beam());
		room.headset.ModelsLate(false);
		CHECK(room.Until([&] { return room.headset.ModelsRead() == 2; }, 8 * SECOND_US)); // it was asked for again
		room.Steps(20);
		CHECK(room.UntilHands(2));
		room.headset.Model(LEFT, MARKED);
		CHECK(room.Until([&] { return room.headset.ModelsRead() == 3; }, 3 * SECOND_US));
		room.Steps(20);
		CHECK(room.UntilHands(2) && SeesMarks(room, LEFT_HAND));
		// Many of them: there is an end to what is kept.
		for (uint32_t i = 0; i < 10; i++) {
			room.headset.Model(RIGHT, MadeUpModel::Controller({.picture_size = 64 + i}));
			CHECK(room.Until([&] { return room.headset.ModelsRead() == 4 + i; }, 3 * SECOND_US));
			room.Steps(6);
		}
		CHECK(room.UntilHands(2) && room.screen->Figures().lost == 0);
	}
}

// The headset's software ends without a word while a model is read, and at any other time.
void Lost() {
	for (const Models way: {Models::Moving, Models::Whole}) {
		for (const int after: {2, 30}) {
			Room room({.models = way});
			room.Steps(after);
			room.headset.Lose();
			CHECK(room.Until([&] { return room.look.lost; }) && room.UntilHands(2));
		}
		for (const int after: {0, 1, 2, 3}) { // the app ends
			Room room({.models = way});
			room.Steps(after);
		}
	}
}

// Nothing is drawn while nothing moves.
void Still() {
	Room room({.models = Models::Moving});
	CHECK(room.UntilHands(2));
	auto       drawn = room.headset.Drawn();
	const auto more  = [&](uint32_t count) { // images, and what is seen is as it was
		room.Steps(1);
		const auto now = room.headset.Drawn();
		const bool is  = now == drawn + count && room.Hands() == 2;
		is ? void() : static_cast<void>(std::printf("%u images were drawn, not %u\n", now - drawn, count));
		drawn = now;
		room.Steps(3);
		return is && room.headset.Drawn() == drawn;
	};
	CHECK(more(0));
	room.headset.Hold(LEFT, Joined(LEFT_HAND, {{0, 0, 0, 1}, {0.001f, 0, 0}}));
	CHECK(more(1));
	for (int i = 1; i <= 10; i++) { // slowly, and it does not stay behind
		room.headset.Hold(RIGHT, Joined(RIGHT_HAND, {{0, 0, 0, 1}, {0.0001f * static_cast<float>(i), 0, 0}}));
		room.Steps(1);
	}
	CHECK(room.headset.Drawn() - drawn == 3);
	drawn = room.headset.Drawn();
	room.headset.MovePart(RIGHT, 0, {{0, 0, 0, 1}, {0.02f, 0.02f, -0.05f}});
	CHECK(more(1));
	room.headset.MovePart(RIGHT, 0, {{0, 0, 0, 1}, {0.02f, 0.02f, -0.05f}}, false);
	CHECK(more(1));
	room.headset.Head(Upright(0.01f, {0, 1.6f, 0}));
	CHECK(more(2));
}

// ---- One of the controllers as a pad's gyro

constexpr float    GRAVITY = 9.80665f;
constexpr float    RATE    = 1.5f;  // rad/s
constexpr uint64_t LOOK_US = 11111; // 90 a second

Pose TurnedBy(const Pose& pose, const Vector3& about, float by) { // about one of its own axes, or of several together
	const float length = std::hypot(about[0], about[1], about[2]);
	const float s      = length > 0 ? std::sin(by / 2) / length : 0;
	return Joined(pose, {{about[0] * s, about[1] * s, about[2] * s, std::cos(by / 2)}, {}});
}

// A hand that is turned look by look, without a headset.
struct Turner {
	HandMotion motion;
	Pose       is;
	size_t     hand   = RIGHT;
	int64_t    at_ns  = 5'000'000'000;
	uint64_t   now_us = 77'000'000;
	bool       speeds = true;
	bool       seen   = true;
	Vector3    angle  = {}; // that a host makes of it, about the pad's own axes: its turning times its clock
	float      fastest = 0;
	PadState::Motion last;
	std::function<Vector3(const Vector3&)> spoils; // what the runtime makes of the turning that is so, along the seat's axes

	// About the controller's own axes, rad/s.
	const PadState::Motion& Look(const Vector3& own, bool other_seat = false) {
		const float rate = std::hypot(own[0], own[1], own[2]);
		is               = TurnedBy(is, own, rate * static_cast<float>(LOOK_US) / 1e6f);
		at_ns += static_cast<int64_t>(LOOK_US) * 1000;
		now_us += LOOK_US;
		ControllersNow now {.at_ns = at_ns, .other_seat = other_seat};
		auto&          it = now.hands[hand];
		if (seen) {
			const Vector3 turning = Turned(is.orientation, own);
			it                    = {.there = true, .points = is.orientation, .turning = speeds ? std::optional(spoils ? spoils(turning) : turning) : std::nullopt};
		}
		motion.Take(now, now_us);
		const auto before = std::exchange(last, motion.Of(hand, false));
		for (size_t i = 0; i < 3; i++) {
			angle[i] += last.gyro[i] * static_cast<float>(last.at_us - before.at_us) / 1e6f;
		}
		fastest = std::max(fastest, std::hypot(last.gyro[0], last.gyro[1], last.gyro[2]));
		return last;
	}
};

// Each way in which it can be turned, by what is seen of it: where its front or its upper side goes. Held level, as a pad in the hands.
void GyroWays() {
	const Vector3 FRONT = {0, 0, -1}, TOP = {0, 1, 0};
	const struct {
		const char* called;
		Vector3     part;  // of the controller
		Vector3     goes;  // that way, for the player who sits there
		Vector3     gyro;  // and that is what a pad says
	} ALL[] = {
	    {"front up", FRONT, {0, 1, 0}, {RATE, 0, 0}},     {"front down", FRONT, {0, -1, 0}, {-RATE, 0, 0}}, {"front to the left", FRONT, {-1, 0, 0}, {0, RATE, 0}},
	    {"front to the right", FRONT, {1, 0, 0}, {0, -RATE, 0}}, {"upper side to the left", TOP, {-1, 0, 0}, {0, 0, RATE}}, {"upper side to the right", TOP, {1, 0, 0}, {0, 0, -RATE}},
	};
	for (const float heading: {0.0f, 1.3f, -2.6f}) { // wherever it points in the room
		for (const auto& way: ALL) {
			for (const bool speeds: {true, false}) {
				Turner t;
				t.speeds = speeds;
				t.is     = Upright(heading, {});
				t.Look({});
				// Around so that the part goes that way: part x goes, in the controller's axes, which at first are the player's but for the heading.
				const Vector3 about = {way.part[1] * way.goes[2] - way.part[2] * way.goes[1], way.part[2] * way.goes[0] - way.part[0] * way.goes[2], way.part[0] * way.goes[1] - way.part[1] * way.goes[0]};
				const auto    was   = Turned(Inverse(Upright(heading, {})).orientation, Turned(t.is.orientation, way.part));
				const auto&   said  = t.Look({about[0] * RATE, about[1] * RATE, about[2] * RATE});
				const auto    then  = Turned(Inverse(Upright(heading, {})).orientation, Turned(t.is.orientation, way.part));
				float         along = 0;
				for (size_t i = 0; i < 3; i++) {
					along += (then[i] - was[i]) * way.goes[i];
				}
				CHECK(along > 0.01f); // it has gone there
				if (!Near(said.gyro, way.gyro, 0.01f)) {
					std::printf("%s, heading %.1f, %s: %.2f %.2f %.2f\n", way.called, static_cast<double>(heading), speeds ? "speeds" : "none", static_cast<double>(said.gyro[0]), static_cast<double>(said.gyro[1]), static_cast<double>(said.gyro[2]));
					CHECK(false);
				}
			}
		}
	}
	// Gravity, as a pad has it that lies still: up is where the sky is, seen from the controller.
	const struct {
		Vector3 about;
		float   by;
		Vector3 up;
	} HELD[] = {
	    {{1, 0, 0}, 0, {0, 1, 0}}, {{1, 0, 0}, 1.5707963f, {0, 0, -1}} /* its front up */, {{1, 0, 0}, -1.5707963f, {0, 0, 1}}, {{0, 0, 1}, 1.5707963f, {1, 0, 0}} /* on its left side */,
	    {{0, 0, 1}, -1.5707963f, {-1, 0, 0}}, {{0, 0, 1}, 3.1415927f, {0, -1, 0}}, {{0, 1, 0}, 1, {0, 1, 0}},
	};
	for (const auto& held: HELD) {
		Turner t;
		t.is             = TurnedBy(Upright(0.7f, {}), held.about, held.by);
		const auto& said = t.Look({});
		CHECK(Near(said.acceleration, {held.up[0] * GRAVITY, held.up[1] * GRAVITY, held.up[2] * GRAVITY}, 0.01f) && said.gyro == Vector3 {});
	}
	// Held at a slant and turned about all its axes at once.
	for (const bool speeds: {true, false}) {
		Turner t;
		t.speeds = speeds;
		t.is     = TurnedBy(Upright(2, {}), {1, 0.3f, -0.5f}, 0.9f);
		t.Look({});
		for (int i = 0; i < 50; i++) {
			CHECK(Near(t.Look({0.7f, -1.1f, 0.4f}).gyro, {0.7f, -1.1f, 0.4f}, 0.01f));
		}
	}
}

// What a host adds up is what the hand did, also while the speeds come and go; and no moment is faster than the hand.
void GyroAngles() {
	const Vector3 own = {0.6f, -1.2f, 0.5f};
	const float   all = std::hypot(own[0], own[1], own[2]);
	for (const int every: {0, 1, 2, 7}) { // so many looks with the runtime's speeds, and so many without; 0: always with them
		Turner t;
		t.Look({});
		t.angle = {};
		for (int i = 0; i < 180; i++) {
			t.speeds = every == 0 || i / every % 2 == 0;
			t.Look(own);
		}
		CHECK(Near(t.angle, {own[0] * 2, own[1] * 2, own[2] * 2}, 0.02f) && t.fastest < all * 1.02f);
	}
	// Not seen: it does not turn and gravity stays, and what it did meanwhile does not come afterwards.
	for (const bool speeds: {true, false}) {
		Turner t;
		t.speeds = speeds;
		t.is     = TurnedBy({}, {1, 0, 0}, 0.5f);
		t.Look({});
		const auto before = t.Look(own);
		t.seen            = false;
		for (int i = 0; i < 30; i++) {
			const auto& said = t.Look(own);
			CHECK(said.gyro == Vector3 {} && said.acceleration == before.acceleration && said.at_us != before.at_us);
		}
		t.seen = true;
		t.Look(own);
		CHECK(t.fastest < all * 1.02f && Near(t.last.gyro, {}, 0.01f) && Near(t.Look(own).gyro, own, 0.01f));
	}
	// The player has recentred: the same hand is turned otherwise as the new seat sees it, and that is no turning. Nor is a place that was found anew.
	Turner t;
	t.speeds = false;
	t.Look(own);
	t.is = Joined(Upright(0.2f, {}), t.is);
	CHECK(t.Look(own, true).gyro == Vector3 {} && Near(t.Look(own).gyro, own, 0.01f));
	t.is = TurnedBy(t.is, {0, 1, 0}, 1);
	CHECK(t.Look({}).gyro == Vector3 {} && t.Look({}).gyro == Vector3 {});
	// The headset says no time, or says it after a long while: its clock goes on, and never by more than the app's.
	const uint32_t at = t.last.at_us;
	ControllersNow rests;
	t.motion.Take(rests, t.now_us += 50'000);
	CHECK(t.motion.Of(RIGHT, false).at_us - at == 50'000);
	t.at_ns += 3'000'000'000'000;
	CHECK(t.Look(own).at_us - at == 50'000 + LOOK_US && t.Look(own).at_us - at == 50'000 + 2 * LOOK_US);
}

// Runtimes that say what is not so. That is never taken: until the speeds have been shown to be right, the turning is what is seen of it.
void GyroWrong() {
	const float nan = std::strtof("nan", nullptr);
	const std::pair<const char*, std::function<Vector3(const Vector3&)>> ALL[] = {
	    {"the other sign", [](const Vector3& v) { return Vector3 {-v[0], -v[1], -v[2]}; }},
	    {"zero", [](const Vector3&) { return Vector3 {}; }},
	    {"other axes", [](const Vector3& v) { return Vector3 {v[2], v[0], v[1]}; }},
	    {"at a slant", [](const Vector3& v) { return Vector3 {v[0], (v[1] - v[2]) * 0.7071068f, (v[1] + v[2]) * 0.7071068f}; }}, // (as badly as a Steam Frame's fit)
	    {"degrees", [](const Vector3& v) { return Vector3 {v[0] * 10, v[1] * 10, v[2] * 10}; }},
	};
	const auto moves = [](int i) { // about each axis in turn
		const float s = i / 15 % 2 == 0 ? 1.5f : -1.5f;
		return i / 30 % 3 == 0 ? Vector3 {s, 0.2f, 0} : i / 30 % 3 == 1 ? Vector3 {0, s, 0.2f} : Vector3 {0.2f, 0, s};
	};
	for (const auto& [called, spoils]: ALL) {
		Turner t;
		t.is     = TurnedBy(Upright(1, {}), {1, 0, 0}, 0.6f);
		t.spoils = spoils;
		int right = 0;
		for (int i = 0; i < 700; i++) {
			const auto own = moves(i);
			right          = Near(t.Look(own).gyro, own, 0.02f) ? right + 1 : 0;
		}
		std::printf("%s: right for the last %d of 700 looks\n", called, right);
		CHECK(right >= 699); // (with the first look nothing is known yet)
	}
	// Right ones are taken as soon as they are known for that: to be seen where the two differ.
	Turner t;
	t.spoils = [](const Vector3& v) { return Vector3 {v[0] * 1.05f, v[1] * 1.05f, v[2] * 1.05f}; };
	int of_runtime = 0;
	t.Look({});
	for (int i = 0; i < 700; i++) {
		const auto own = moves(i);
		const auto is  = t.Look(own).gyro;
		of_runtime     = Near(is, {own[0] * 1.05f, own[1] * 1.05f, own[2] * 1.05f}, 0.001f) ? of_runtime + 1 : 0;
		CHECK(of_runtime != 0 || Near(is, own, 0.02f));
	}
	std::printf("right speeds are taken for the last %d of 700 looks\n", of_runtime);
	CHECK(of_runtime > 180 && of_runtime < 700);
	// What is no number, or faster than any hand, is none.
	for (const float bad: {nan, 1e9f}) {
		Turner b;
		b.Look({});
		b.spoils = [bad](const Vector3& v) { return Vector3 {v[0], bad, v[2]}; };
		CHECK(Near(b.Look({0.5f, 0.5f, 0.5f}).gyro, {0.5f, 0.5f, 0.5f}, 0.01f));
	}
}

// All the way from the headset to what the host is told.
void Gyro() {
	const Pose aim = {{-0.2955202f, 0, 0, 0.9553365f}, {0, -0.01f, -0.05f}}; // it points lower than the grip's own axis, by 0.6
	const auto turns = [&aim](const Pose& from, Vector3 own, XrSpaceVelocityFlags gives) { // about the axes of where it points
		return [=](double s) {
			const float at      = std::fmod(static_cast<float>(std::fmod(s, 1000.0)), 2.0f);
			const Pose  points  = TurnedBy(Joined(from, aim), own, std::hypot(own[0], own[1], own[2]) * at);
			const Pose  is      = Joined(points, Inverse({aim.orientation, {}}));
			return MadeUpHeadset::Moved {.pose = {is.orientation, from.position}, .turning = Turned(points.orientation, own), .gives = gives};
		};
	};
	constexpr XrSpaceVelocityFlags BOTH = XR_SPACE_VELOCITY_LINEAR_VALID_BIT | XR_SPACE_VELOCITY_ANGULAR_VALID_BIT;
	const Vector3                  OF_LEFT = {0, 0, 0.8f}, OF_RIGHT = {0.3f, 1.2f, 0};
	for (const int how: {0, 1, 2}) { // the runtime gives speeds, gives the place alone, and refuses to be asked for them
		Room       room({.rate = 500, .knows_speeds = how != 2, .aim = aim}); // (as fast as it goes there are only microseconds between two looks, and a turn so small is lost in the rounding)
		const auto said = [&] {
			const auto of = room.link.Of(4);
			return of.states.empty() ? PadState {} : of.states.back();
		};
		const auto turning = [&](const Vector3& own) { // soon, for where the made-up hand begins anew there is a leap
			for (int i = 0; i < 20; i++) {
				room.Step(false, true);
				if (said().motion && Near(said().motion->gyro, own, 0.03f)) {
					return true;
				}
			}
			const auto is = said().motion.value_or(PadState::Motion {});
			std::printf("way %d: %.2f %.2f %.2f, not %.2f %.2f %.2f\n", how, static_cast<double>(is.gyro[0]), static_cast<double>(is.gyro[1]), static_cast<double>(is.gyro[2]), static_cast<double>(own[0]), static_cast<double>(own[1]), static_cast<double>(own[2]));
			return false;
		};
		const auto gives = how == 0 ? BOTH : XrSpaceVelocityFlags {XR_SPACE_VELOCITY_LINEAR_VALID_BIT};
		room.headset.Moves(LEFT, turns(LEFT_HAND, OF_LEFT, gives));
		room.headset.Moves(RIGHT, turns(RIGHT_HAND, OF_RIGHT, gives));
		room.link.Connect();
		// The pages have them: it lies still, and the host hears of that once.
		room.Steps(5);
		CHECK(room.link.Of(4).description && (room.link.Of(4).description->can & PAD_GYRO) != 0);
		CHECK(said().motion && said().motion->gyro == Vector3 {} && std::abs(std::hypot(said().motion->acceleration[0], said().motion->acceleration[1], said().motion->acceleration[2]) - GRAVITY) < 0.01f);
		const auto resting = said().motion;
		room.Steps(5);
		CHECK(said().motion == resting);
		room.pad.ToTitle(true);
		room.Step(false, true);
		CHECK(said().motion && said().motion->gyro == Vector3 {} && said().motion->at_us != resting->at_us);
		CHECK(turning(OF_RIGHT)); // by itself it is the right one
		room.pad.Gyro(LEFT);
		CHECK(turning(OF_LEFT));
		room.pad.Gyro(RIGHT);
		CHECK(turning(OF_RIGHT));
		// Only its place is lost, as with the hands in the lap: it goes on.
		room.headset.Flags(RIGHT, XR_SPACE_LOCATION_ORIENTATION_VALID_BIT | XR_SPACE_LOCATION_ORIENTATION_TRACKED_BIT);
		room.Steps(3, false, true);
		CHECK(!room.look.controllers.hands[RIGHT].grip && !room.look.controllers.hands[RIGHT].aim && turning(OF_RIGHT));
		// It is not tracked, then not even guessed, then off, and then the headset's own menu is open.
		const auto still = [&] {
			room.Steps(2, false, true);
			const auto before = said().motion;
			room.Steps(3, false, true);
			return said().motion && said().motion->gyro == Vector3 {} && said().motion->acceleration == before->acceleration && std::hypot(before->acceleration[0], before->acceleration[1], before->acceleration[2]) > 9.7f;
		};
		room.headset.Flags(RIGHT, PLACED_ONLY);
		CHECK(still());
		room.headset.Flags(RIGHT, XrSpaceLocationFlags {0});
		CHECK(still());
		room.headset.Flags(RIGHT, std::nullopt);
		CHECK(turning(OF_RIGHT));
		room.headset.OwnMenu(true);
		CHECK(still());
		room.headset.OwnMenu(false);
		CHECK(room.Until([&] { return room.look.focused; }) && turning(OF_RIGHT));
		// A title in VR has the controllers themselves, and the pages come back.
		room.pad.Gyro(std::nullopt);
		CHECK(still());
		const auto at_rest = said().motion;
		room.Steps(3, false, true);
		CHECK(said().motion == at_rest); // and nothing more is said of it
		room.pad.Gyro(RIGHT);
		CHECK(turning(OF_RIGHT));
		room.pad.ToTitle(false);
		CHECK(still());
		room.headset.Moves(RIGHT, {}); // it is held still from here on
		room.headset.Moves(LEFT, {});
	}
}

// What it costs, to be read: with a model as large as those that are known.
void Costs() {
	for (const bool hands: {false, true}) {
		SDL_SetEnvironmentVariable(SDL_GetEnvironment(), "KYTYLINK_HANDS", hands ? "own" : "off", true);
		Room room({.models = Models::Moving});
		room.headset.Model(LEFT, MadeUpModel::Controller({.left = true, .picture_size = 2048}));
		room.headset.Model(RIGHT, MadeUpModel::Controller({.picture_size = 2048}));
		uint64_t longest = 0;
		for (int i = 0; i < 2000 && (hands ? room.Hands() < 2 : i < 20); i++) {
			const uint64_t from = NowUs();
			room.Step();
			longest = std::max(longest, NowUs() - from);
		}
		room.Steps(10);
		const uint64_t from = NowUs();
		for (int i = 0; i < 50; i++) {
			room.headset.Head(Upright(static_cast<float>(i) * 0.001f, {0, 1.6f, 0}));
			room.Step();
		}
		std::printf("%s the controllers: the longest step until they were there %.1f ms, and then %.2f ms each\n", hands ? "with" : "without", static_cast<double>(longest) / 1000,
		            static_cast<double>(NowUs() - from) / 50000);
		CHECK(!hands || room.Hands() == 2);
	}
	SDL_UnsetEnvironmentVariable(SDL_GetEnvironment(), "KYTYLINK_HANDS");
}

} // namespace

int main(int argc, char** argv) {
	NoErrorWindows();
	std::setvbuf(stdout, nullptr, _IONBF, 0);
	{
		MadeUpHeadset headset({});
		MadeUpFeed    feed;
		Error         error;
		const auto    screen = MakeHeadsetScreen(MadeUpHeadset::Way());
		if (!g_coder.Begin() || !screen->Begin(nullptr, feed, error)) {
			std::printf("skipped: %s\n", error.Any() ? error.Text() : "no graphics card can code");
			return 77;
		}
		std::printf("%s\n", screen->Figures().card);
	}
	SomeOfThem some(argc, argv);
	const std::pair<const char*, void (*)()> ALL[] = {{"moving", Moving}, {"whole", Whole}, {"sides", Sides}, {"buttons", Buttons}, {"beams", Beams}, {"dot", Dot}, {"seen", DotSeen}, {"fallback", Fallback}, {"title", OverATitle},
	                                                  {"depth", Depth}, {"formats", Formats}, {"coming", ComingAndGoing}, {"late", Late}, {"lost", Lost}, {"still", Still}, {"costs", Costs},
	                                                  {"gyro ways", GyroWays}, {"gyro angles", GyroAngles}, {"gyro wrong", GyroWrong}, {"gyro", Gyro}};
	for (const auto& [name, test]: ALL) {
		if (some.Next(name)) {
			const uint64_t from = NowUs();
			const int      before = g_failed;
			test();
			std::printf("%s: %s, %.1f s\n", name, g_failed == before ? "fine" : "FAILED", static_cast<double>(NowUs() - from) / 1e6);
		}
	}
	return Result();
}
