// SdlPads whole, between SDL and a session: with SDL's own pads that are not there, and its sound driver that writes into a file. All drivers for real pads
// are switched off, and if SDL sees a pad all the same the test ends before it opens anything.
//
// "pads_sdl_tests places" only prints how many sound devices the system has and of how many it says which box they belong to. It opens none.
// "pads_sdl_tests box <path>" says the same of the interface of any device, without touching it.
#include "app/pads/sdlPads.h"
#include "app/ui/sdlEvents.h"

#include "transport/sleeper.h"

#include "made-up-parts.h"
#include "own-name.h"
#include "pads-check.h"

#include <SDL3/SDL.h>

#include <atomic>
#include <cmath>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <functional>
#include <iterator>
#include <map>
#include <memory>
#include <numbers>
#include <string>
#include <vector>

#ifdef __linux__
#include <unistd.h>
#endif

using namespace KytyLink;

namespace {

const std::string PLAYED = OwnName("pads-played.raw");
const std::string HEARD  = OwnName("pads-heard.raw");

bool Until(const std::function<bool()>& is_so, uint32_t most_ms = 5000) {
	const uint64_t end = NowUs() + uint64_t {most_ms} * 1000;
	while (!is_so()) {
		if (NowUs() > end) {
			return false;
		}
		SDL_Delay(1);
	}
	return true;
}

// Long enough that what must not happen would have happened.
void Rest() {
	SDL_Delay(60);
}

struct Kind {
	uint16_t    maker = 0x045e, product = 0x0b12;
	const char* name    = "Made-up pad";
	bool        effects = false, light = false, motion = false;
	int         surfaces = 0, fingers = 2;
};
const Kind XBOX {};
const Kind DUALSENSE {0x054c, 0x0ce6, "Made-up DualSense", true, true, true, 1};

// A pad that is not there, and all that was sent to it.
class VirtualPad {
public:
	explicit VirtualPad(const Kind& kind) {
		SDL_VirtualJoystickDesc desc;
		SDL_INIT_INTERFACE(&desc);
		const std::array<SDL_VirtualJoystickTouchpadDesc, 2> surfaces {{{static_cast<Uint16>(kind.fingers), {}}, {static_cast<Uint16>(kind.fingers), {}}}};
		const std::array<SDL_VirtualJoystickSensorDesc, 2>   sensors {{{SDL_SENSOR_GYRO, 250}, {SDL_SENSOR_ACCEL, 250}}};
		desc.type              = SDL_JOYSTICK_TYPE_GAMEPAD;
		desc.vendor_id         = kind.maker;
		desc.product_id        = kind.product;
		desc.naxes             = SDL_GAMEPAD_AXIS_COUNT;
		desc.nbuttons          = SDL_GAMEPAD_BUTTON_COUNT;
		desc.name              = kind.name;
		desc.ntouchpads        = static_cast<Uint16>(kind.surfaces);
		desc.touchpads         = surfaces.data();
		desc.nsensors          = kind.motion ? 2 : 0;
		desc.sensors           = sensors.data();
		desc.userdata          = this;
		desc.Rumble            = [](void* self, Uint16 low, Uint16 high) { return Of(self).Note([&](VirtualPad& p) { p.turns.push_back({low, high}); }); };
		desc.SetSensorsEnabled = [](void* self, bool on) { return Of(self).Note([&](VirtualPad& p) { p.listens = on; }); };
		if (kind.light) {
			desc.SetLED = [](void* self, Uint8 r, Uint8 g, Uint8 b) { return Of(self).Note([&](VirtualPad& p) { p.lights.push_back({r, g, b}); }); };
		}
		if (kind.effects) {
			desc.SendEffect = [](void* self, const void* data, int size) {
				const auto* bytes = static_cast<const uint8_t*>(data);
				return Of(self).Note([&](VirtualPad& p) { p.effects.emplace_back(bytes, bytes + size); });
			};
		}
		id  = SDL_AttachVirtualJoystick(&desc);
		joy = SDL_OpenJoystick(id);
		CHECK(id != 0 && joy != nullptr);
	}
	~VirtualPad() { Unplug(); }
	VirtualPad(const VirtualPad&)            = delete;
	VirtualPad& operator=(const VirtualPad&) = delete;

	void Unplug() {
		if (joy != nullptr) {
			SDL_CloseJoystick(std::exchange(joy, nullptr));
			SDL_DetachVirtualJoystick(id);
		}
	}
	void Button(SDL_GamepadButton b, bool down) const {
		SDL_SetJoystickVirtualButton(joy, b, down);
		SDL_UpdateJoysticks(); // each one is a report of its own
	}
	void Axis(SDL_GamepadAxis a, int value) const { SDL_SetJoystickVirtualAxis(joy, a, static_cast<Sint16>(value)); }
	void Touch(int surface, int finger, bool down, float x, float y) const {
		SDL_SetJoystickVirtualTouchpad(joy, surface, finger, down, x, y, down ? 1.0f : 0.0f);
		SDL_UpdateJoysticks();
	}

	template <typename T>
	T With(const std::function<T(VirtualPad&)>& look) {
		const std::lock_guard lock(mutex);
		return look(*this);
	}
	Motors Turns() {
		return With<Motors>([](VirtualPad& p) { return p.turns.empty() ? Motors {} : p.turns.back(); });
	}
	std::vector<std::vector<uint8_t>> TakeEffects() {
		return With<std::vector<std::vector<uint8_t>>>([](VirtualPad& p) { return std::exchange(p.effects, {}); });
	}

	SDL_JoystickID                      id  = 0;
	SDL_Joystick*                       joy = nullptr;
	std::mutex                          mutex;
	std::vector<Motors>                 turns;
	std::vector<std::array<uint8_t, 3>> lights;
	std::vector<std::vector<uint8_t>>   effects;
	bool                                listens = false;

private:
	static VirtualPad& Of(void* self) { return *static_cast<VirtualPad*>(self); }
	template <typename F>
	bool Note(F&& what) {
		const std::lock_guard lock(mutex);
		what(*this);
		return true;
	}
};

// Says of SDL's file that it is some pad's sound device.
class MadeUpPlaces final: public SoundPlaces {
public:
	size_t Devices(std::span<SoundDevice> into) override {
		const std::lock_guard lock(mutex);
		std::ranges::copy(devices, into.begin());
		return devices.size();
	}
	BoxId BoxOf(uint32_t pad) override {
		const std::lock_guard lock(mutex);
		return boxes[pad];
	}
	bool HasHeadphones(uint32_t) override { return headphones; }
	void Done(uint32_t) override { done++; }

	std::mutex                mutex;
	std::vector<SoundDevice>  devices;
	std::map<uint32_t, BoxId> boxes;
	std::atomic<bool>         headphones = false;
	std::atomic<int>          done       = 0;
};

// Ways to controllers that are not there. What was sent to each is kept, by its place in the order in which they were opened.
class MadeUpPorts final: public GripPorts {
public:
	struct One {
		std::vector<std::vector<uint8_t>> sent;
		std::string                       path;
		bool                              open  = true;
		bool                              takes = true;
		std::atomic<bool>                 hangs = false; // what is sent does not come back
		std::atomic<bool>                 inside = false;
	};

	std::unique_ptr<GripPort> Open(const GripPlace& place, GripFault& why) override {
		const std::lock_guard lock(mutex);
		asked = place;
		why   = fault;
		if (fault != GripFault::None) {
			return nullptr;
		}
		all.push_back(std::make_shared<One>());
		all.back()->path = place.path;
		return std::make_unique<Port>(*this, all.back());
	}
	std::string ReceiverOf(const std::string& path) override { return path.substr(0, path.find('/')); } // (a pad of SDL's that is not there has no path)
	size_t      Count(size_t which, uint8_t id, int second = -1) {
		const std::lock_guard lock(mutex);
		return which >= all.size() ? 0 : static_cast<size_t>(std::ranges::count_if(all[which]->sent, [&](const auto& r) { return r[0] == id && (second < 0 || r[1] == second); }));
	}
	size_t Opened() {
		const std::lock_guard lock(mutex);
		return all.size();
	}

	std::mutex                        mutex;
	GripFault                         fault = GripFault::None;
	GripPlace                         asked; // the last one
	std::vector<std::shared_ptr<One>> all;

private:
	class Port final: public GripPort {
	public:
		Port(MadeUpPorts& of, std::shared_ptr<One> one): m_of(of), m_one(std::move(one)) {}
		~Port() override {
			const std::lock_guard lock(m_of.mutex);
			m_one->open = false;
		}
		bool Write(std::span<const uint8_t> report) override {
			const auto one = m_one;
			bool       well = false;
			one->inside     = true;
			{
				const std::lock_guard lock(m_of.mutex);
				one->sent.emplace_back(report.begin(), report.end());
				well = one->takes;
			}
			while (one->hangs) {
				SDL_Delay(1);
			}
			one->inside = false;
			return well;
		}

	private:
		MadeUpPorts&         m_of;
		std::shared_ptr<One> m_one;
	};
};
SystemGripPorts NONE; // a made-up pad has no path, so this one opens nothing

// A session, the pads and their places.
struct Desk {
	MadeUpPlaces   places;
	MadeUpPadsLink link;
	SdlPads        pads;
	Error          error;

	explicit Desk(bool to_title = true): Desk(to_title, NONE, {}) {}
	Desk(bool to_title, GripPorts& ports, const PadSettings& settings = {.grips = true}, const std::filesystem::path& hid = "made-up, and not there", const std::filesystem::path& mark = {})
	    : pads(places, std::shared_ptr<GripPorts>(std::shared_ptr<void>(), &ports)) {
		pads.HidFolders(hid / "listed", hid / "dev");
		pads.Set(settings);
		pads.KeepGripMark(mark);
		link.Connect();
		pads.ToTitle(to_title);
		CHECK(pads.Begin(link, error));
	}
	~Desk() { pads.End(); }

