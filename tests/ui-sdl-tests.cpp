// What SDL says as the pages' events. Without a window: the events are made here.
//
// "ui_sdl_tests pads" also attaches pads that are not there, to see that their buttons go by their names. That starts SDL's pads, which looks at
// the real ones of the machine too, so it is not done by itself.
#include "app/ui/pages.h"
#include "app/ui/sdlEvents.h"
#include "transport/sleeper.h"

#include "ui-made-up-data.h"
#include "ui-no-windows.h"
#include "ui-raster.h"

#include <SDL3/SDL.h>

#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <memory>
#include <string>

using namespace KytyLink;
using Kind = PageEvent::Kind;

namespace {
void Check(bool right, const char* what, int line) {
	if (!right) {
		std::fprintf(stderr, "ui-sdl-tests.cpp:%d: %s\n", line, what);
		std::exit(1);
	}
}
#define CHECK(x) Check((x), #x, __LINE__)

bool Near(float a, float b) {
	return std::abs(a - b) < 1e-4f;
}

class Asked {
public:
	std::vector<PageEvent>& operator()(const SDL_Event& e) {
		out.clear();
		events.Take(e, 800, 500, out);
		return out;
	}
	std::vector<PageEvent>& Key(SDL_Scancode code, bool down = true, SDL_Keymod mod = SDL_KMOD_NONE, bool repeat = false) {
		SDL_Event e    = {};
		e.type         = down ? SDL_EVENT_KEY_DOWN : SDL_EVENT_KEY_UP;
		e.key.scancode = code;
		e.key.key      = SDL_GetKeyFromScancode(code, SDL_KMOD_NONE, true);
		e.key.mod      = mod;
		e.key.down     = down;
		e.key.repeat   = repeat;
		return (*this)(e);
	}
	std::vector<PageEvent>& Button(SDL_JoystickID pad, SDL_GamepadButton button, bool down = true) {
		SDL_Event e      = {};
		e.type           = down ? SDL_EVENT_GAMEPAD_BUTTON_DOWN : SDL_EVENT_GAMEPAD_BUTTON_UP;
		e.gbutton.which  = pad;
		e.gbutton.button = static_cast<Uint8>(button);
		e.gbutton.down   = down;
		return (*this)(e);
	}
	std::vector<PageEvent>& Axis(SDL_JoystickID pad, SDL_GamepadAxis axis, float value) {
		SDL_Event e   = {};
		e.type        = SDL_EVENT_GAMEPAD_AXIS_MOTION;
		e.gaxis.which = pad;
		e.gaxis.axis  = static_cast<Uint8>(axis);
		e.gaxis.value = static_cast<Sint16>(value * 32767);
		return (*this)(e);
	}
	std::vector<PageEvent>& Finger(SDL_EventType type, SDL_FingerID finger, float x, float y) {
		SDL_Event e        = {};
		e.type             = type;
		e.tfinger.fingerID = finger;
		e.tfinger.x        = x;
		e.tfinger.y        = y;
		return (*this)(e);
	}

