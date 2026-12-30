#include "app/window/windowPointer.h"

#include "app/system/thisSystem.h"

#include <SDL3/SDL.h>

#include <algorithm>
#include <cmath>
#include <utility>

namespace KytyLink {

namespace {

constexpr const char* HEADSETS_EDITION = "steamos vr"; // SteamOS for a headset, which has no screen but its own
constexpr const char* GAMESCOPE        = "gamescope";

constexpr float USUAL_SIZE = 32; // pixels of the picture, where the window's scale is 1
constexpr int   LEAST_SIZE = 16;
constexpr int   MOST_SIZE  = 128;

// Parts of the picture's width.
constexpr float RADIUS  = 0.32f;
constexpr float EDGE    = 0.06f; // the dark one, around it
constexpr float PRESSED = 0.7f;  // it is so much smaller then

constexpr float LEAST_EDGE = 1.5f; // pixels: a thinner one is grey

std::string Said(const char* name) {
	const char* const value = SDL_getenv(name);
	return value != nullptr ? value : "";
}

} // namespace

WindowPointer::Place WindowPointer::Here() {
	Place place {.edition = ThisSystem::Edition(), .desktop = Said("XDG_CURRENT_DESKTOP")};
	place.nested    = !Said("KDE_FULL_SESSION").empty();
	place.gamescope = place.desktop == GAMESCOPE || !Said("GAMESCOPE_WAYLAND_DISPLAY").empty();
	return place;
}

// Such a desktop is itself a window of the headset's gamescope, and hands on what that one says of itself: so it is asked first. It has its own arrow for all that is in it.
WindowPointer::Look WindowPointer::Choose(const Place& place, std::string_view wish) {
	if (wish == "dot" || wish == "arrow") {
		return {wish == "dot", "that is wanted"};
	}
	if (place.edition != HEADSETS_EDITION) {
		return {false, place.gamescope ? "gamescope shows the window, and nothing says that it does so in a headset" : ""};
	}
	if (place.nested || (!place.desktop.empty() && place.desktop != GAMESCOPE)) {
		return {false, "the window is on the headset's desktop"};
	}
	if (!place.gamescope) {
		return {false, "this is a headset, and nothing says that its gamescope shows the window"};
	}
	return {true, "a headset's laser points"};
}

int WindowPointer::SizeFor(float scale) {
	const float all = USUAL_SIZE * (scale > 0 ? scale : 1); // (SDL has 0 for one that it does not know)
	return std::clamp(2 * static_cast<int>(std::lround(std::min(all, static_cast<float>(MOST_SIZE)) / 2)), LEAST_SIZE, MOST_SIZE); // (even: so its middle is at a pixel's corner, which is the hot spot)
}

// White on black, for it is seen on every colour. The black is there up to the rim, where it goes over into nothing: so it is the same whether whoever shows it takes the colours as multiplied by the alpha or not.
SDL_Surface* WindowPointer::Picture(int size, bool pressed) {
	SDL_Surface* const picture = SDL_CreateSurface(size, size, SDL_PIXELFORMAT_ARGB8888);
	if (picture == nullptr) {
		return nullptr;
	}
	const auto  all    = static_cast<float>(size);
	const float radius = all * RADIUS * (pressed ? PRESSED : 1);
	const float white  = radius - std::max(all * EDGE, LEAST_EDGE);
	const auto  covers = [](float to, float at) { return static_cast<Uint32>(std::lround(255 * std::clamp(to - at + 0.5f, 0.0f, 1.0f))); };
	for (int y = 0; y < size; y++) {
		auto* const row = reinterpret_cast<Uint32*>(static_cast<Uint8*>(picture->pixels) + static_cast<ptrdiff_t>(y) * picture->pitch);
		for (int x = 0; x < size; x++) {
			const float  at    = std::hypot(static_cast<float>(x) + 0.5f - all / 2, static_cast<float>(y) + 0.5f - all / 2);
			const Uint32 light = covers(white, at);
			row[x]             = covers(radius, at) << 24u | light << 16u | light << 8u | light;
		}
	}
	const SDL_PropertiesID about = SDL_GetSurfaceProperties(picture); // (SDL goes by this, and not by what is said beside it)
	SDL_SetNumberProperty(about, SDL_PROP_SURFACE_HOTSPOT_X_NUMBER, size / 2);
	SDL_SetNumberProperty(about, SDL_PROP_SURFACE_HOTSPOT_Y_NUMBER, size / 2);
	return picture;
}

bool WindowPointer::Make(int size) {
	std::array<SDL_Cursor*, 2> made = {};
	for (size_t i = 0; i < made.size(); i++) {
		SDL_Surface* const picture = Picture(size, i == 1);
		made[i]                    = picture != nullptr ? SDL_CreateColorCursor(picture, 0, 0) : nullptr;
		SDL_DestroySurface(picture);
		if (made[i] == nullptr) {
			SDL_DestroyCursor(made[0]);
			return false;
		}
	}
	SDL_SetCursor(made[m_pressed ? 1 : 0]); // (before the ones that were there go: SDL would show the arrow in between)
	for (auto* const cursor: std::exchange(m_cursors, made)) {
		SDL_DestroyCursor(cursor);
	}
	m_size = size;
	return true;
}

void WindowPointer::End() {
	for (auto*& cursor: m_cursors) {
		SDL_DestroyCursor(std::exchange(cursor, nullptr)); // (SDL goes back to the arrow by itself)
	}
	m_size = 0;
	m_dot = m_pressed = false;
}

void WindowPointer::Take(const SDL_Event& e) {
	if ((e.type == SDL_EVENT_MOUSE_BUTTON_DOWN || e.type == SDL_EVENT_MOUSE_BUTTON_UP) && e.button.button == SDL_BUTTON_LEFT) {
		m_pressed = e.type == SDL_EVENT_MOUSE_BUTTON_DOWN;
	} else if (e.type == SDL_EVENT_WINDOW_FOCUS_LOST) { // whatever comes next is another window's
		m_pressed = false;
	}
}

bool WindowPointer::Follow(SDL_Window* window, bool hidden) {
	if (SDL_CursorVisible() == hidden) {
		hidden ? SDL_HideCursor() : SDL_ShowCursor();
	}
	if (!m_dot || hidden) {
		return true;
	}
	// In the window's own units: a system that shows a window with more pixels than those does the same with the pointer.
	const float density = window != nullptr ? SDL_GetWindowPixelDensity(window) : 1;
	const int   size    = SizeFor(window != nullptr && density > 0 ? SDL_GetWindowDisplayScale(window) / density : 1);
	if (size != m_size && !Make(size)) {
		End();
		return false;
	}
	if (auto* const cursor = m_cursors[m_pressed ? 1 : 0]; SDL_GetCursor() != cursor) {
		SDL_SetCursor(cursor);
	}
	return true;
}

} // namespace KytyLink