	bool     Is(uint8_t pad) { return link.Of(pad).description.has_value(); }
	PadState Last(uint8_t pad) {
		const auto states = link.Of(pad).states;
		return states.empty() ? PadState {} : states.back();
	}
	int Count() {
		int n = 0;
		for (uint8_t i = 0; i < MAX_PADS; i++) {
			n += Is(i) ? 1 : 0;
		}
		return n;
	}
};

void PushKey(SDL_Scancode key, bool down, SDL_Keymod mod = SDL_KMOD_NONE) {
	SDL_Event e    = {};
	e.type         = down ? SDL_EVENT_KEY_DOWN : SDL_EVENT_KEY_UP;
	e.key.scancode = key;
	e.key.down     = down;
	e.key.mod      = mod;
	SDL_PushEvent(&e);
}

void ComingAndGoing() {
	Desk       desk;
	VirtualPad dualsense(DUALSENSE);
	CHECK(Until([&] { return desk.Is(0); }));
	const PadDescription is = *desk.link.Of(0).description;
	CHECK(is.maker == 0x054c && is.product == 0x0ce6 && is.type == SDL_GAMEPAD_TYPE_PS5 && std::strcmp(is.name.data(), "Made-up DualSense") == 0 && is.way == PadWay::Direct);
	// (no battery: SDL's made-up pads have none. No waveform: no sound device is its own.)
	CHECK(is.can == (PAD_TOUCHPAD | PAD_GYRO | PAD_TRIGGER_EFFECTS | PAD_HAPTICS | PAD_LIGHT_BAR | PAD_MOTORS | PAD_PLAYER_LIGHTS | PAD_MUTE_LIGHT));
	VirtualPad xbox(XBOX);
	CHECK(Until([&] { return desk.Is(1); }) && desk.link.Of(1).description->can == (PAD_MOTORS | PAD_HAPTICS));
	CHECK(desk.link.Of(1).description->type == SDL_GAMEPAD_TYPE_XBOXONE && desk.link.Of(1).states.size() == 1); // and what it is like now
	CHECK(Until([&] { return desk.pads.Now().pads == 2; }) && !desk.pads.Now().keyboard && !desk.pads.Now().other_way);
	dualsense.Unplug();
	CHECK(Until([&] { return !desk.Is(0); }) && desk.Is(1));
	const VirtualPad other({0x057e, 0x2009, "Another"});
	CHECK(Until([&] { return desk.Is(2); }) && !desk.Is(0)); // 0 is not given away so soon
	const VirtualPad again(DUALSENSE);
	CHECK(Until([&] { return desk.Is(0); }) && desk.Count() == 3); // it was its own

	// Another connection hears of all of them anew, and presses count from 0.
	xbox.Button(SDL_GAMEPAD_BUTTON_SOUTH, true);
	CHECK(Until([&] { return desk.Last(1).presses[0] == 1; }));
	desk.link.End();
	Rest();
	desk.link.Connect();
	CHECK(Until([&] { return desk.Count() == 3; }) && Until([&] { return !desk.link.Of(1).states.empty(); }));
	Rest();
	CHECK(desk.Last(1).presses[0] == 0 && desk.Last(1).held == 0);
	xbox.Button(SDL_GAMEPAD_BUTTON_SOUTH, false);
	xbox.Button(SDL_GAMEPAD_BUTTON_SOUTH, true);
	CHECK(Until([&] { return desk.Last(1).presses[0] == 1 && desk.Last(1).held == 1; }));
	desk.pads.End();
	CHECK(desk.Count() == 0);
	CHECK(desk.pads.Begin(desk.link, desk.error) && Until([&] { return desk.Count() == 3; })); // once more
}

void Many() {
	Desk                                     desk;
	std::vector<std::unique_ptr<VirtualPad>> all;
	for (int i = 0; i < 18; i++) {
		all.push_back(std::make_unique<VirtualPad>(Kind {.product = static_cast<uint16_t>(0x0b12), .name = "One of many"}));
	}
	CHECK(Until([&] { return desk.Count() == MAX_PADS; }));
	Rest();
	CHECK(desk.pads.Now().pads == MAX_PADS);
	for (auto& pad: all) { // whoever has a number is heard
		pad->Button(SDL_GAMEPAD_BUTTON_NORTH, true);
	}
	CHECK(Until([&] {
		int n = 0;
		for (uint8_t i = 0; i < MAX_PADS; i++) {
			n += desk.Last(i).IsHeld(PadButton::North) ? 1 : 0;
		}
		return n == MAX_PADS;
	}));
	all.erase(all.begin(), all.begin() + 2);
	CHECK(Until([&] { return desk.Count() == MAX_PADS && desk.pads.Now().pads == MAX_PADS; })); // those that waited have a place now
}

void States() {
	Desk             desk;
	const VirtualPad pad(DUALSENSE);
	CHECK(Until([&] { return desk.Is(0); }));
	// Pressed and let go again within microseconds: whoever only looks at the pad now and then sees none of it.
	for (int i = 0; i < 200; i++) {
		pad.Button(SDL_GAMEPAD_BUTTON_EAST, true);
		pad.Button(SDL_GAMEPAD_BUTTON_EAST, false);
	}
	CHECK(Until([&] { return desk.Last(0).presses[1] == 200 && desk.Last(0).held == 0; }));
	for (int b = 0; b < SDL_GAMEPAD_BUTTON_COUNT; b++) {
		if (b != SDL_GAMEPAD_BUTTON_BACK) {
			pad.Button(static_cast<SDL_GamepadButton>(b), true);
		}
	}
	CHECK(Until([&] { return desk.Last(0).held == ((1u << SDL_GAMEPAD_BUTTON_COUNT) - 1 - (1u << SDL_GAMEPAD_BUTTON_BACK)); }));

	pad.Axis(SDL_GAMEPAD_AXIS_LEFTX, 100);
	pad.Axis(SDL_GAMEPAD_AXIS_LEFTY, -32768);
	pad.Axis(SDL_GAMEPAD_AXIS_RIGHTX, 32767);
	pad.Axis(SDL_GAMEPAD_AXIS_RIGHTY, -5);
	pad.Axis(SDL_GAMEPAD_AXIS_LEFT_TRIGGER, 32767);
	CHECK(Until([&] { return desk.Last(0).sticks == std::array<int16_t, 4> {100, -32768, 32767, -5} && desk.Last(0).triggers == std::array<uint16_t, 2> {32767, 0}; }));

	for (int i = 0; i < 20; i++) { // tapped
		pad.Touch(0, 0, true, 0.25f, 1);
		pad.Touch(0, 0, false, 0.25f, 1);
	}
	pad.Touch(0, 1, true, 0.5f, 0);
	CHECK(Until([&] {
		const auto t = desk.Last(0).touches;
		return t[0].count == 20 && !t[0].down && t[0].x == 16384 && t[0].y == 65535 && t[1].down && t[1].count == 1 && t[1].x == 32768;
	}));

	const std::array<float, 3> gyro {1, -2, 3}, gravity {0, 9.8f, 0};
	SDL_SendJoystickVirtualSensorData(pad.joy, SDL_SENSOR_GYRO, 7000000, gyro.data(), 3);
	SDL_SendJoystickVirtualSensorData(pad.joy, SDL_SENSOR_ACCEL, 7000000, gravity.data(), 3);
	CHECK(Until([&] {
		const auto m = desk.Last(0).motion;
		return m && m->gyro == gyro && m->acceleration == gravity && m->at_us == 7000;
	}));

	// Samples that came between two looks are one, with the mean of them: so whoever adds up what is told has all of the turning.
	const size_t began = desk.link.Of(0).states.size();
	double       turns = 0;
	for (uint32_t i = 1; i <= 300; i++) {
		const std::array<float, 3> rate {0, static_cast<float>(i % 3) * 2, 0};
		turns += static_cast<double>(rate[1]) * 0.004;
		SDL_SendJoystickVirtualSensorData(pad.joy, SDL_SENSOR_GYRO, 7000000 + i * uint64_t {4000000}, rate.data(), 3);
		if (i % 3 == 0) {
			SDL_Delay(2);
		}
	}
	CHECK(Until([&] { return desk.Last(0).motion->at_us == 1207000; }));
	double   told   = 0;
	uint32_t before = 7000;
	const auto states = desk.link.Of(0).states;
	for (size_t i = began; i < states.size(); i++) {
		told += static_cast<double>(states[i].motion->gyro[1]) * (states[i].motion->at_us - before) / 1e6;
		before = states[i].motion->at_us;
	}
	std::printf("  turned %.4f, told %.4f in %zu states of 300 samples\n", turns, told, states.size() - began);
	CHECK(std::abs(turns - told) < 0.001);

	// What is held when the pages come is let go, and comes back only with a new press.
	desk.pads.ToTitle(false);
	CHECK(Until([&] { return desk.Last(0).held == 0 && desk.Last(0).sticks[0] == 0 && desk.Last(0).triggers[0] == 0 && !desk.Last(0).touches[1].down; }));
	pad.Button(SDL_GAMEPAD_BUTTON_EAST, false);
	pad.Button(SDL_GAMEPAD_BUTTON_EAST, true);
	Rest();
	desk.pads.ToTitle(true);
	CHECK(Until([&] { return desk.Last(0).sticks[0] == 100; }));
	Rest();
	CHECK(desk.Last(0).held == 0 && desk.Last(0).presses[1] == 201 && desk.Last(0).triggers[0] == 0); // (one of them was the row above)
	pad.Button(SDL_GAMEPAD_BUTTON_EAST, false);
	pad.Button(SDL_GAMEPAD_BUTTON_EAST, true);
	CHECK(Until([&] { return desk.Last(0).presses[1] == 202; }));
}

// A and B, and X and Y, as the player wants them. The keyboard has no such letters.
void ButtonsSwapped() {
	Desk             desk;
	const VirtualPad pad(XBOX);
	const auto       bit   = [](PadButton b) { return 1u << static_cast<uint32_t>(b); };
	const auto       swap  = [&](bool on) { desk.pads.Set({.swaps = on}); };
	const auto       press = [&](SDL_GamepadButton b, PadButton is) {
		pad.Button(b, true);
		const bool there = Until([&] { return desk.Last(0).held == bit(is); });
		pad.Button(b, false);
		return Until([&] { return desk.Last(0).held == 0; }) && there;
	};
	CHECK(Until([&] { return desk.Is(0); }));
	CHECK(press(SDL_GAMEPAD_BUTTON_SOUTH, PadButton::South));
	swap(true);
	Rest();
	CHECK(press(SDL_GAMEPAD_BUTTON_SOUTH, PadButton::East) && press(SDL_GAMEPAD_BUTTON_EAST, PadButton::South) && press(SDL_GAMEPAD_BUTTON_WEST, PadButton::North) &&
	      press(SDL_GAMEPAD_BUTTON_NORTH, PadButton::West) && press(SDL_GAMEPAD_BUTTON_START, PadButton::Start) && press(SDL_GAMEPAD_BUTTON_DPAD_UP, PadButton::Up));
	const VirtualPad second(DUALSENSE); // one that comes later
	CHECK(Until([&] { return desk.Is(1); }));
	second.Button(SDL_GAMEPAD_BUTTON_EAST, true);
	CHECK(Until([&] { return desk.Last(1).held == bit(PadButton::South); }));
	// It is changed while one is held, as the button is that changes it on the page: nothing stays held, and the next press counts.
	desk.pads.ToTitle(false);
	Rest();
	pad.Button(SDL_GAMEPAD_BUTTON_EAST, true);
	Rest();
	swap(false);
	Rest();
	pad.Button(SDL_GAMEPAD_BUTTON_EAST, false);
	desk.pads.ToTitle(true);
	Rest();
	CHECK(desk.Last(0).held == 0 && press(SDL_GAMEPAD_BUTTON_SOUTH, PadButton::South) && press(SDL_GAMEPAD_BUTTON_EAST, PadButton::East));
	// While the title has it: the same one is held on under its other name.
	pad.Button(SDL_GAMEPAD_BUTTON_EAST, true);
	CHECK(Until([&] { return desk.Last(0).held == bit(PadButton::East); }));
	swap(true);
	CHECK(Until([&] { return desk.Last(0).held == bit(PadButton::South); }));
	pad.Button(SDL_GAMEPAD_BUTTON_EAST, false);
	CHECK(Until([&] { return desk.Last(0).held == 0; }));
}

void TwoSurfaces() {
	Desk             desk;
	const VirtualPad pad({.product = 0x0b13, .name = "Two touchpads", .surfaces = 2, .fingers = 1});
	CHECK(Until([&] { return desk.Is(0); }) && (desk.link.Of(0).description->can & PAD_TOUCHPAD) != 0);
	pad.Touch(0, 0, true, 1, 0);
	pad.Touch(1, 0, true, 1, 0);
	CHECK(Until([&] { return desk.Last(0).touches[0].down && desk.Last(0).touches[0].x == 32768 && desk.Last(0).touches[1].down && desk.Last(0).touches[1].x == 65535; }));
}

// Both of Valve's pads that have two: each is half of the title's one, and either can press it.
void Clicks() {
	for (const uint16_t product: {0x1205, 0x1302}) {
		Desk             desk;
		const VirtualPad pad({.maker = VALVE, .product = product, .name = "Two that can be pressed", .surfaces = 2, .fingers = 1});
		CHECK(Until([&] { return desk.Is(0); }));
		Rest();
		const auto is = [&](bool held, uint8_t presses) {
			return Until([&] {
				const PadState s = desk.Last(0);
				return s.IsHeld(PadButton::Touchpad) == held && s.presses[static_cast<size_t>(PadButton::Touchpad)] == presses;
			});
		};
		pad.Touch(1, 0, true, 0.5f, 0.5f);
		pad.Button(SDL_GAMEPAD_BUTTON_MISC2, true); // the right one
		CHECK(is(true, 1) && desk.Last(0).touches[1].down && desk.Last(0).touches[1].x == 49151 && !desk.Last(0).IsHeld(PadButton::Misc2));
		pad.Button(SDL_GAMEPAD_BUTTON_TOUCHPAD, true);
		pad.Button(SDL_GAMEPAD_BUTTON_MISC2, false);
		Rest();
		CHECK(is(true, 1)); // as long as either is pressed
		pad.Button(SDL_GAMEPAD_BUTTON_TOUCHPAD, false);
		CHECK(is(false, 1));
		pad.Button(SDL_GAMEPAD_BUTTON_TOUCHPAD, true);
		CHECK(is(true, 2));
		CHECK(desk.Last(0).presses[static_cast<size_t>(PadButton::Misc2)] == 0);
	}
	Desk             desk; // another maker's extra button stays what it is
	const VirtualPad pad({.product = 0x0b13, .name = "Two touchpads", .surfaces = 2, .fingers = 1});
	CHECK(Until([&] { return desk.Is(0); }));
	Rest();
	pad.Button(SDL_GAMEPAD_BUTTON_MISC2, true);
	CHECK(Until([&] { return desk.Last(0).IsHeld(PadButton::Misc2); }) && !desk.Last(0).IsHeld(PadButton::Touchpad));
}

// A Steam Deck held at 60 degrees that is turned to the left in the room by 2 rad/s, with each of the settings. Another pad says what its sensor says.
void DeckInTheHands() {
	for (const bool deck: {true, false}) {
		Desk             desk;
		const VirtualPad pad({.maker = VALVE, .product = deck ? uint16_t {0x1205} : uint16_t {0x1302}, .name = "With motion", .motion = true, .surfaces = 2, .fingers = 1});
		CHECK(Until([&] { return desk.Is(0) && desk.pads.Now().deck == deck; }));
		CHECK(!desk.pads.HeldAt());
		Rest();
		constexpr std::array<float, 3> gyro {0.1f, 1, -1.7320508f}, gravity {0, 4.903325f, -8.4928079f};
		uint64_t                       at   = 0;
		const auto                     says = [&](const std::array<float, 3>& turns, const std::array<float, 3>& up) {
			const auto is_at = [](const std::array<float, 3>& a, const std::array<float, 3>& b) { return std::abs(a[0] - b[0]) < 0.01f && std::abs(a[1] - b[1]) < 0.01f && std::abs(a[2] - b[2]) < 0.01f; };
			for (int i = 0; i < 100; i++) {
				at += 4000000;
				SDL_SendJoystickVirtualSensorData(pad.joy, SDL_SENSOR_GYRO, at, gyro.data(), 3);
				SDL_SendJoystickVirtualSensorData(pad.joy, SDL_SENSOR_ACCEL, at, gravity.data(), 3);
				SDL_Delay(1);
			}
			return Until([&] {
				const auto m = desk.Last(0).motion;
				return m && is_at(m->gyro, turns) && is_at(m->acceleration, up);
			});
		};
		constexpr std::array<float, 3> quarter {0.1f, 1.7320508f, 1}, up {0, 8.4928079f, 4.903325f};
		CHECK(deck ? says(quarter, up) : says(gyro, gravity)); // Yaw is the first
		const auto held = desk.pads.HeldAt();
		CHECK(deck ? held && std::abs(*held - 60) <= 8 : !held);
		desk.pads.Set({.gyro = GyroAim::Player});
		Rest();
		CHECK(deck ? says({0.1f, 2, 1}, up) : says(gyro, gravity));
		desk.pads.Set({.gyro = GyroAim::Roll});
		Rest();
		CHECK(says(gyro, gravity));
	}
}

// Single: the left one is all of a title's touchpad, and the right one nothing.
void OneTrackpad() {
	for (const uint16_t product: {0x1205, 0x1302}) {
		Desk             desk;
		const VirtualPad pad({.maker = VALVE, .product = product, .name = "Two trackpads", .surfaces = 2, .fingers = 2});
		CHECK(Until([&] { return desk.Is(0) && desk.pads.Now().trackpads; }) && desk.pads.Now().clicks == (product != 0x1205));
		Rest();
		const auto touched = [&](size_t finger, bool down, uint16_t x) {
			return Until([&] {
				const auto t = desk.Last(0).touches[finger];
				return t.down == down && (!down || t.x == x);
			});
		};
		const auto held = [&](bool is) { return Until([&] { return desk.Last(0).IsHeld(PadButton::Touchpad) == is; }); };
		pad.Touch(0, 0, true, 0.5f, 0.5f);
		pad.Touch(1, 0, true, 0.5f, 0.5f);
		pad.Button(SDL_GAMEPAD_BUTTON_MISC2, true);
		CHECK(touched(0, true, 16384) && touched(1, true, 49151) && held(true));
		desk.pads.Set({.one_trackpad = true}); // with fingers down
		CHECK(touched(0, false, 0) && touched(1, false, 0) && held(false));
		pad.Button(SDL_GAMEPAD_BUTTON_MISC2, false);
		pad.Touch(1, 0, true, 0.25f, 0.5f);
		pad.Button(SDL_GAMEPAD_BUTTON_MISC2, true);
		Rest();
		CHECK(touched(0, false, 0) && touched(1, false, 0) && held(false));
		pad.Touch(0, 0, true, 0.75f, 0.5f);
		pad.Touch(0, 1, true, 0.25f, 0.5f);
		pad.Button(SDL_GAMEPAD_BUTTON_TOUCHPAD, true);
		CHECK(touched(0, true, 49151) && touched(1, true, 16384) && held(true));
		desk.pads.Set({});
		CHECK(touched(0, false, 0) && touched(1, false, 0) && held(false));
		pad.Button(SDL_GAMEPAD_BUTTON_TOUCHPAD, false);
		pad.Touch(0, 0, true, 0.5f, 0.5f);
		CHECK(touched(0, true, 16384) && held(false));
	}
	Desk desk; // another maker's two are not meant by it
	desk.pads.Set({.one_trackpad = true});
	const VirtualPad pad({.product = 0x0b13, .name = "Two touchpads", .surfaces = 2, .fingers = 1});
	CHECK(Until([&] { return desk.Is(0); }) && !desk.pads.Now().trackpads);
	Rest();
	pad.Touch(1, 0, true, 1, 0);
	CHECK(Until([&] { return desk.Last(0).touches[1].down && desk.Last(0).touches[1].x == 65535; }));
}

// What a Steam Controller is sent when its trackpads are pressed.
void ClicksAreFelt() {
	const auto pressed = [](const VirtualPad& pad, SDL_GamepadButton which) {
		pad.Button(which, true);
		pad.Button(which, false);
	};
	{
		MadeUpPorts ports;
		Desk        desk(true, ports, {.click = 100});
		VirtualPad  pad({.maker = VALVE, .product = 0x1304, .name = "Its trackpads click", .surfaces = 2, .fingers = 1});
		CHECK(Until([&] { return desk.Is(0) && desk.pads.Now().clicks; }));
		Rest();
		CHECK(ports.Opened() == 0); // nothing before the first click
		const auto sent = [&](size_t which, const std::vector<std::vector<uint8_t>>& is) {
			const bool well = Until([&] {
				const std::lock_guard lock(ports.mutex);
				return ports.all.size() > which && ports.all[which]->sent.size() >= is.size();
			});
			const std::lock_guard lock(ports.mutex);
			return well && std::exchange(ports.all[which]->sent, {}) == is;
		};
		pressed(pad, SDL_GAMEPAD_BUTTON_TOUCHPAD);
		CHECK(sent(0, {{0x82, 1, 1, 0}, {0x82, 1, 1, 0xfa}})); // -6 dB when it is let go
		desk.pads.Set({.click = 50});
		Rest();
		pressed(pad, SDL_GAMEPAD_BUTTON_MISC2);
		CHECK(sent(0, {{0x82, 2, 1, 0xfa}, {0x82, 2, 1, 0xf4}}) && ports.Opened() == 1 && ports.asked.product == 0x1304);
		const auto none = [&]() {
			Rest();
			const std::lock_guard lock(ports.mutex);
			return ports.all[0]->sent.empty();
		};
		desk.pads.Set({.click = 0});
		Rest();
		pressed(pad, SDL_GAMEPAD_BUTTON_TOUCHPAD);
		CHECK(none());
		desk.pads.Set({.one_trackpad = true, .click = 100});
		Rest();
		pressed(pad, SDL_GAMEPAD_BUTTON_MISC2); // it is nothing then
		CHECK(none());
		desk.pads.ToTitle(false); // the pages have it
		Rest();
		pressed(pad, SDL_GAMEPAD_BUTTON_TOUCHPAD);
		CHECK(none());
		desk.pads.ToTitle(true);
		Rest();
		pressed(pad, SDL_GAMEPAD_BUTTON_TOUCHPAD);
		CHECK(sent(0, {{0x82, 1, 1, 0}, {0x82, 1, 1, 0xfa}}));
		pad.Unplug();
		CHECK(Until([&] {
			const std::lock_guard lock(ports.mutex);
			return !ports.all[0]->open;
		}));
		const VirtualPad next({.maker = VALVE, .product = 0x1302, .name = "Another one", .surfaces = 2, .fingers = 1});
		CHECK(Until([&] { return desk.pads.Now().clicks; }));
		Rest();
		pressed(next, SDL_GAMEPAD_BUTTON_TOUCHPAD);
		CHECK(sent(1, {{0x82, 1, 1, 0}, {0x82, 1, 1, 0xfa}}));
	}
	for (const uint16_t product: {0x1205, 0x1303}) { // a Steam Deck's: Steam does it. By Bluetooth: nobody knows
		MadeUpPorts      ports;
		Desk             desk(true, ports, {.click = 100});
		const VirtualPad pad({.maker = VALVE, .product = product, .name = "It is not ours to click", .surfaces = 2, .fingers = 1});
		CHECK(Until([&] { return desk.Is(0) && desk.pads.Now().trackpads; }) && !desk.pads.Now().clicks);
		Rest();
		pressed(pad, SDL_GAMEPAD_BUTTON_TOUCHPAD);
		CHECK(Until([&] { return desk.Last(0).presses[static_cast<size_t>(PadButton::Touchpad)] == 1; }));
		Rest();
		CHECK(ports.Opened() == 0);
	}
	{ // One that does not answer holds up neither its buttons nor the end.
		MadeUpPorts      ports;
		uint64_t         began = 0;
		{
			Desk             desk(true, ports, {.click = 100});
			const VirtualPad pad({.maker = VALVE, .product = 0x1302, .name = "It hangs", .surfaces = 2, .fingers = 1});
			CHECK(Until([&] { return desk.Is(0); }));
			Rest();
			pressed(pad, SDL_GAMEPAD_BUTTON_TOUCHPAD);
			CHECK(Until([&] { return ports.Count(0, 0x82) == 2; }));
			ports.all[0]->hangs = true;
			for (int i = 0; i < 20; i++) {
				pressed(pad, SDL_GAMEPAD_BUTTON_TOUCHPAD);
			}
			CHECK(Until([&] { return desk.Last(0).presses[static_cast<size_t>(PadButton::Touchpad)] == 21; }));
			began = NowUs();
		}
		CHECK(NowUs() - began < 2000000 && ports.Count(0, 0x82) == 3);
		ports.all[0]->hangs = false;
		CHECK(Until([&] { return !ports.all[0]->inside; }));
		Rest();
		CHECK(ports.Count(0, 0x82) == 3); // and what had waited is not sent any more
	}
	CHECK((ClickTicks::Report(false, true, 200) == std::array<uint8_t, 4> {0x82, 1, 1, 6}) && (ClickTicks::Report(true, false, 25) == std::array<uint8_t, 4> {0x82, 2, 1, 0xee}));
}

void ChordAndKeys() {
	Desk desk;
	PushKey(SDL_SCANCODE_ESCAPE, true);
	CHECK(Until([&] { return desk.pads.TakePanelChord(); }) && !desk.pads.TakePanelChord());
	Rest();
	CHECK(desk.Count() == 0); // Escape is no pad
	PushKey(SDL_SCANCODE_SPACE, true, SDL_KMOD_LALT);
	Rest();
	CHECK(desk.Count() == 0);
	PushKey(SDL_SCANCODE_SPACE, true);
	CHECK(Until([&] { return desk.Is(0) && desk.Last(0).IsHeld(PadButton::South) && desk.Last(0).presses[0] == 1; }));
	CHECK(desk.link.Of(0).description->can == 0 && std::strcmp(desk.link.Of(0).description->name.data(), "Keyboard and mouse") == 0);
	CHECK(Until([&] { return desk.pads.Now().keyboard; }));
	SDL_Event e   = {};
	e.type        = SDL_EVENT_MOUSE_MOTION;
	e.motion.xrel = 500;
	SDL_PushEvent(&e);
	CHECK(Until([&] { return std::ranges::any_of(desk.link.Of(0).states, [](const PadState& s) { return s.sticks[2] > 10000; }); }));
	CHECK(Until([&] { return desk.Last(0).sticks[2] == 0; })); // the mouse rests
	desk.pads.ToTitle(false);
	CHECK(Until([&] { return desk.Last(0).held == 0; }));
	PushKey(SDL_SCANCODE_ESCAPE, true);
	Rest();
	CHECK(!desk.pads.TakePanelChord()); // the pages take that themselves
	desk.pads.ToTitle(true);

	const VirtualPad pad(XBOX); // a pad comes: the keyboard is none any more, and has not lent it its number
	CHECK(Until([&] { return desk.Is(1) && !desk.Is(0); }) && Until([&] { return !desk.pads.Now().keyboard; }));
	PushKey(SDL_SCANCODE_SPACE, false);
	PushKey(SDL_SCANCODE_SPACE, true);
	Rest();
	CHECK(desk.Count() == 1);
	pad.Button(SDL_GAMEPAD_BUTTON_LEFT_SHOULDER, true);
	pad.Button(SDL_GAMEPAD_BUTTON_RIGHT_SHOULDER, true);
	pad.Button(SDL_GAMEPAD_BUTTON_BACK, true);
	CHECK(Until([&] { return desk.pads.TakePanelChord(); }) && Until([&] { return desk.Last(1).held == 0; }));
	Rest();
	CHECK(desk.Last(1).presses[SDL_GAMEPAD_BUTTON_BACK] == 0 && !desk.pads.TakePanelChord());
	for (int i = 0, seen = 0; i < 100; i++) { // whenever in the thread's own time it comes
		for (const SDL_GamepadButton b: {SDL_GAMEPAD_BUTTON_LEFT_SHOULDER, SDL_GAMEPAD_BUTTON_RIGHT_SHOULDER, SDL_GAMEPAD_BUTTON_BACK}) {
			pad.Button(b, false);
		}
		SDL_DelayNS(static_cast<Uint64>(i) * 10000);
		for (const SDL_GamepadButton b: {SDL_GAMEPAD_BUTTON_LEFT_SHOULDER, SDL_GAMEPAD_BUTTON_RIGHT_SHOULDER, SDL_GAMEPAD_BUTTON_BACK}) {
			pad.Button(b, true);
		}
		seen += Until([&] { return desk.pads.TakePanelChord(); }, 1000) ? 1 : 0;
		CHECK(i != 99 || seen == 100);
	}
	CHECK(desk.Last(1).presses[SDL_GAMEPAD_BUTTON_BACK] == 0);
}

// Another window is in front, and the player wants the controllers to count: they do, and keyboard, mouse and the key that opens the panel do not.
void BehindAnotherWindow() {
	Desk desk;
	PushKey(SDL_SCANCODE_SPACE, true);
	CHECK(Until([&] { return desk.Is(0) && desk.Last(0).IsHeld(PadButton::South); }));
	desk.pads.ToTitle(true, false);
	CHECK(Until([&] { return desk.Last(0).held == 0; }));
	PushKey(SDL_SCANCODE_SPACE, false);
	PushKey(SDL_SCANCODE_SPACE, true);
	PushKey(SDL_SCANCODE_ESCAPE, true);
	SDL_Event e   = {};
	e.type        = SDL_EVENT_MOUSE_MOTION;
	e.motion.xrel = 500;
	SDL_PushEvent(&e);
	Rest();
	CHECK(desk.Last(0).presses[0] == 1 && !desk.pads.TakePanelChord() && std::ranges::all_of(desk.link.Of(0).states, [](const PadState& s) { return s.sticks[2] == 0; }));
	const VirtualPad pad(XBOX);
	CHECK(Until([&] { return desk.Is(1); }));
	pad.Button(SDL_GAMEPAD_BUTTON_EAST, true);
	CHECK(Until([&] { return desk.Last(1).IsHeld(PadButton::East); }));
	desk.pads.ToTitle(true, true); // it is in front again: what a pad holds is held on
	Rest();
	CHECK(desk.Last(1).IsHeld(PadButton::East) && desk.Last(1).presses[1] == 1);
	desk.pads.ToTitle(false, true);
	CHECK(Until([&] { return desk.Last(1).held == 0; }));
}

void SteamInput() {
	Desk             desk;
	desk.pads.End();
	desk.pads.FromSteam(true);
	CHECK(desk.pads.Begin(desk.link, desk.error));
	const VirtualPad direct(DUALSENSE);
	const VirtualPad steams({VALVE, STEAM_VIRTUAL_PAD, "Steam's"});
	CHECK(Until([&] { return desk.Is(0); }));
	Rest();
	CHECK(desk.Count() == 1 && desk.link.Of(0).description->way == PadWay::Direct && !desk.pads.Now().other_way);
	desk.pads.Set({.controllers = Controllers::SteamInput});
	CHECK(Until([&] { return desk.Is(1) && !desk.Is(0); }));
	const PadDescription is = *desk.link.Of(1).description;
	CHECK(is.way == PadWay::SteamInput && is.maker == VALVE && is.can == (PAD_MOTORS | PAD_HAPTICS));
	desk.pads.Set({});
	CHECK(Until([&] { return desk.Is(0) && !desk.Is(1); }));
	CHECK(!desk.pads.Now().steam_pad);
	{
		const VirtualPad valves({VALVE, 0x1302, "Made-up Steam Controller", false, false, false, 2, 1}); // its own, used directly
		CHECK(Until([&] { return desk.pads.Now().steam_pad; }) && !desk.pads.Now().no_right);
	}
	CHECK(Until([&] { return !desk.pads.Now().steam_pad; }));
	// Chosen, and Steam has none: the pad does all the same, and that is said.
	SDL_DetachVirtualJoystick(steams.id);
	desk.pads.Set({.controllers = Controllers::SteamInput});
	CHECK(Until([&] { return desk.pads.Now().other_way; }) && desk.Count() == 1 && desk.link.Of(0).description->way == PadWay::Direct);
}

// One pad twice, as a Steam Deck has it: its own and the one that Steam makes of it. Both are there all the time and say the same, Steam's a little later. Neither is held open here,
// so that what is held is said to whoever opens one of them, as a real one does it. (VirtualPad has its own open all the time, and SDL says each press once.)
//
// How they say it is the worst that SDL's code lets them do: SDL reads the Deck's own only after it has opened it, so what is held comes as a press; Steam's it reads while it opens it, and no
// press comes of that, but Steam may let go of all and press it again when somebody else has the Deck.
class TwoOfOne {
public:
	static constexpr int LATER_MS = 6;