	SdlEvents              events;
	std::vector<PageEvent> out;
};

void Keys() {
	Asked ask;
	auto* out = &ask.Key(SDL_SCANCODE_DOWN);
	CHECK(out->size() == 1 && (*out)[0].kind == Kind::Move && (*out)[0].direction == Direction::Down && (*out)[0].down && (*out)[0].by == By::Keys);
	CHECK(ask.Key(SDL_SCANCODE_DOWN, true, SDL_KMOD_NONE, true).empty());
	out = &ask.Key(SDL_SCANCODE_DOWN, false);
	CHECK(out->size() == 1 && !(*out)[0].down);
	const auto one = [&](SDL_Scancode code, Kind kind, SDL_Keymod mod = SDL_KMOD_NONE) {
		const auto& got = ask.Key(code, true, mod);
		CHECK(got.size() == 1 && got[0].kind == kind);
		return got[0];
	};
	one(SDL_SCANCODE_RETURN, Kind::Press);
	one(SDL_SCANCODE_KP_ENTER, Kind::Press);
	one(SDL_SCANCODE_SPACE, Kind::Press);
	one(SDL_SCANCODE_ESCAPE, Kind::Back);
	CHECK(one(SDL_SCANCODE_TAB, Kind::Tab).down);
	CHECK(!one(SDL_SCANCODE_TAB, Kind::Tab, SDL_KMOD_LSHIFT).down);
	CHECK(one(SDL_SCANCODE_PAGEDOWN, Kind::Scroll).y > 0 && one(SDL_SCANCODE_PAGEUP, Kind::Scroll).y < 0);
	CHECK(one(SDL_SCANCODE_BACKSPACE, Kind::Text).character == '\b' && one(SDL_SCANCODE_DELETE, Kind::Text).character == DELETE_KEY);
	CHECK(one(SDL_SCANCODE_0, Kind::Digit).character == '0' && one(SDL_SCANCODE_1, Kind::Digit).character == '1' && one(SDL_SCANCODE_9, Kind::Digit).character == '9');
	CHECK(one(SDL_SCANCODE_KP_0, Kind::Digit).character == '0' && one(SDL_SCANCODE_KP_1, Kind::Digit).character == '1' && one(SDL_SCANCODE_KP_9, Kind::Digit).character == '9');
	CHECK(one(SDL_SCANCODE_PERIOD, Kind::Text).character == '.' && one(SDL_SCANCODE_KP_PERIOD, Kind::Text).character == '.');
	CHECK(one(SDL_SCANCODE_A, Kind::Text).character == 'a');
	CHECK(ask.Key(SDL_SCANCODE_A, true, SDL_KMOD_LCTRL).empty());
	CHECK(ask.Key(SDL_SCANCODE_RETURN, true, SDL_KMOD_LALT).empty());
	CHECK(ask.Key(SDL_SCANCODE_RETURN, false).empty());
	CHECK(ask.Key(SDL_SCANCODE_F5).empty());
}

// Options, held for a second: once each time, and nothing for the pages.
void HeldOptions() {
	Asked          ask;
	const uint64_t at = NowUs();
	CHECK(ask.Button(5, SDL_GAMEPAD_BUTTON_START).empty() && !ask.events.TakeHeld(at + OPTIONS_HOLD_US / 2));
	CHECK(ask.events.TakeHeld(NowUs() + OPTIONS_HOLD_US) && !ask.events.TakeHeld(NowUs() + 9 * OPTIONS_HOLD_US));
	CHECK(ask.Button(5, SDL_GAMEPAD_BUTTON_START, false).empty() && !ask.events.TakeHeld(NowUs() + 9 * OPTIONS_HOLD_US));
	ask.Button(5, SDL_GAMEPAD_BUTTON_START);
	ask.Button(5, SDL_GAMEPAD_BUTTON_START, false); // let go of before
	CHECK(!ask.events.TakeHeld(NowUs() + 9 * OPTIONS_HOLD_US));
	ask.Button(5, SDL_GAMEPAD_BUTTON_START);
	SDL_Event e = {};
	e.type      = SDL_EVENT_WINDOW_FOCUS_LOST;
	ask(e);
	CHECK(!ask.events.TakeHeld(NowUs() + 9 * OPTIONS_HOLD_US));
}

void Mouse() {
	Asked     ask;
	SDL_Event e = {};
	e.type      = SDL_EVENT_MOUSE_MOTION;
	e.motion.x  = 200;
	e.motion.y  = 400;
	auto* out   = &ask(e);
	CHECK(out->size() == 1 && (*out)[0].kind == Kind::Point && Near((*out)[0].x, 0.25f) && Near((*out)[0].y, 0.8f) && !(*out)[0].dot);
	e.motion.which = SDL_TOUCH_MOUSEID;
	CHECK(ask(e).empty());
	e               = {};
	e.type          = SDL_EVENT_MOUSE_BUTTON_DOWN;
	e.button.button = SDL_BUTTON_LEFT;
	e.button.x      = 400;
	out             = &ask(e);
	CHECK(out->size() == 1 && (*out)[0].kind == Kind::PointerPress && Near((*out)[0].x, 0.5f));
	e.button.button = SDL_BUTTON_RIGHT;
	CHECK(ask(e).size() == 1 && ask.out[0].kind == Kind::Back);
	e.button.button = SDL_BUTTON_MIDDLE;
	CHECK(ask(e).empty());
	e         = {};
	e.type    = SDL_EVENT_MOUSE_WHEEL;
	e.wheel.y = -1;
	CHECK(ask(e).size() == 1 && ask.out[0].kind == Kind::Scroll && ask.out[0].y > 0);
	e      = {};
	e.type = SDL_EVENT_WINDOW_MOUSE_LEAVE;
	CHECK(ask(e).size() == 1 && ask.out[0].kind == Kind::PointerGone);
	e.type = SDL_EVENT_WINDOW_FOCUS_LOST;
	CHECK(ask(e).size() == 1 && ask.out[0].kind == Kind::LetGo);
}

void Fingers() {
	Asked ask;
	CHECK(ask.Finger(SDL_EVENT_FINGER_DOWN, 7, 0.5f, 0.5f).empty());
	CHECK(ask.Finger(SDL_EVENT_FINGER_MOTION, 7, 0.505f, 0.5f).empty());
	CHECK(ask.Finger(SDL_EVENT_FINGER_UP, 8, 0.1f, 0.1f).empty()); // another one
	auto* out = &ask.Finger(SDL_EVENT_FINGER_UP, 7, 0.505f, 0.5f);
	CHECK(out->size() == 2 && (*out)[0].kind == Kind::PointerPress && Near((*out)[0].x, 0.505f) && (*out)[1].kind == Kind::PointerGone);
	ask.Finger(SDL_EVENT_FINGER_DOWN, 7, 0.5f, 0.5f);
	float all = 0;
	for (const float y: {0.4f, 0.3f, 0.35f, 0.1f}) {
		out = &ask.Finger(SDL_EVENT_FINGER_MOTION, 7, 0.5f, y);
		CHECK(out->size() == 1 && (*out)[0].kind == Kind::Scroll);
		all += (*out)[0].y;
	}
	CHECK(Near(all, 0.4f)); // the page goes with the finger
	out = &ask.Finger(SDL_EVENT_FINGER_UP, 7, 0.5f, 0.1f);
	CHECK(out->size() == 1 && (*out)[0].kind == Kind::PointerGone); // and nothing is pressed
}

// The mouse that gamescope makes of a finger, in a window of 800x500.
void FingersAsMouse() {
	Asked      ask;
	uint64_t   now  = 5'000'000'000;
	const auto move = [&](float x, float y, bool held) -> std::vector<PageEvent>& {
		SDL_Event e        = {};
		e.type             = SDL_EVENT_MOUSE_MOTION;
		e.motion.timestamp = now += 8'000'000;
		e.motion.x         = x;
		e.motion.y         = y;
		e.motion.state     = held ? SDL_BUTTON_LMASK : 0;
		return ask(e);
	};
	const auto press = [&](bool down, float x, float y) -> std::vector<PageEvent>& {
		SDL_Event e        = {};
		e.type             = down ? SDL_EVENT_MOUSE_BUTTON_DOWN : SDL_EVENT_MOUSE_BUTTON_UP;
		e.button.timestamp = now;
		e.button.button    = SDL_BUTTON_LEFT;
		e.button.down      = down;
		e.button.x         = x;
		e.button.y         = y;
		return ask(e);
	};
	const auto drag = [&](float from, float to) { // how far the page went
		now += 500'000'000;
		move(400, from, false);
		CHECK(press(true, 400, from).empty()); // not yet
		float all = 0;
		for (int i = 1; i <= 10; i++) {
			for (const auto& e: move(400, from + (to - from) * static_cast<float>(i) / 10, true)) {
				CHECK(e.kind == Kind::Scroll);
				all += e.y;
			}
		}
		const auto& out = press(false, 400, to);
		CHECK(out.size() == 1 && out[0].kind == Kind::PointerGone); // nothing is pressed
		return all;
	};
	ask.events.FingersAsMouse(true);
	CHECK(Near(drag(400, 150), 0.5f) && Near(drag(100, 200), -0.2f));
	now += 500'000'000;
	move(200, 250, false);
	CHECK(press(true, 200, 250).empty());
	const auto& out = press(false, 200, 250);
	CHECK(out.size() == 2 && out[0].kind == Kind::PointerPress && Near(out[0].x, 0.25f) && Near(out[0].y, 0.5f) && out[1].kind == Kind::PointerGone); // once, when it goes up

	now += 500'000'000; // one that something else has taken while it was down
	move(600, 100, false);
	CHECK(press(true, 600, 100).empty());
	ask.events.NoFinger();
	CHECK(move(600, 105, true).empty() && press(false, 600, 105).empty());
	now += 500'000'000;
	move(200, 250, false);
	CHECK(press(true, 200, 250).empty() && press(false, 200, 250).size() == 2 && ask.out[0].kind == Kind::PointerPress);

	for (int x = 200; x < 300; x += 10) { // a mouse presses at once, and only then
		CHECK(move(static_cast<float>(x), 250, false).size() == 1 && ask.out[0].kind == Kind::Point);
	}
	CHECK(press(true, 300, 250).size() == 1 && ask.out[0].kind == Kind::PointerPress && press(false, 300, 250).empty());

	Asked other; // where nobody makes one of fingers a jump and a press are a mouse's
	std::swap(ask.events, other.events);
	now += 500'000'000;
	move(600, 100, false);
	CHECK(press(true, 600, 100).size() == 1 && ask.out[0].kind == Kind::PointerPress && press(false, 600, 100).empty());
}

void PadAndSticks() {
	Asked ask;
	auto* out = &ask.Button(1, SDL_GAMEPAD_BUTTON_DPAD_UP);
	CHECK(out->size() == 1 && (*out)[0].kind == Kind::Move && (*out)[0].direction == Direction::Up && (*out)[0].down && (*out)[0].by == By::Pad);
	CHECK(ask.Button(1, SDL_GAMEPAD_BUTTON_DPAD_UP, false).size() == 1 && !ask.out[0].down);
	CHECK(ask.Button(1, SDL_GAMEPAD_BUTTON_RIGHT_SHOULDER).size() == 1 && ask.out[0].kind == Kind::Tab && ask.out[0].down);
	CHECK(ask.Button(1, SDL_GAMEPAD_BUTTON_LEFT_SHOULDER).size() == 1 && !ask.out[0].down);
	CHECK(ask.Button(1, SDL_GAMEPAD_BUTTON_RIGHT_SHOULDER, false).empty());
	CHECK(ask.Button(1, SDL_GAMEPAD_BUTTON_START).empty());

	CHECK(ask.Axis(1, SDL_GAMEPAD_AXIS_LEFTY, 0.4f).empty());
	CHECK(ask.Axis(1, SDL_GAMEPAD_AXIS_LEFTY, 0.7f).size() == 1 && ask.out[0].direction == Direction::Down && ask.out[0].down);
	CHECK(ask.Axis(1, SDL_GAMEPAD_AXIS_LEFTY, 0.45f).empty()); // still held
	CHECK(ask.Axis(1, SDL_GAMEPAD_AXIS_LEFTX, -0.9f).size() == 2); // one is let go, the other begins
	CHECK(!ask.out[0].down && ask.out[0].direction == Direction::Down && ask.out[1].down && ask.out[1].direction == Direction::Left);
	ask.Axis(1, SDL_GAMEPAD_AXIS_LEFTY, 0);
	CHECK(ask.Axis(1, SDL_GAMEPAD_AXIS_LEFTX, 0).size() == 1 && !ask.out[0].down && ask.out[0].direction == Direction::Left);
	CHECK(ask.Axis(1, SDL_GAMEPAD_AXIS_RIGHTY, 0.1f).empty());
	CHECK(ask.Axis(1, SDL_GAMEPAD_AXIS_RIGHTY, -1).size() == 1 && ask.out[0].kind == Kind::ScrollSpeed && ask.out[0].y < 0);
	CHECK(ask.Axis(1, SDL_GAMEPAD_AXIS_RIGHTY, 0.05f).size() == 1 && ask.out[0].y == 0);
	CHECK(ask.Axis(1, SDL_GAMEPAD_AXIS_LEFT_TRIGGER, 1).empty());
	SDL_Event e     = {};
	e.type          = SDL_EVENT_GAMEPAD_REMOVED;
	e.gdevice.which = 1;
	CHECK(ask(e).size() == 1 && ask.out[0].kind == Kind::LetGo);
}

// Pads of the three kinds, attached by SDL's own means.
void NamesOnPads() {
	SDL_SetHint(SDL_HINT_JOYSTICK_HIDAPI, "0");
	SDL_SetHint(SDL_HINT_VIDEO_DRIVER, "dummy");
	if (!SDL_Init(SDL_INIT_GAMEPAD)) {
		std::printf("no pads here: %s\n", SDL_GetError());
		return;
	}
	struct {
		SDL_GamepadType   type;
		Uint16            vendor;
		Uint16            product;
		PadLook           kind;
		SDL_GamepadButton press;
		SDL_GamepadButton back;
		SDL_GamepadButton erase;
	} const pads[] = {
		{SDL_GAMEPAD_TYPE_XBOXONE, 0x045e, 0x0b12, PadLook::Xbox, SDL_GAMEPAD_BUTTON_SOUTH, SDL_GAMEPAD_BUTTON_EAST, SDL_GAMEPAD_BUTTON_WEST},
		{SDL_GAMEPAD_TYPE_PS5, 0x054c, 0x0ce6, PadLook::PlayStation, SDL_GAMEPAD_BUTTON_SOUTH, SDL_GAMEPAD_BUTTON_EAST, SDL_GAMEPAD_BUTTON_WEST},
		{SDL_GAMEPAD_TYPE_NINTENDO_SWITCH_PRO, 0x057e, 0x2009, PadLook::Nintendo, SDL_GAMEPAD_BUTTON_EAST, SDL_GAMEPAD_BUTTON_SOUTH, SDL_GAMEPAD_BUTTON_NORTH},
		{SDL_GAMEPAD_TYPE_STANDARD, 0x28de, 0x1205, PadLook::Steam, SDL_GAMEPAD_BUTTON_SOUTH, SDL_GAMEPAD_BUTTON_EAST, SDL_GAMEPAD_BUTTON_WEST},
	};
	Asked ask;
	for (const auto& p: pads) {
		SDL_VirtualJoystickDesc what;
		SDL_INIT_INTERFACE(&what);
		what.type               = static_cast<Uint16>(SDL_JOYSTICK_TYPE_GAMEPAD);
		what.vendor_id          = p.vendor;
		what.product_id         = p.product;
		what.naxes              = SDL_GAMEPAD_AXIS_COUNT;
		what.nbuttons           = SDL_GAMEPAD_BUTTON_COUNT;
		what.name               = "Not there";
		const SDL_JoystickID id = SDL_AttachVirtualJoystick(&what);
		CHECK(id != 0);
		std::printf("  %04x:%04x is of type %d\n", p.vendor, p.product, static_cast<int>(SDL_GetRealGamepadTypeForID(id)));
		CHECK(ask.Button(id, p.press).size() == 1 && ask.out[0].kind == Kind::Press && ask.out[0].pad == p.kind && ask.events.Look() == p.kind);
		CHECK(ask.Button(id, p.back).size() == 1 && ask.out[0].kind == Kind::Back);
		CHECK(ask.Button(id, p.erase).size() == 1 && ask.out[0].kind == Kind::Text && ask.out[0].character == '\b');
		// Swapped: by its place, and the same on all, for that is what the title gets.
		ask.events.Swap(true);
		CHECK(ask.Button(id, SDL_GAMEPAD_BUTTON_EAST).size() == 1 && ask.out[0].kind == Kind::Press && ask.out[0].pad == p.kind);
		CHECK(ask.Button(id, SDL_GAMEPAD_BUTTON_SOUTH).size() == 1 && ask.out[0].kind == Kind::Back);
		CHECK(ask.Button(id, SDL_GAMEPAD_BUTTON_NORTH).size() == 1 && ask.out[0].kind == Kind::Text && ask.out[0].character == '\b');
		CHECK(ask.Button(id, SDL_GAMEPAD_BUTTON_WEST).empty() && ask.Button(id, SDL_GAMEPAD_BUTTON_DPAD_UP).size() == 1);
		ask.events.Swap(false);
	}
	SDL_Quit();
}
// The mark on the empty page is drawn by numbers of its own: they must be those of the icon.
void MarkAndIcon() {
	SDL_Surface* file = SDL_LoadPNG(ICON_DIR "/kytylink-512.png");
	CHECK(file != nullptr);
	SDL_Surface* icon = SDL_ConvertSurface(file, SDL_PIXELFORMAT_ABGR8888);
	CHECK(icon != nullptr && icon->w == 512 && icon->h == 512);
	MadeUpData data;
	Pages      pages(data);
	ImGui::SetCurrentContext(pages.Context());
	{
		constexpr int WIDTH  = 1280 * 4;
		constexpr int HEIGHT = 720 * 4;
		Raster        raster;
		raster.Textures(pages.Frame(WIDTH, HEIGHT, 1'000'000));
		std::vector<uint32_t> drawn;
		raster.Draw(pages.Frame(WIDTH, HEIGHT, 1'100'000), WIDTH, HEIGHT, 0xFF000000, drawn);
		Rect mark;
		for (const auto& e: pages.Elements()) {
			mark = e.look == Look::Mark ? e.rect : mark;
		}
		CHECK(mark.w > 0);
		int other = 0;
		for (int y = 0; y < 512; y++) {
			for (int x = 0; x < 512; x++) {
				const auto*    row  = static_cast<const uint8_t*>(icon->pixels) + static_cast<ptrdiff_t>(y) * icon->pitch;
				const uint8_t* want = row + static_cast<ptrdiff_t>(x) * 4;
				const float    side = mark.w * pages.Scale() / 512;
				const int      px   = static_cast<int>(mark.x * pages.Scale() + (static_cast<float>(x) + 0.5f) * side);
				const int      py   = static_cast<int>(mark.y * pages.Scale() + (static_cast<float>(y) + 0.5f) * side);
				const uint32_t have = drawn[static_cast<size_t>(py) * WIDTH + static_cast<size_t>(px)];
				other += want[3] == 255 && std::abs(static_cast<int>(have & 255) - want[0]) > 100 ? 1 : 0; // (the red of the ground is 15, the mark's 255)
			}
		}
		std::printf("  the mark: %d of 262144 pixels are not as in the icon\n", other);
		CHECK(other < 1000); // its edges
	}
	ImGui::SetCurrentContext(pages.Context());
	SDL_DestroySurface(icon);
	SDL_DestroySurface(file);
#ifdef _WIN32
	CHECK(FindResourceA(nullptr, MAKEINTRESOURCEA(1), MAKEINTRESOURCEA(14)) != nullptr); // RT_GROUP_ICON
#endif
	CHECK(std::string(SDL_GetHint(SDL_HINT_ASSERT)) == "abort");
}
} // namespace

int main(int argc, char** argv) {
	NoErrorWindows();
	SDL_SetHintWithPriority(SDL_HINT_ASSERT, "abort", SDL_HINT_OVERRIDE); // SDL has a window of its own for that
	Keys();
	HeldOptions();
	Mouse();
	Fingers();
	FingersAsMouse();
	PadAndSticks();
	MarkAndIcon();
	if (argc > 1 && std::string(argv[1]) == "pads") {
		NamesOnPads();
	}
	std::printf("all right\n");
	return 0;
}