	TwoOfOne() {
		Attach(m_direct, {VALVE, 0x1205, "Made-up Deck", false, false, true, 2, 1});
		Attach(m_steams, {VALVE, STEAM_VIRTUAL_PAD, "Steam's"});
		m_direct.remembers = true;
	}
	~TwoOfOne() {
		SDL_DetachVirtualJoystick(m_direct.id);
		SDL_DetachVirtualJoystick(m_steams.id);
	}
	TwoOfOne(const TwoOfOne&)            = delete;
	TwoOfOne& operator=(const TwoOfOne&) = delete;

	void Button(SDL_GamepadButton b, bool down) {
		Both([&](Side& s) { s.buttons = down ? s.buttons | 1u << b : s.buttons & ~(1u << b); });
	}
	void ButtonOn(bool steams, SDL_GamepadButton b, bool down) { // one of the two alone
		Side&                 s = steams ? m_steams : m_direct;
		const std::lock_guard lock(s.mutex);
		s.buttons = down ? s.buttons | 1u << b : s.buttons & ~(1u << b);
	}
	void UnplugDirect() { SDL_DetachVirtualJoystick(m_direct.id); }
	void Axis(SDL_GamepadAxis a, int value) {
		Both([&](Side& s) { s.axes[a] = static_cast<Sint16>(value); });
	}
	void Touch(int surface, bool down, float x, float y) {
		const std::lock_guard lock(m_direct.mutex);
		m_direct.touches[surface] = {down, x, y};
	}
	void Turn(float by) {
		const std::lock_guard lock(m_direct.mutex);
		m_direct.turns = by;
	}

private:
	struct Finger {
		bool  down = false;
		float x = 0, y = 0;
	};
	struct Side {
		SDL_JoystickID                              id = 0;
		std::mutex                                  mutex;
		uint32_t                                    buttons   = 0;
		uint32_t                                    said      = 0;
		uint32_t                                    at_first  = 0; // held when it was opened,
		uint64_t                                    opened_at = 0; // and when that was
		bool                                        remembers = false; // SDL's driver for a Deck: buttons are only said when one of them changes, also over closing and opening it
		std::array<Sint16, SDL_GAMEPAD_AXIS_COUNT>  axes      = {0, 0, 0, 0, SDL_MIN_SINT16, SDL_MIN_SINT16};
		std::array<Finger, 2>                       touches   = {};
		float                                       turns     = 0;
	};

	static void Attach(Side& side, const Kind& kind) {
		SDL_VirtualJoystickDesc desc;
		SDL_INIT_INTERFACE(&desc);
		const std::array<SDL_VirtualJoystickTouchpadDesc, 2> surfaces {{{1, {}}, {1, {}}}};
		const std::array<SDL_VirtualJoystickSensorDesc, 2>   sensors {{{SDL_SENSOR_GYRO, 250}, {SDL_SENSOR_ACCEL, 250}}};
		desc.type              = SDL_JOYSTICK_TYPE_GAMEPAD;
		desc.vendor_id         = kind.maker;
		desc.product_id        = kind.product;
		desc.naxes             = SDL_GAMEPAD_AXIS_COUNT;
		desc.nbuttons          = SDL_GAMEPAD_BUTTON_COUNT;
		desc.name              = kind.name;
		desc.ntouchpads        = static_cast<Uint16>(kind.surfaces);
		desc.touchpads         = surfaces.data();
		desc.nsensors          = kind.motion ? 2 : 0;
		desc.sensors           = sensors.data();
		desc.userdata          = &side;
		desc.SetSensorsEnabled = [](void*, bool) { return true; };
		desc.Rumble            = [](void*, Uint16, Uint16) { return true; };
		desc.Update            = [](void* self) { Say(*static_cast<Side*>(self)); }; // (SDL asks for it only while somebody has it open)
		side.id                = SDL_AttachVirtualJoystick(&desc);
		CHECK(side.id != 0);
	}
	static void Say(Side& side) {
		SDL_Joystick*          joy = SDL_GetJoystickFromID(side.id);
		const SDL_PropertiesID of  = SDL_GetJoystickProperties(joy); // (new ones each time that it is opened)
		const std::lock_guard  lock(side.mutex);
		if (!SDL_GetBooleanProperty(of, "opened", false)) {
			SDL_SetBooleanProperty(of, "opened", true);
			side.at_first  = side.buttons;
			side.opened_at = NowUs();
			if (side.remembers) {
				for (int b = 0; b < SDL_GAMEPAD_BUTTON_COUNT; b++) {
					SDL_SetJoystickVirtualButton(joy, b, false);
				}
				return;
			}
		}
		const uint64_t open = NowUs() - side.opened_at;
		const bool     anew = !side.remembers && (side.at_first & side.buttons) != 0 && open > 100000 && open < 120000;
		if (!side.remembers || side.buttons != side.said) {
			for (int b = 0; b < SDL_GAMEPAD_BUTTON_COUNT; b++) {
				SDL_SetJoystickVirtualButton(joy, b, !anew && (side.buttons >> b & 1u) != 0);
			}
			side.said = side.buttons;
		}
		for (int a = 0; a < SDL_GAMEPAD_AXIS_COUNT; a++) {
			SDL_SetJoystickVirtualAxis(joy, a, side.axes[static_cast<size_t>(a)]);
		}
		if (side.remembers) {
			for (int i = 0; i < 2; i++) {
				const Finger& f = side.touches[static_cast<size_t>(i)];
				SDL_SetJoystickVirtualTouchpad(joy, i, 0, f.down, f.x, f.y, f.down ? 1.0f : 0.0f);
			}
			const std::array<float, 3> turning {side.turns, 0, 0};
			const std::array<float, 3> still {0, 9.8f, side.turns};
			SDL_SendJoystickVirtualSensorData(joy, SDL_SENSOR_GYRO, SDL_GetTicksNS(), turning.data(), 3);
			SDL_SendJoystickVirtualSensorData(joy, SDL_SENSOR_ACCEL, SDL_GetTicksNS(), still.data(), 3);
		}
	}
	template <typename F>
	void Both(F&& what) {
		for (Side* s: {&m_direct, &m_steams}) {
			{
				const std::lock_guard lock(s->mutex);
				what(*s);
			}
			if (s == &m_direct) {
				SDL_Delay(LATER_MS);
			}
		}
	}

	Side m_direct;
	Side m_steams;
};

// The window with the row "Controllers" in focus: left and right turn it over, and nothing else on the page is looked at but counted.
struct Row {
	Desk&                  desk;
	SdlEvents              events;
	std::vector<PageEvent> out;
	Controllers            is      = Controllers::Direct;
	int                    changes = 0;
	int                    presses = 0, backs = 0, tabs = 0, ups = 0; // counted when they begin
	bool                   held    = false; // as the pages have it, for their repeating
	float                  speed   = 0;

	void Choose(Controllers what) {
		is = what;
		desk.pads.Set({.controllers = is});
	}
	void For(uint32_t ms) {
		const uint64_t end = NowUs() + uint64_t {ms} * 1000;
		do {
			out.clear();
			for (SDL_Event e; SDL_PollEvent(&e);) {
				events.Take(e, 800, 500, out);
			}
			events.Closed(out);
			for (const PageEvent& e: out) {
				using Kind = PageEvent::Kind;
				held       = e.kind == Kind::Move ? e.down : e.kind != Kind::LetGo && held;
				speed      = e.kind == Kind::ScrollSpeed ? e.y : e.kind == Kind::LetGo ? 0 : speed;
				presses += e.kind == Kind::Press ? 1 : 0;
				backs += e.kind == Kind::Back ? 1 : 0;
				tabs += e.kind == Kind::Tab ? 1 : 0;
				if (e.kind == Kind::Move && e.down) {
					if (e.direction == Direction::Left || e.direction == Direction::Right) {
						changes++;
						Choose(is == Controllers::Direct ? Controllers::SteamInput : Controllers::Direct);
					} else {
						ups++;
					}
				}
			}
			SDL_Delay(8);
		} while (NowUs() < end);
	}
};

bool HasOnly(Desk& desk, PadWay way) {
	for (uint8_t i = 0; i < MAX_PADS; i++) {
		if (const auto is = desk.link.Of(i).description; is && desk.Count() == 1) {
			return is->way == way;
		}
	}
	return false;
}

uint8_t TheOne(Desk& desk) {
	uint8_t i = 0;
	while (i + 1 < MAX_PADS && !desk.Is(i)) {
		i++;
	}
	return i;
}

// The row that swaps the one for the other, and everything on the pad after that, there and back.
void OnePress() {
	Desk desk;
	desk.pads.End();
	desk.pads.FromSteam(true);
	desk.pads.ToTitle(false);
	TwoOfOne pad;
	CHECK(desk.pads.Begin(desk.link, desk.error) && Until([&] { return HasOnly(desk, PadWay::Direct); }));
	SDL_FlushEvents(SDL_EVENT_FIRST, SDL_EVENT_LAST); // (nobody has taken those of the tests before)
	Row        row {.desk = desk, .events = {}, .out = {}};
	const auto way    = [&] { return row.is == Controllers::Direct ? PadWay::Direct : PadWay::SteamInput; };
	const auto button = [&](SDL_GamepadButton b, int& count) { // once, and at once
		const int before = count;
		pad.Button(b, true);
		row.For(60);
		CHECK(count == before + 1);
		pad.Button(b, false);
		row.For(60);
		CHECK(count == before + 1);
	};
	const auto all = [&] {
		button(SDL_GAMEPAD_BUTTON_DPAD_UP, row.ups);
		CHECK(!row.held);
		button(SDL_GAMEPAD_BUTTON_SOUTH, row.presses);
		button(SDL_GAMEPAD_BUTTON_EAST, row.backs);
		button(SDL_GAMEPAD_BUTTON_LEFT_SHOULDER, row.tabs);
		button(SDL_GAMEPAD_BUTTON_RIGHT_SHOULDER, row.tabs);
		const int before = row.ups;
		pad.Axis(SDL_GAMEPAD_AXIS_LEFTY, -30000);
		row.For(60);
		CHECK(row.ups == before + 1 && row.held);
		pad.Axis(SDL_GAMEPAD_AXIS_LEFTY, 0);
		pad.Axis(SDL_GAMEPAD_AXIS_RIGHTY, 30000);
		row.For(60);
		CHECK(row.ups == before + 1 && !row.held && row.speed > 0);
		pad.Axis(SDL_GAMEPAD_AXIS_RIGHTY, 0);
		row.For(60);
		CHECK(row.speed == 0);
	};
	for (int turn = 0; turn < 4; turn++) { // there and back, and once more
		const int before = row.changes;
		pad.Button(SDL_GAMEPAD_BUTTON_DPAD_RIGHT, true);
		for (int i = 0; i < 16; i++) { // a thumb that lies on a stick, or not
			pad.Button(SDL_GAMEPAD_BUTTON_MISC3, i % 2 == 0);
			row.For(50);
		}
		const int first = row.changes - before;
		pad.Button(SDL_GAMEPAD_BUTTON_DPAD_RIGHT, false);
		row.For(200);
		std::printf("one press %d: %d changes while it was held, %d after it\n", turn, first, row.changes - before - first);
		CHECK(row.changes == before + 1 && !row.held && HasOnly(desk, way()));
		all();
	}
	for (int turn = 0; turn < 6; turn++) { // short ones, one soon after the other
		const int before = row.changes;
		pad.Button(SDL_GAMEPAD_BUTTON_DPAD_LEFT, true);
		row.For(40);
		pad.Button(SDL_GAMEPAD_BUTTON_DPAD_LEFT, false);
		row.For(70);
		CHECK(row.changes == before + 1 && !row.held);
	}
	row.For(150);
	CHECK(HasOnly(desk, way()));
	for (int turn = 0; turn < 4; turn++) { // so short that it is over before Steam's says anything of it
		const int before = row.changes;
		for (const bool steams: {false, true}) {
			pad.ButtonOn(steams, SDL_GAMEPAD_BUTTON_DPAD_RIGHT, true);
			row.For(20);
			pad.ButtonOn(steams, SDL_GAMEPAD_BUTTON_DPAD_RIGHT, false);
			row.For(20);
		}
		row.For(200);
		if (row.changes != before + 1) {
			std::printf("a short press %d: %d changes\n", turn, row.changes - before);
		}
		CHECK(row.changes == before + 1 && !row.held && HasOnly(desk, way()));
	}
	for (int turn = 0; turn < 2; turn++) { // with the stick
		const int before = row.changes;
		pad.Axis(SDL_GAMEPAD_AXIS_LEFTX, 30000);
		row.For(300);
		pad.Axis(SDL_GAMEPAD_AXIS_LEFTX, 0);
		row.For(200);
		CHECK(row.changes == before + 1 && !row.held && HasOnly(desk, way()));
		all();
	}
	for (int turn = 0; turn < 2; turn++) { // with a finger on the row, while others are held on the pad
		const int presses = row.presses, backs = row.backs, tabs = row.tabs, ups = row.ups;
		pad.Button(SDL_GAMEPAD_BUTTON_SOUTH, true);
		pad.Button(SDL_GAMEPAD_BUTTON_LEFT_SHOULDER, true);
		row.For(60);
		row.Choose(row.is == Controllers::Direct ? Controllers::SteamInput : Controllers::Direct);
		row.For(200);
		button(SDL_GAMEPAD_BUTTON_DPAD_UP, row.ups); // and nothing has to be let go of for the rest to work
		pad.Button(SDL_GAMEPAD_BUTTON_LEFT_SHOULDER, false);
		row.For(60);
		pad.Button(SDL_GAMEPAD_BUTTON_SOUTH, false);
		row.For(200);
		CHECK(row.presses == presses + 1 && row.tabs == tabs + 1 && row.backs == backs && row.ups == ups + 1 && HasOnly(desk, way()));
		row.Choose(row.is == Controllers::Direct ? Controllers::SteamInput : Controllers::Direct); // nothing is held: at once
		row.For(60);
		CHECK(HasOnly(desk, way()));
		all();
		row.Choose(row.is == Controllers::Direct ? Controllers::SteamInput : Controllers::Direct);
		row.For(60);
	}
	// The pad is pulled out while the swap waits for its button: the other one is there at once, and nothing is held.
	row.Choose(Controllers::Direct);
	row.For(200);
	pad.Button(SDL_GAMEPAD_BUTTON_DPAD_UP, true);
	row.For(60);
	row.Choose(Controllers::SteamInput);
	row.For(60);
	CHECK(row.held && HasOnly(desk, PadWay::Direct));
	pad.UnplugDirect();
	row.For(60);
	CHECK(!row.held && HasOnly(desk, PadWay::SteamInput));
	pad.Button(SDL_GAMEPAD_BUTTON_DPAD_UP, false);
	row.For(60);
	// It goes without another one that comes for it: the pages let go of what it held.
	pad.Button(SDL_GAMEPAD_BUTTON_DPAD_UP, true);
	pad.Axis(SDL_GAMEPAD_AXIS_RIGHTY, 30000);
	row.For(60);
	CHECK(row.held && row.speed > 0);
	desk.pads.End();
	row.For(30);
	CHECK(!row.held && row.speed == 0);
}

// The same while a title has the pad: nothing is pressed that the player has not pressed, nothing stays held, and all is there at once.
void SwapInTitle() {
	Desk desk;
	desk.pads.End();
	desk.pads.FromSteam(true);
	TwoOfOne pad;
	CHECK(desk.pads.Begin(desk.link, desk.error) && Until([&] { return HasOnly(desk, PadWay::Direct); }));
	Rest();
	const auto now     = [&] { return desk.Last(TheOne(desk)); };
	const auto pressed = [&](PadButton b) { // by any pad so far that is still there
		return now().presses[static_cast<size_t>(b)];
	};
	const auto all = [&](bool direct) {
		for (const auto b: {SDL_GAMEPAD_BUTTON_SOUTH, SDL_GAMEPAD_BUTTON_EAST, SDL_GAMEPAD_BUTTON_WEST, SDL_GAMEPAD_BUTTON_NORTH, SDL_GAMEPAD_BUTTON_LEFT_SHOULDER, SDL_GAMEPAD_BUTTON_RIGHT_SHOULDER,
		                    SDL_GAMEPAD_BUTTON_DPAD_UP, SDL_GAMEPAD_BUTTON_DPAD_LEFT, SDL_GAMEPAD_BUTTON_START, SDL_GAMEPAD_BUTTON_LEFT_STICK}) {
			const auto is     = static_cast<PadButton>(b);
			const int  before = pressed(is);
			pad.Button(b, true);
			CHECK(Until([&] { return now().IsHeld(is); }, 200) && pressed(is) == before + 1);
			pad.Button(b, false);
			CHECK(Until([&] { return !now().IsHeld(is); }, 200) && pressed(is) == before + 1);
		}
		pad.Axis(SDL_GAMEPAD_AXIS_RIGHTX, 20000);
		pad.Axis(SDL_GAMEPAD_AXIS_RIGHT_TRIGGER, 32767);
		CHECK(Until([&] { return now().sticks[2] == 20000 && now().triggers[1] == 32767; }, 200));
		pad.Axis(SDL_GAMEPAD_AXIS_RIGHTX, 0);
		pad.Axis(SDL_GAMEPAD_AXIS_RIGHT_TRIGGER, SDL_MIN_SINT16);
		CHECK(Until([&] { return now().sticks[2] == 0 && now().triggers[1] == 0; }, 200));
		if (direct) {
			pad.Touch(1, true, 0.5f, 0.5f);
			CHECK(Until([&] { return now().touches[1].down; }, 200));
			pad.Touch(1, false, 0.5f, 0.5f);
			CHECK(Until([&] { return !now().touches[1].down; }, 200));
			for (const float by: {0.5f, 1.5f}) {
				pad.Turn(by);
				CHECK(Until([&] { return now().motion && std::abs(now().motion->gyro[0] - by) < 0.1f; }, 300));
			}
		}
		CHECK(now().held == 0);
	};
	all(true);
	for (int turn = 0; turn < 4; turn++) {
		const bool to_direct = turn % 2 != 0;
		const auto way       = to_direct ? PadWay::Direct : PadWay::SteamInput;
		const bool held      = turn >= 2; // and without anything held
		if (held) {
			pad.Button(SDL_GAMEPAD_BUTTON_EAST, true);
			pad.Axis(SDL_GAMEPAD_AXIS_RIGHT_TRIGGER, 32767);
		}
		pad.Axis(SDL_GAMEPAD_AXIS_LEFTY, -30000); // whoever runs goes on running
		CHECK(Until([&] { return now().sticks[1] == -30000 && now().IsHeld(PadButton::East) == held; }));
		desk.pads.Set({.controllers = to_direct ? Controllers::Direct : Controllers::SteamInput});
		if (held) {
			for (int i = 0; i < 10; i++) {
				SDL_Delay(20);
				CHECK(now().IsHeld(PadButton::East) && now().triggers[1] == 32767 && now().sticks[1] == -30000); // the title sees one long press
			}
			pad.Button(SDL_GAMEPAD_BUTTON_EAST, false);
			pad.Axis(SDL_GAMEPAD_AXIS_RIGHT_TRIGGER, SDL_MIN_SINT16);
		}
		CHECK(Until([&] { return HasOnly(desk, way); }, 400));
		CHECK(Until([&] { return now().sticks[1] == -30000; }, 200));
		Rest();
		CHECK(HasOnly(desk, way) && now().held == 0 && now().triggers[1] == 0);
		all(to_direct);
		pad.Axis(SDL_GAMEPAD_AXIS_LEFTY, 0);
		CHECK(Until([&] { return now().sticks[1] == 0; }));
	}
	// The row in the panel over the title, a button held until the title is back: it is not the title's.
	desk.pads.ToTitle(false);
	Rest();
	pad.Button(SDL_GAMEPAD_BUTTON_EAST, true);
	Rest();
	desk.pads.Set({.controllers = Controllers::SteamInput});
	Rest();
	desk.pads.ToTitle(true);
	Rest();
	const uint8_t before = pressed(PadButton::East);
	CHECK(now().held == 0);
	pad.Button(SDL_GAMEPAD_BUTTON_EAST, false);
	Rest();
	CHECK(now().held == 0 && pressed(PadButton::East) <= before && Until([&] { return HasOnly(desk, PadWay::SteamInput); }, 400));
	Rest();
	CHECK(now().held == 0);
	all(false);
}

// Steam runs and has not started the app: its pad says nothing here, so it does not take the place of the one that the player holds, though it was chosen.
void NotFromSteam() {
	const VirtualPad steams({VALVE, STEAM_VIRTUAL_PAD, "Steam's"});
	Desk             desk;
	desk.pads.Set({.controllers = Controllers::SteamInput});
	CHECK(Until([&] { return desk.Count() == 1; }) && desk.link.Of(0).description->way == PadWay::SteamInput); // better than none
	{
		const VirtualPad direct(DUALSENSE);
		CHECK(Until([&] { return desk.Count() == 1 && desk.Is(1); }) && desk.link.Of(1).description->way == PadWay::Direct && desk.pads.Now().other_way);
		Rest();
		CHECK(desk.Count() == 1 && desk.Is(1));
	}
	CHECK(Until([&] { return desk.Count() == 1 && desk.Is(0); }));
}

// A Steam Controller that this user may not open, in made-up folders: said for as long as it is so, and only while none of Valve's is used.
void NoRight() {
#if defined(__linux__) && !defined(__ANDROID__)
	namespace fs = std::filesystem;
	if (geteuid() == 0) {
		std::printf("no right: not looked at, root may open everything\n");
		return;
	}
	const fs::path hid = fs::temp_directory_path() / ("kytylink-no-right-" + std::to_string(getpid()));
	const auto     may = [&](fs::perms what) { fs::permissions(hid / "dev" / "hidraw0", what); };
	fs::create_directories(hid / "listed" / "hidraw0" / "device");
	fs::create_directories(hid / "dev");
	std::ofstream(hid / "listed" / "hidraw0" / "device" / "uevent") << "HID_ID=0003:000028DE:00001304\n";
	std::ofstream(hid / "dev" / "hidraw0") << "x";
	may(fs::perms::none);
	{
		Desk desk(false, NONE, {}, hid);
		CHECK(Until([&] { return desk.pads.Now().no_right; }));
		{
			const VirtualPad valves({VALVE, 0x1302, "Made-up Steam Controller"});
			CHECK(Until([&] { return desk.pads.Now().steam_pad; }) && !desk.pads.Now().no_right);
		}
		CHECK(Until([&] { return desk.pads.Now().no_right; }) && !desk.pads.Now().steam_pad);
		may(fs::perms::owner_read | fs::perms::owner_write); // the player has put the rules there
		CHECK(Until([&] { return !desk.pads.Now().no_right; }));
	}
	fs::remove_all(hid);
#endif
}

// All that there is on a Steam Frame, where its own controllers come as a pad of Steam's: it is used, but for the time that they are read in the headset.
void OnlySteams() {
	Desk             desk;
	const VirtualPad steams({VALVE, STEAM_VIRTUAL_PAD, "Steam's"});
	CHECK(Until([&] { return desk.Count() == 1; }) && desk.link.Of(0).description->way == PadWay::SteamInput && desk.pads.Now().other_way);
	desk.pads.Set({.in_headset = true});
	CHECK(Until([&] { return desk.Count() == 0; }));
	Rest();
	CHECK(desk.Count() == 0);
	desk.pads.Set({});
	CHECK(Until([&] { return desk.Count() == 1; }));
}

void Effects() {
	VirtualPad dualsense(DUALSENSE), xbox(XBOX), lit({.product = 0x0b13, .name = "With a light", .light = true});
	{
		Desk desk;
		CHECK(Until([&] { return desk.Count() == 3; }));
		uint8_t sense = 0, box = 0, light = 0;
		for (uint8_t i = 0; i < 3; i++) {
			const PadDescription is                                             = *desk.link.Of(i).description;
			(is.maker == 0x054c ? sense : is.product == 0x0b13 ? light : box) = i;
		}
		CHECK((dualsense.TakeEffects() == std::vector<std::vector<uint8_t>> {std::vector<uint8_t>(47, 0)})); // the question whether it takes them
		CHECK(Until([&] { return dualsense.With<bool>([](VirtualPad& p) { return p.listens; }); }));

		// Strength and frequency become motors, for want of a waveform.
		desk.link.Put(box, PadEffects {.low_motor = 100, .haptics = {{{1, 50}, {}}}});
		CHECK(Until([&] { return xbox.Turns() == Motors {65535, 0}; }));
		PadEffects e;
		e.high_motor    = 0x8000;
		e.triggers[1]   = {.size = 11, .bytes = {0x21, 7}};
		e.light         = std::array<uint8_t, 3> {9, 8, 7};
		e.player_lights = uint8_t {3};
		desk.link.Put(sense, e);
		std::vector<std::vector<uint8_t>> got;
		CHECK(Until([&] { return (got = dualsense.TakeEffects()).size() >= 2 || !got.empty(); }));
		SDL_Delay(5);
		for (auto& more: dualsense.TakeEffects()) {
			got.push_back(more);
		}
		CHECK(got.size() == 2 && got.back().size() == 47);
		const auto r = got.back();
		CHECK(r[0] == 0x07 && r[2] == 0x40 && r[3] == 0 && r[10] == 0x21 && r[11] == 7 && r[1] == 0x14 && r[43] == 0x23 && r[44] == 9 && r[46] == 7);
		CHECK(dualsense.turns.empty() && dualsense.lights.empty()); // SDL's own ways to it are not used beside
		desk.link.Put(light, PadEffects {.light = std::array<uint8_t, 3> {1, 2, 3}});
		CHECK(Until([&] { return lit.With<bool>([](VirtualPad& p) { return p.lights.size() == 1 && p.lights[0][2] == 3; }); }));

		// It goes on for as long as it is wanted, though SDL would end it after a second.
		SDL_Delay(1500);
		CHECK((xbox.Turns() == Motors {65535, 0}));

		// The pages come: nothing shakes, the lights stay. Then the title again.
		dualsense.TakeEffects();
		desk.pads.ToTitle(false);
		CHECK(Until([&] { return xbox.Turns() == Motors {}; }));
		Rest();
		got = dualsense.TakeEffects();
		CHECK(!got.empty() && got.back()[0] == 0x04 && got.back()[10] == 0x05 && got.back()[1] == 0);
		desk.pads.ToTitle(true);
		CHECK(Until([&] { return xbox.Turns() == Motors {65535, 0}; }));
		Rest();
		dualsense.TakeEffects();

		// The host is silent: the session says so with effects that are empty.
		desk.link.End();
		CHECK(Until([&] { return xbox.Turns() == Motors {}; }));
		CHECK(Until([&] { return lit.With<bool>([](VirtualPad& p) { return p.lights.size() == 2; }); }));
		Rest();
		got = dualsense.TakeEffects();
		CHECK(!got.empty() && got.back()[0] == 0x04 && got.back()[10] == 0x05 && got.back()[1] == 0x14 && got.back()[2] == 0);
		CHECK(Until([&] { return dualsense.With<bool>([](VirtualPad& p) { return !p.listens; }); }));

		// It is all on again when the program ends.
		desk.link.Connect();
		CHECK(Until([&] { return desk.Count() == 3; }));
		desk.link.Put(box, PadEffects {.low_motor = 100});
		desk.link.Put(sense, e);
		CHECK(Until([&] { return xbox.Turns() == Motors {100, 0}; }));
		Rest();
		dualsense.TakeEffects();
	}
	CHECK((xbox.Turns() == Motors {}));
	const auto got = dualsense.TakeEffects();
	CHECK(got.size() == 1 && got[0][0] == 0x04 && got[0][2] == 0 && got[0][10] == 0x05 && got[0][1] == 0x14);
}

// The thread hangs, for whatever reason: a pad does not go on shaking, since SDL ends it. And what happened meanwhile is made up for, as far as it matters.
void Stuck() {
	class Hanging final: public PadsLink {
	public:
		uint32_t Connection() override { return 1; }
		void     Describe(const PadDescription&) override {}
		void     Gone(uint8_t) override {}
		void     State(uint8_t, const PadState& s) override {
            const std::lock_guard lock(mutex);
            state = s;
		}
		PadState Last() {
			const std::lock_guard lock(mutex);
			return state;
		}
		bool     ListensTo(uint8_t) override { return false; }
		void     Heard(uint8_t, const SoundFormat&, std::span<const uint8_t>) override {}
		bool     TakeEffects(uint8_t, PadEffects& e) override {
            while (hang) {
                SDL_Delay(1);
            }
            e = {.low_motor = 500};
            return true;
		}
		bool              TakeSound(uint8_t, PadSound, uint64_t, PadSoundPiece&) override { return false; }
		std::atomic<bool> hang = false;
		std::mutex        mutex;
		PadState          state;
	} link;
	VirtualPad   xbox({.product = 0x0b13, .name = "With a touchpad", .surfaces = 1});
	MadeUpPlaces places;
	SdlPads      pads(places);
	Error        error;
	pads.ToTitle(true);
	CHECK(pads.Begin(link, error) && Until([&] { return xbox.Turns() == Motors {500, 0}; }));
	link.hang = true;
	CHECK(Until(
	    [&] {
		    SDL_UpdateJoysticks(); // the window's loop does that
		    return xbox.Turns() == Motors {};
	    },
	    2000));
	for (int i = 0; i < 3000; i++) { // more than are kept
		xbox.Button(SDL_GAMEPAD_BUTTON_NORTH, i % 2 != 0);
	}
	xbox.Button(SDL_GAMEPAD_BUTTON_EAST, true);
	xbox.Touch(0, 1, true, 1, 1);
	link.hang = false;
	CHECK(Until([&] { return link.Last().IsHeld(PadButton::North) && link.Last().IsHeld(PadButton::East) && link.Last().touches[1].down; }));
}

std::vector<uint8_t> ToneOf(const SoundFormat& f, double hz, int& at) {
	std::vector<uint8_t> piece;
	for (int i = 0; i < f.frames; i++, at++) {
		const auto x = static_cast<int16_t>(std::lround(std::sin(2 * std::numbers::pi * hz * at / f.rate) * 16384));
		for (int c = 0; c < f.channels; c++) {
			const auto y = static_cast<int16_t>(c == 0 ? x : x / 2); // the right one half as strong
			piece.push_back(static_cast<uint8_t>(y & 0xff));
			piece.push_back(static_cast<uint8_t>(y >> 8 & 0xff));
		}
	}
	return piece;
}

// Turns of the wave and the greatest value in one of the four channels.
std::pair<int, float> Wave(const std::vector<float>& all, size_t channel) {
	int   turns = 0;
	float most = 0, last = 0;
	for (size_t i = channel; i < all.size(); i += 4) {
		turns += last < 0 && all[i] > 0 ? 1 : 0;
		most = std::max(most, std::abs(all[i]));
		last = all[i] != 0 ? all[i] : last;
	}
	return {turns, most};
}

std::vector<float> ReadPlayed() {
	size_t             bytes = 0;
	void*              file  = SDL_LoadFile(PLAYED.c_str(), &bytes);
	std::vector<float> all(bytes / 4);
	if (file != nullptr) {
		std::memcpy(all.data(), file, all.size() * 4);
	}
	SDL_free(file);
	return all;
}

void Sound() {
	VirtualPad first(DUALSENSE), second(DUALSENSE);
	Desk       desk;
	CHECK(Until([&] { return desk.Count() == 2; }) && (desk.link.Of(0).description->can & (PAD_WAVEFORM | PAD_SPEAKER)) == 0);
	int                n         = 0;
	SDL_AudioDeviceID* playback  = SDL_GetAudioPlaybackDevices(&n);
	SDL_AudioDeviceID* recording = SDL_GetAudioRecordingDevices(&n);
	CHECK(playback != nullptr && recording != nullptr);
	{
		const std::lock_guard lock(desk.places.mutex);
		desk.places.boxes[first.id]  = {1};
		desk.places.boxes[second.id] = {2};
		desk.places.devices          = {{.id = playback[0], .channels = 4, .like_pad = true, .box = {2}},
		                                {.id = recording[0], .recording = true, .channels = 2, .like_pad = true, .box = {2}}};
	}
	SDL_free(playback);
	SDL_free(recording);
	SDL_Event e = {};
	e.type      = SDL_EVENT_AUDIO_DEVICE_ADDED;
	SDL_PushEvent(&e);
	const auto     can   = [&](uint8_t pad) { return desk.Is(pad) ? desk.link.Of(pad).description->can : 0; };
	uint8_t        with  = 0;
	constexpr auto BOTH  = PAD_WAVEFORM | PAD_SPEAKER;
	CHECK(Until([&] { return (can(0) & BOTH) == BOTH || (can(1) & BOTH) == BOTH; }));
	with = (can(1) & BOTH) == BOTH ? 1 : 0;
	Rest();
	CHECK((can(static_cast<uint8_t>(1 - with)) & BOTH) == 0);                       // only the one that it belongs to
	CHECK((can(with) & (PAD_HAPTICS | PAD_HEADPHONES | PAD_MICROPHONE)) == 0);      // the player has not allowed the microphone
	VirtualPad& pad = second;
	// The one that has it is `second`: SDL's second pad.
	bool routed = false;
	for (const auto& r: pad.TakeEffects()) {
		routed = routed || (r[0] == 0xa0 && r[7] == 0x30);
	}
	CHECK(routed);

	// A second of both. Each piece comes when its time has come.
	int            at_waveform = 0, at_speaker = 0;
	const uint64_t begin = NowUs();
	for (int i = 0; i < 190; i++) {
		desk.link.Put(with, PadSound::Waveform, PAD_WAVEFORM_FORMAT, ToneOf(PAD_WAVEFORM_FORMAT, 100, at_waveform));
		desk.link.Put(with, PadSound::Speaker, PAD_SPEAKER_FORMAT, ToneOf(PAD_SPEAKER_FORMAT, 1000, at_speaker));
		while (NowUs() < begin + static_cast<uint64_t>(i + 1) * 16000 / 3) {
			SDL_Delay(1);
		}
	}
	desk.places.headphones = true;
	CHECK(Until([&] { return (can(with) & PAD_HEADPHONES) != 0; }));
	Rest();
	routed = false;
	for (const auto& r: pad.TakeEffects()) {
		routed = routed || (r[0] == 0x90 && r[7] == 0x00);
	}
	CHECK(routed);

	// In the pages the waveform is silent, and the speaker goes on.
	desk.pads.ToTitle(false);
	Rest();
	for (int i = 0; i < 20; i++) {
		desk.link.Put(with, PadSound::Waveform, PAD_WAVEFORM_FORMAT, ToneOf(PAD_WAVEFORM_FORMAT, 100, at_waveform));
		desk.link.Put(with, PadSound::Speaker, PAD_SPEAKER_FORMAT, ToneOf(PAD_SPEAKER_FORMAT, 1000, at_speaker));
		SDL_Delay(5);
	}
	Rest();

	// The microphone: allowed, listened to, and the title is on the screen. Each of them is needed.
	desk.link.Listen(with, true);
	desk.pads.ToTitle(true);
	Rest();
	CHECK(desk.link.Of(with).heard.empty());
	desk.link.Listen(with, false);
	desk.pads.Set({.microphone = true});
	CHECK(Until([&] { return (can(with) & PAD_MICROPHONE) != 0; }));
	Rest();
	CHECK(desk.link.Of(with).heard.empty());
	desk.link.Listen(with, true);
	CHECK(Until([&] { return desk.link.Of(with).heard.size() >= 20; }));
	bool right = true; // the file has 8192 in all samples
	for (const auto& piece: desk.link.Of(with).heard) {
		right = right && piece.size() == 512 && piece[0] == 0x00 && piece[1] == 0x20;
	}
	CHECK(right);
	desk.pads.ToTitle(false);
	Rest();
	const size_t heard = desk.link.Of(with).heard.size();
	Rest();
	CHECK(desk.link.Of(with).heard.size() == heard);
	desk.pads.ToTitle(true);
	CHECK(Until([&] { return desk.link.Of(with).heard.size() > heard; }));
	desk.pads.Set({});
	CHECK(Until([&] { return (can(with) & PAD_MICROPHONE) == 0; }));

	// Its sound device goes, and the pad says that it has none any more.
	{
		const std::lock_guard lock(desk.places.mutex);
		desk.places.devices.clear();
	}
	SDL_PushEvent(&e);
	CHECK(Until([&] { return (can(with) & BOTH) == 0; }) && (can(with) & PAD_HAPTICS) != 0);
	Rest();
	desk.pads.End();
	CHECK(desk.places.done == 2);

	// The part in the pages is what the speaker played last, after 30 ms or more of silence.
	const std::vector<float> all = ReadPlayed();
	size_t                   cut = all.size() / 4 * 4, silent = 0;
	for (bool loud = false; cut >= 4 && !(loud && silent > 1500); cut -= 4) {
		silent = all[cut - 4] == 0 ? silent + 1 : 0;
		loud   = loud || silent == 0;
	}
	const auto in = [&](size_t channel, bool pages) {
		const auto at = all.begin() + static_cast<ptrdiff_t>(cut);
		return Wave(pages ? std::vector<float>(at, all.end()) : std::vector<float>(all.begin(), at), channel);
	};
	const auto speaker = in(0, false), left = in(2, false), weak = in(3, false);
	std::printf("played: speaker %d turns %.2f, left %d %.2f, right %d %.2f; in the pages: %.2f %.2f\n", speaker.first, static_cast<double>(speaker.second), left.first,
	            static_cast<double>(left.second), weak.first, static_cast<double>(weak.second), static_cast<double>(in(0, true).second), static_cast<double>(in(2, true).second));
	CHECK(speaker == in(1, false));                                   // both ears
	// 1013 and 101 turns were sent, 0.5 strong. The driver only sleeps between two blocks, so on a busy machine it falls behind, and then 45 ms are left out at
	// once, which rings. That nothing is left out with a device that keeps time, and how strong it is then, is seen in pads_tests.
	CHECK(speaker.first > 700 && speaker.first < 1030 && speaker.second > 0.45f && speaker.second < 0.7f);
	CHECK(left.first > 70 && left.first < 105 && left.second > 0.45f && left.second < 0.7f && std::abs(weak.second - left.second / 2) < 0.02f);
	CHECK(in(0, true).second > 0.4f && in(2, true).second == 0);
}

const Kind BY_CABLE {VALVE, 0x1302, "Made-up Steam Controller", false, false, true, 2, 1};
const Kind BY_RECEIVER {VALVE, 0x1304, "Made-up Steam Controller", false, false, true, 2, 1};

// The title's waveform on the grips of Valve's controller of 2026, from the link to what is sent.
void GripHaptics() {
	const auto can = [](Desk& desk, uint8_t pad) { return desk.Is(pad) ? desk.link.Of(pad).description->can : 0; };
	int        at  = 0;
	const auto play = [&](Desk& desk, uint8_t pad, int pieces) {
		for (int i = 0; i < pieces; i++) {
			desk.link.Put(pad, PadSound::Waveform, PAD_WAVEFORM_FORMAT, ToneOf(PAD_WAVEFORM_FORMAT, 100, at));
			SDL_Delay(5);
		}
	};
	{
		MadeUpPorts ports;
		VirtualPad  pad(BY_CABLE);
		Desk        desk(true, ports);
		CHECK(Until([&] { return (can(desk, 0) & PAD_WAVEFORM) != 0; }));
		CHECK((can(desk, 0) & (PAD_SPEAKER | PAD_HAPTICS | PAD_HEADPHONES)) == 0 && (can(desk, 0) & (PAD_MOTORS | PAD_TOUCHPAD | PAD_GYRO)) == (PAD_MOTORS | PAD_TOUCHPAD | PAD_GYRO));
		CHECK(Until([&] { return desk.pads.Now().grips == 1; }) && desk.pads.Now().no_grips == GripFault::None);
		Rest();
		CHECK(ports.Opened() == 1 && ports.Count(0, 0x86) == 0 && ports.Count(0, 0x88) == 0); // nothing before there is something to feel
		// Simple vibration goes its usual way while nothing plays, waits for the time of the sound, and comes back.
		desk.link.Put(0, PadEffects {.low_motor = 9000});
		CHECK(Until([&] { return pad.Turns() == Motors {9000, 0}; }) && ports.Count(0, 0x86) == 0);
		play(desk, 0, 60);
		CHECK(ports.Count(0, 0x86, 2) >= 2 && ports.Count(0, 0x88) > 30 && pad.Turns() == Motors {});
		CHECK(Until([&] { return ports.Count(0, 0x86, 1) == 2; }) && Until([&] { return pad.Turns() == Motors {9000, 0}; }));
		// The pages come, or another window: silent and off, and what still comes is not played.
		play(desk, 0, 20);
		CHECK(Until([&] { return ports.Count(0, 0x86, 2) >= 4; }));
		desk.pads.ToTitle(false);
		play(desk, 0, 40);
		CHECK(Until([&] { return ports.Count(0, 0x86, 1) == 4; }));
		const size_t sent = ports.Count(0, 0x88);
		play(desk, 0, 20);
		CHECK(ports.Count(0, 0x88) == sent && pad.Turns() == Motors {});
		desk.pads.ToTitle(true);
		// The connection is lost in the middle of it: off, and closed.
		play(desk, 0, 20);
		desk.link.End();
		CHECK(Until([&] { return ports.Count(0, 0x86, 1) == 6; }) && Until([&] {
			const std::lock_guard lock(ports.mutex);
			return !ports.all[0]->open;
		}));
		desk.link.Connect();
		CHECK(Until([&] { return (can(desk, 0) & PAD_WAVEFORM) != 0; }) && ports.Opened() == 2);
		// The player wants it simple, and then not.
		desk.pads.Set({});
		CHECK(Until([&] { return (can(desk, 0) & (PAD_WAVEFORM | PAD_HAPTICS)) == PAD_HAPTICS; }));
		desk.pads.Set({.grips = true});
		CHECK(Until([&] { return (can(desk, 0) & (PAD_WAVEFORM | PAD_HAPTICS)) == PAD_WAVEFORM; }));
		// The program ends in the middle of it.
		play(desk, 0, 20);
		desk.pads.End();
		CHECK(ports.Count(2, 0x86, 1) == 2 && ports.Opened() == 3 && std::ranges::none_of(ports.all, [](const auto& one) { return one->open; }));
		CHECK(ports.all[2]->sent.back()[0] == 0x86);
	}
	{ // Without the player's wish it vibrates simply, and is not even opened a second time.
		MadeUpPorts ports;
		VirtualPad  pad(BY_CABLE);
		Desk        desk(true, ports, {});
		CHECK(Until([&] { return (can(desk, 0) & (PAD_WAVEFORM | PAD_HAPTICS)) == PAD_HAPTICS; }));
		play(desk, 0, 10);
		desk.link.Put(0, PadEffects {.haptics = {{{1, 50}, {}}}});
		CHECK(Until([&] { return pad.Turns() == Motors {65535, 0}; }) && ports.Opened() == 0 && desk.pads.Now().no_grips == GripFault::None);
	}
	{ // It does not take them: simple vibration from strength and frequency, for as long as this pad is there.
		MadeUpPorts ports;
		VirtualPad  pad(BY_CABLE);
		Desk        desk(true, ports);
		CHECK(Until([&] { return (can(desk, 0) & PAD_WAVEFORM) != 0; }));
		{
			const std::lock_guard lock(ports.mutex);
			ports.all[0]->takes = false;
		}
		play(desk, 0, 10);
		CHECK(Until([&] { return (can(desk, 0) & (PAD_WAVEFORM | PAD_HAPTICS)) == PAD_HAPTICS; }) && Until([&] { return desk.pads.Now().no_grips == GripFault::Refused; }));
		desk.link.Put(0, PadEffects {.haptics = {{{1, 50}, {}}}});
		CHECK(Until([&] { return pad.Turns() == Motors {65535, 0}; }));
		Rest();
		const size_t tried = ports.Count(0, 0x86) + ports.Count(0, 0x88);
		CHECK(ports.Opened() == 1 && tried > 10 && tried < 160);
		Rest();
		CHECK(ports.Count(0, 0x86) + ports.Count(0, 0x88) == tried);
	}
	{ // It does not answer: a report does not come back. The pad vibrates simply soon, and the program ends without waiting for it.
		MadeUpPorts ports;
		VirtualPad  pad(BY_CABLE);
		Desk        desk(true, ports);
		CHECK(Until([&] { return (can(desk, 0) & PAD_WAVEFORM) != 0; }));
		desk.link.Put(0, PadEffects {.low_motor = 9000});
		play(desk, 0, 20);
		CHECK(pad.Turns() == Motors {});
		const std::shared_ptr<MadeUpPorts::One> one = ports.all[0];
		one->hangs                                  = true;
		const uint64_t since                        = NowUs();
		CHECK(Until([&] { return pad.Turns() == Motors {9000, 0}; }) && NowUs() - since < 1000000);
		CHECK(Until([&] { return (can(desk, 0) & (PAD_WAVEFORM | PAD_HAPTICS)) == PAD_HAPTICS; }) && Until([&] { return desk.pads.Now().no_grips == GripFault::Slow; }));
		const uint64_t end = NowUs();
		desk.pads.End();
		const uint64_t took = NowUs() - end;
		std::printf("a controller that does not answer: ended after %.0f ms\n", static_cast<double>(took) / 1000);
		CHECK(took < 1500000 && one->inside && one->open);
		// It comes back when all is over: nothing more is sent, and it is not closed by us.
		const size_t sent = ports.Count(0, 0x86) + ports.Count(0, 0x88);
		one->hangs        = false;
		CHECK(Until([&] { return !one->inside; }));
		Rest();
		CHECK(ports.Count(0, 0x86) + ports.Count(0, 0x88) == sent && one->open);
	}
	for (const GripFault fault: {GripFault::NotOpened, GripFault::NotIt}) { // It cannot be opened a second time, or is another device then.
		MadeUpPorts ports;
		ports.fault = fault;
		const VirtualPad pad(BY_CABLE);
		Desk             desk(true, ports);
		CHECK(Until([&] { return desk.pads.Now().no_grips == fault; }) && (can(desk, 0) & (PAD_WAVEFORM | PAD_HAPTICS)) == PAD_HAPTICS);
		CHECK(ports.asked.maker == VALVE && ports.asked.product == BY_CABLE.product && ports.Opened() == 0);
	}
	{ // Two on one receiver, which has not the time for both: the second one vibrates simply. One on a cable does not count.
		MadeUpPorts      ports;
		auto             first = std::make_unique<VirtualPad>(BY_RECEIVER);
		Desk             desk(true, ports);
		CHECK(Until([&] { return (can(desk, 0) & PAD_WAVEFORM) != 0; }));
		const VirtualPad second({VALVE, 0x1304, "Another", false, false, true, 2, 1}), cable(BY_CABLE);
		CHECK(Until([&] { return desk.Count() == 3; }) && Until([&] { return desk.pads.Now().grips == 2; }));
		Rest();
		CHECK(ports.Opened() == 2);
		// Unplugged in the middle of it: off, and it is over with it.
		play(desk, 0, 20);
		first->Unplug();
		CHECK(Until([&] { return !desk.Is(0); }) && Until([&] {
			const std::lock_guard lock(ports.mutex);
			return !ports.all[0]->open && ports.all[0]->sent.back()[0] == 0x86;
		}));
		CHECK(Until([&] { return desk.pads.Now().grips == 2; }) && ports.Opened() == 3); // now the other one may
	}
	{ // By Steam Input it is an Xbox pad: nothing goes to it beside that.
		MadeUpPorts      ports;
		const VirtualPad steams({VALVE, STEAM_VIRTUAL_PAD, "Steam's"}), xbox(XBOX);
		Desk             desk(true, ports);
		CHECK(Until([&] { return desk.Count() == 1; }));
		Rest();
		CHECK(ports.Opened() == 0);
	}
}

// A controller that was left switched on by a program that did not come to its end.
void GripsLeftOn() {
	namespace fs        = std::filesystem;
	const fs::path mark = fs::temp_directory_path() / ("kytylink-grips-on-" + std::to_string(NowUs()));
	const auto     can  = [](Desk& desk) { return desk.Is(0) ? desk.link.Of(0).description->can : 0; };
	const auto     play = [](Desk& desk) {
		for (int i = 0, at = 0; i < 20; i++) {
			desk.link.Put(0, PadSound::Waveform, PAD_WAVEFORM_FORMAT, ToneOf(PAD_WAVEFORM_FORMAT, 100, at));
			SDL_Delay(5);
		}
	};
	const auto sent = [](MadeUpPorts& ports, size_t which) {
		const std::lock_guard lock(ports.mutex);
		return which < ports.all.size() ? ports.all[which]->sent : std::vector<std::vector<uint8_t>> {};
	};
	const std::vector<std::vector<uint8_t>> off {{0x86, 1, 2, 8}, {0x86, 1, 5, 8}};
	{ // It plays: the mark is there from the first sound to the proper end. The next start finds nothing.
		MadeUpPorts      ports;
		const VirtualPad pad(BY_CABLE);
		Desk             desk(true, ports, {.grips = true}, "nowhere", mark);
		CHECK(Until([&] { return (can(desk) & PAD_WAVEFORM) != 0; }) && !fs::exists(mark));
		play(desk);
		CHECK(fs::exists(mark) && Until([&] { return ports.Count(0, 0x86, 1) == 2; }) && fs::exists(mark));
		desk.pads.End();
		CHECK(!fs::exists(mark) && !desk.pads.Now().cured);
	}
	{ // The end finds it in the middle of a sound, and it does not answer: that is as if the program was killed.
		MadeUpPorts      ports;
		const VirtualPad pad(BY_CABLE);
		Desk             desk(true, ports, {.grips = true}, "nowhere", mark);
		CHECK(Until([&] { return (can(desk) & PAD_WAVEFORM) != 0; }));
		play(desk);
		const std::shared_ptr<MadeUpPorts::One> one = ports.all[0];
		one->hangs                                  = true;
		CHECK(Until([&] { return one->inside.load(); }));
		desk.pads.End();
		CHECK(fs::exists(mark));
		one->hangs = false;
		CHECK(Until([&] { return !one->inside; }));
		Rest();
	}
	{ // Another kind of pad, and a controller that is not sure to be one: nothing is sent, and it is not forgotten.
		MadeUpPorts ports;
		ports.fault = GripFault::NotIt;
		const VirtualPad sense(DUALSENSE), pad(BY_CABLE);
		Desk             desk(true, ports, {.grips = true}, "nowhere", mark);
		CHECK(Until([&] { return desk.pads.Now().no_grips == GripFault::NotIt; }));
		desk.pads.End();
		CHECK(ports.Opened() == 0 && fs::exists(mark));
	}
	{ // It is switched off also when it is to vibrate simply: twice, and that is all it gets. Then the mark goes.
		MadeUpPorts      ports;
		const VirtualPad pad(BY_CABLE);
		Desk             desk(true, ports, {}, "nowhere", mark);
		CHECK(Until([&] { return desk.pads.Now().cured; }) && Until([&] { return (can(desk) & (PAD_WAVEFORM | PAD_HAPTICS)) == PAD_HAPTICS; }));
		play(desk);
		CHECK(ports.Opened() == 1 && sent(ports, 0) == off && desk.pads.Now().no_grips == GripFault::None);
		desk.pads.End();
		CHECK(!fs::exists(mark));
	}
	std::ofstream(mark).put('\n');
	{ // And before it plays.
		MadeUpPorts      ports;
		const VirtualPad pad(BY_CABLE);
		Desk             desk(true, ports, {.grips = true}, "nowhere", mark);
		CHECK(Until([&] { return desk.pads.Now().cured && (can(desk) & PAD_WAVEFORM) != 0; }));
		Rest();
		std::vector<std::vector<uint8_t>> all;
		for (size_t i = 0; i < ports.Opened(); i++) {
			std::ranges::copy(sent(ports, i), std::back_inserter(all));
		}
		CHECK(all == off);
		play(desk);
		CHECK(ports.Count(ports.Opened() - 1, 0x86, 2) >= 2);
		desk.pads.End();
		CHECK(!fs::exists(mark));
	}
}

// Which controllers wait for another one: only those of the same receiver, and not for one that has failed.
void GripReceivers() {
	const auto        ports = std::make_shared<MadeUpPorts>();
	GripSounds        grips(ports);
	const auto        set   = [&](uint8_t number, uint32_t pad, const char* path) { grips.Set(number, {.pad = pad, .maker = VALVE, .product = BY_RECEIVER.product, .path = path, .plays = true}); };
	const auto        can   = [&](uint8_t number) { return Until([&] { return grips.Can(number); }); };
	set(0, 1, "a/1");
	set(1, 2, "a/2");
	set(2, 3, "b/1");
	set(3, 4, ""); // it may be any of them
	CHECK(can(0) && can(2) && ports->Opened() == 2);
	set(1, 2, "a/2");
	Rest();
	CHECK(!grips.Can(1) && !grips.Can(3) && grips.Failed(1) == GripFault::None && ports->Opened() == 2);
	// The first one takes nothing any more: it is the second one's turn.
	{
		const std::lock_guard lock(ports->mutex);
		for (const std::shared_ptr<MadeUpPorts::One>& one: ports->all) {
			one->takes = one->path != "a/1";
		}
	}
	for (int at = 0; grips.Failed(0) == GripFault::None && at < static_cast<int>(PAD_WAVEFORM_FORMAT.rate) * 5;) {
		grips.Play(0, NowUs(), PAD_WAVEFORM_FORMAT, ToneOf(PAD_WAVEFORM_FORMAT, 100, at));
		SDL_Delay(5);
	}
	CHECK(grips.Failed(0) == GripFault::Refused);
	set(1, 2, "a/2");
	CHECK(can(1) && ports->Opened() == 3 && grips.Can(2) && !grips.Can(0));
	// One that hangs still has its thread. Nobody waits for that either.
	set(0, 5, "b/2");
	Rest();
	CHECK(!grips.Can(0) && grips.Failed(0) == GripFault::None);
	const auto hang = [&](bool it_does) {
		const std::lock_guard lock(ports->mutex);
		for (const std::shared_ptr<MadeUpPorts::One>& one: ports->all) {
			one->hangs = it_does && one->path == "b/1";
		}
	};
	hang(true);
	for (int at = 0; grips.Failed(2) == GripFault::None && at < static_cast<int>(PAD_WAVEFORM_FORMAT.rate) * 5;) {
		grips.Play(2, NowUs(), PAD_WAVEFORM_FORMAT, ToneOf(PAD_WAVEFORM_FORMAT, 100, at));
		SDL_Delay(5);
	}
	CHECK(grips.Failed(2) == GripFault::Slow);
	set(0, 5, "b/2");
	CHECK(can(0) && ports->Opened() == 4);
	hang(false);
	grips.End();
}

int Places() {
	SystemSoundPlaces                          places;
	std::array<SoundDevice, SoundPlaces::MOST> devices;
	const size_t                               count = places.Devices(devices);
	size_t                                     known = 0, four = 0;
	for (size_t i = 0; i < count; i++) {
		known += devices[i].box != BoxId {} ? 1 : 0;
		four += devices[i].channels == PAD_SOUND_CHANNELS && devices[i].like_pad ? 1 : 0;
	}
	std::printf("%zu sound devices, the box is known of %zu, %zu like a DualSense's\n", count, known, four);
	return 0;
}

// A Deck's sensor, as Steam leaves it: off, on for one of its menus, and off again.
class MadeUpSwitch final: public MotionSwitch {
public:
	bool Send(const std::string& /*path*/, uint16_t maker, uint16_t product, const std::array<uint8_t, MOTION_REPORT>& report) override {
		const std::lock_guard lock(mutex);
		ok = ok && maker == VALVE && product == 0x1205 && (report == MotionReport(true) || report == MotionReport(false));
		written.push_back(report == MotionReport(true));
		on = works ? written.back() : on;
		return true;
	}
	std::vector<bool> Written() {
		const std::lock_guard lock(mutex);
		return written;
	}

	std::mutex        mutex;
	std::vector<bool> written;
	std::atomic<bool> on    = false;
	std::atomic<bool> works = true;
	bool              ok    = true;
};

void MotionThatIsOff() {
	const auto                 by = std::make_shared<MadeUpSwitch>();
	MadeUpPlaces               places;
	MadeUpPadsLink             link;
	const std::array<float, 3> none {}, gyro {1, -2, 3}, gravity {0, 9.8f, 0};
	const auto                 feed = [&](const VirtualPad& pad, bool on) { // as its driver does it, one report of both
		SDL_SendJoystickVirtualSensorData(pad.joy, SDL_SENSOR_GYRO, 4000000, on ? gyro.data() : none.data(), 3);
		SDL_SendJoystickVirtualSensorData(pad.joy, SDL_SENSOR_ACCEL, 4000000, on ? gravity.data() : none.data(), 3);
		SDL_UpdateJoysticks();
	};
	const auto run = [&](const VirtualPad& pad, const std::function<bool()>& until, uint32_t most_ms) {
		return Until([&] {
			feed(pad, by->on);
			SDL_Delay(3);
			return until();
		}, most_ms);
	};
	const auto motion = [&] {
		const auto states = link.Of(0).states;
		return !states.empty() && states.back().motion.has_value();
	};
	const auto told = [&] {
		const auto is = link.Of(0).description;
		return is && (is->can & PAD_GYRO) != 0;
	};
	{
		SdlPads pads(places);
		Error   error;
		pads.HidFolders("made-up, and not there", "made-up, and not there");
		pads.SwitchMotionBy(by);
		link.Connect();
		CHECK(pads.Begin(link, error));
		const VirtualPad deck({.maker = VALVE, .product = 0x1205, .name = "Made-up Deck", .motion = true, .surfaces = 2, .fingers = 1});
		CHECK(!run(deck, [&] { return !by->Written().empty(); }, 400)); // no title: it is left as it is
		CHECK(told() && !motion());
		pads.ToTitle(true);
		CHECK(run(deck, motion, 3000) && by->Written() == std::vector<bool> {true} && told());
		CHECK((link.Of(0).states.back().motion->gyro == std::array<float, 3> {1, -3, -2})); // GyroAim::Yaw: the quarter turn
		CHECK(run(deck, [&] { return pads.Now().moves; }, 1000) && !pads.Now().no_motion);
		by->on = false; // Steam closes its menu
		CHECK(run(deck, [&] { return !motion(); }, 1000));
		CHECK(run(deck, motion, 3000) && by->Written() == (std::vector<bool> {true, true}));
		pads.ToTitle(false); // it opens one, and has the sensor for itself: it is not taken away from it,
		CHECK(!run(deck, [&] { return by->Written().size() != 2; }, 400) && by->on);
		link.End(); // the title is over
		CHECK(run(deck, [&] { return !by->on; }, 1000) && by->Written() == (std::vector<bool> {true, true, false}));
		CHECK(run(deck, [&] { return !motion(); }, 1000));
		link.Connect();
		pads.ToTitle(true);
		CHECK(run(deck, [&] { return by->on && motion(); }, 3000));
		pads.End(); // it goes as it came
		CHECK(!by->on && by->Written() == (std::vector<bool> {true, true, false, true, false}) && by->ok);
	}
	{ // One that does not do it is not told as having one, and is not asked all the time.
		by->works = false;
		by->written.clear();
		SdlPads pads(places);
		Error   error;
		pads.HidFolders("made-up, and not there", "made-up, and not there");
		pads.SwitchMotionBy(by);
		pads.ToTitle(true);
		CHECK(pads.Begin(link, error));
		const VirtualPad deck({.maker = VALVE, .product = 0x1205, .name = "Made-up Deck", .motion = true, .surfaces = 2, .fingers = 1});
		CHECK(run(deck, [&] { return pads.Now().no_motion; }, 6000) && !motion() && told()); // for the title it would be a pad pulled out
		pads.ToTitle(false);
		CHECK(run(deck, [&] { return !told(); }, 1000));
		pads.ToTitle(true);
		by->on = true; // and then something comes after all
		CHECK(run(deck, motion, 2000) && !told());
		pads.ToTitle(false);
		CHECK(run(deck, told, 1000));
	}
	{ // Another maker's: nothing is written, and it is told as what it is.
		by->on = false;
		by->written.clear();
		SdlPads pads(places);
		Error   error;
		pads.HidFolders("made-up, and not there", "made-up, and not there");
		pads.SwitchMotionBy(by);
		pads.ToTitle(true);
		CHECK(pads.Begin(link, error));
		const VirtualPad pad({.product = 0x0b13, .name = "Only zeros", .motion = true});
		CHECK(run(pad, [&] { return pads.Now().no_motion; }, 6000) && told());
		pads.ToTitle(false);
		CHECK(run(pad, [&] { return !told(); }, 1000) && by->Written().empty());
	}
}

// Fingers on the title's picture, as SDL has them and as the mouse that gamescope makes of one.
void FingersOnTheScreen() {
	MadeUpPlaces   places;
	MadeUpPadsLink link;
	SdlPads        pads(places);
	Error          error;
	pads.HidFolders("made-up, and not there", "made-up, and not there");
	pads.FingersAsMouse(true);
	pads.Shows({.width = 1000, .height = 500, .picture = {0, 0, 1, 1}});
	link.Connect();
	pads.ToTitle(true);
	CHECK(pads.Begin(link, error));
	const auto last = [&](uint8_t pad) {
		const auto states = link.Of(pad).states;
		return states.empty() ? PadState {} : states.back();
	};
	const auto is = [&](uint8_t pad, bool down, uint16_t x, uint8_t presses, bool held) {
		return Until([&] {
			const PadState s = last(pad);
			return s.touches[0].down == down && (!down || s.touches[0].x == x) && s.presses[static_cast<size_t>(PadButton::Touchpad)] == presses && s.IsHeld(PadButton::Touchpad) == held;
		});
	};
	const auto can   = [&](uint8_t pad) { return link.Of(pad).description && (link.Of(pad).description->can & PAD_TOUCHPAD) != 0; };
	const auto mouse = [](Uint32 type, float x, float y, bool held) {
		SDL_Event e = {};
		e.type      = type;
		if (type == SDL_EVENT_MOUSE_MOTION) {
			e.motion.x     = x;
			e.motion.y     = y;
			e.motion.state = held ? SDL_BUTTON_LMASK : 0;
		} else {
			e.button.button = SDL_BUTTON_LEFT;
			e.button.down   = held;
			e.button.x      = x;
			e.button.y      = y;
		}
		SDL_PushEvent(&e);
	};
	const auto finger = [](Uint32 type, SDL_FingerID id, float x, float y) {
		SDL_Event e        = {};
		e.type             = type;
		e.tfinger.touchID  = 5;
		e.tfinger.fingerID = id;
		e.tfinger.x        = x;
		e.tfinger.y        = y;
		SDL_PushEvent(&e);
	};
	const VirtualPad xbox(XBOX);
	CHECK(Until([&] { return link.Of(0).description.has_value(); }));
	const VirtualPad dualsense(DUALSENSE);
	CHECK(Until([&] { return link.Of(1).description.has_value(); }) && !can(0));
	Rest();

	mouse(SDL_EVENT_MOUSE_MOTION, 250, 250, false); // a finger of gamescope's: the first pad's, for none was used yet
	mouse(SDL_EVENT_MOUSE_BUTTON_DOWN, 250, 250, true);
	CHECK(is(0, true, 16384, 0, false) && Until([&] { return can(0); })); // it can have been touched from now on, or the host would not look at it
	mouse(SDL_EVENT_MOUSE_BUTTON_UP, 250, 250, false);
	CHECK(is(0, true, 16384, 1, true) && is(0, false, 0, 1, false));
	dualsense.Button(SDL_GAMEPAD_BUTTON_SOUTH, true); // now this one is in the player's hands
	CHECK(Until([&] { return last(1).IsHeld(PadButton::South); }));
	SDL_Delay(150);
	mouse(SDL_EVENT_MOUSE_MOTION, 500, 250, false);
	mouse(SDL_EVENT_MOUSE_BUTTON_DOWN, 500, 250, true);
	mouse(SDL_EVENT_MOUSE_MOTION, 750, 250, true);
	CHECK(is(1, true, 49151, 0, false) && !last(0).touches[0].down);
	mouse(SDL_EVENT_MOUSE_BUTTON_UP, 750, 250, false);
	CHECK(is(1, false, 0, 0, false)); // it was a swipe

	for (int x = 500; x < 600; x += 10) { // a mouse is nothing to a title that has a pad, as before
		mouse(SDL_EVENT_MOUSE_MOTION, static_cast<float>(x), 250, false);
	}
	mouse(SDL_EVENT_MOUSE_BUTTON_DOWN, 600, 250, true);
	mouse(SDL_EVENT_MOUSE_BUTTON_UP, 600, 250, false);
	Rest();
	CHECK(is(1, false, 0, 0, false) && last(1).touches[0].count == 1);

	finger(SDL_EVENT_FINGER_DOWN, 3, 0.25f, 0.5f); // SDL's own, two of them
	finger(SDL_EVENT_FINGER_DOWN, 4, 0.75f, 0.5f);
	CHECK(is(1, true, 16384, 0, false) && Until([&] { return last(1).touches[1].down && last(1).touches[1].x == 49151; }));
	pads.ToTitle(false); // the panel opens, or something of Steam's
	CHECK(is(1, false, 0, 0, false) && Until([&] { return !last(1).touches[1].down; }));
	pads.ToTitle(true);
	Rest();
	finger(SDL_EVENT_FINGER_MOTION, 3, 0.3f, 0.5f);
	finger(SDL_EVENT_FINGER_UP, 3, 0.3f, 0.5f);
	finger(SDL_EVENT_FINGER_UP, 4, 0.75f, 0.5f);
	Rest();
	CHECK(is(1, false, 0, 0, false)); // whoever was down then is nobody
	mouse(SDL_EVENT_MOUSE_MOTION, 250, 250, false); // the same with the mouse that gamescope makes of one
	mouse(SDL_EVENT_MOUSE_BUTTON_DOWN, 250, 250, true);
	CHECK(is(1, true, 16384, 0, false));
	pads.ToTitle(false);
	CHECK(is(1, false, 0, 0, false));
	const uint8_t begun = last(1).touches[0].count;
	mouse(SDL_EVENT_MOUSE_MOTION, 300, 250, true);
	pads.ToTitle(true);
	Rest();
	mouse(SDL_EVENT_MOUSE_MOTION, 350, 250, true);
	SDL_Delay(600); // it would hold the touch pad pressed by now
	mouse(SDL_EVENT_MOUSE_BUTTON_UP, 350, 250, false);
	Rest();
	CHECK(is(1, false, 0, 0, false) && last(1).touches[0].count == begun);
	mouse(SDL_EVENT_MOUSE_MOTION, 500, 250, false);
	mouse(SDL_EVENT_MOUSE_BUTTON_DOWN, 500, 250, true);
	CHECK(is(1, true, 32768, 0, false));
	mouse(SDL_EVENT_MOUSE_MOTION, 750, 250, true); // a swipe, which presses nothing
	mouse(SDL_EVENT_MOUSE_BUTTON_UP, 750, 250, false);
	CHECK(is(1, false, 0, 0, false));
	pads.Shows({});                   // the player only looks on
	Rest();
	finger(SDL_EVENT_FINGER_DOWN, 3, 0.25f, 0.5f);
	finger(SDL_EVENT_FINGER_UP, 3, 0.25f, 0.5f);
	Rest();
	CHECK(is(1, false, 0, 0, false));
}

} // namespace

int main(int argc, char** argv) {
	NoErrorWindows();
	if (argc == 2 && std::strcmp(argv[1], "places") == 0) {
		return SDL_Init(SDL_INIT_AUDIO) ? Places() : 1;
	}
	if (argc == 3 && std::strcmp(argv[1], "box") == 0) {
		for (const uint8_t b: SystemBoxOfPad(argv[2])) {
			std::printf("%02x", b);
		}
		std::printf("\n");
		return 0;
	}
	for (const char* driver: {SDL_HINT_JOYSTICK_HIDAPI, SDL_HINT_XINPUT_ENABLED, SDL_HINT_JOYSTICK_RAWINPUT, SDL_HINT_JOYSTICK_DIRECTINPUT, SDL_HINT_JOYSTICK_WGI,
	                          SDL_HINT_JOYSTICK_GAMEINPUT, SDL_HINT_JOYSTICK_MFI, SDL_HINT_JOYSTICK_IOKIT}) {
		SDL_SetHintWithPriority(driver, "0", SDL_HINT_OVERRIDE);
	}
	SDL_SetHint(SDL_HINT_AUDIO_DRIVER, "disk");
	SDL_SetHint(SDL_HINT_AUDIO_DISK_OUTPUT_FILE, PLAYED.c_str());
	SDL_SetHint(SDL_HINT_AUDIO_DISK_INPUT_FILE, HEARD.c_str());
	SDL_SetHint(SDL_HINT_AUDIO_DEVICE_SAMPLE_FRAMES, "480"); // as Windows' devices, and whole milliseconds, which is all that the driver can wait
	SDL_SetHint(SDL_HINT_NO_SIGNAL_HANDLERS, "1");
	SDL_unsetenv_unsafe("SDL_GAMECONTROLLER_ALLOW_STEAM_VIRTUAL_GAMEPAD"); // Steam sets it for what it starts, and it has to go without that
	const struct Files {
		~Files() {
			std::filesystem::remove(PLAYED);
			std::filesystem::remove(HEARD);
		}
	} files;
	std::vector<int16_t> sound(48000 * 2 * 20, 8192);
	SDL_SaveFile(HEARD.c_str(), sound.data(), sound.size() * 2);
	SdlPads::BeforeSdl();
	{
		MadeUpPadsLink link;
		SdlPads        pads;
		Error          error;
		CHECK(!pads.Begin(link, error) && error.Any()); // SDL is not there yet
	}
	if (!SDL_Init(SDL_INIT_GAMEPAD | SDL_INIT_AUDIO)) {
		std::printf("FAILED: %s\n", SDL_GetError());
		return 1;
	}
	int             n    = 0;
	SDL_JoystickID* real = SDL_GetJoysticks(&n);
	SDL_free(real);
	if (n != 0 || std::strcmp(SDL_GetCurrentAudioDriver(), "disk") != 0) {
		std::printf("FAILED: there is a real pad, or real sound. Nothing was opened\n");
		SDL_Quit();
		return 1;
	}
	ComingAndGoing();
	Many();
	States();
	ButtonsSwapped();
	BehindAnotherWindow();
	TwoSurfaces();
	Clicks();
	OneTrackpad();
	DeckInTheHands();
	ClicksAreFelt();
	ChordAndKeys();
	SteamInput();
	OnePress();
	SwapInTitle();
	NotFromSteam();
	NoRight();
	OnlySteams();
	MotionThatIsOff();
	FingersOnTheScreen();
	Effects();
	GripHaptics();
	GripReceivers();
	GripsLeftOn();
	Stuck();
	Sound();
	SDL_Quit();
	return Result();
}
