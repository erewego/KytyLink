#ifndef KYTYLINK_APP_UI_BACKDROP_H_
#define KYTYLINK_APP_UI_BACKDROP_H_

#include "app/ui/data.h"
#include "app/ui/element.h"
#include "app/ui/texture.h"

#include <imgui.h>

#include <array>
#include <string>
#include <vector>

namespace KytyLink {

// The background and the logo of the title that the library is about. When it has been about another one for a moment, that one's fade over it; until
// then nothing of it is asked for, so that whoever runs through the titles loads none on the way.
class Backdrop {
public:
	static constexpr size_t      MOST  = 2; // backgrounds and pictures of a start in the graphics card's memory, those on their way out among them: 17 MB, and the logos come on top
	static constexpr PictureSize SMALL = {1280, 720};
	static constexpr PictureSize LARGE = {1920, 1080}; // no picture kept is larger

	// What the page is about the title for. In the library it must have stayed for a moment, on a card and in a start not; and only a start shows the picture of one.
	enum class For : uint8_t { Library, Card, Start };

	// The page that they are for.
	struct Page {
		PictureSize size;      // of the pictures, at most
		float       shape = 0; // its width by its height
		float       clear = 1; // so much of its height is free of text and of the dark below it while a title starts
	};

	// What is known of one title, and how much of it is there by now (0 to 1).
	struct Side {
		std::string title;
		Texture     picture;
		Texture     logo;
		Rect        logo_at;             // of the layer that it is on, 0 to 1. A little of what lies around the logo is in it:
		Rect        logo_solid;          // the logo itself, of that
		float       layer_shape = 0;     // that layer's width by its height
		bool        logo_low    = false; // at its place it would lie where the text of a start stands. It takes the place of the name there, and the picture of the start is without its layer
		int         asked       = 0;     // width of the background
		int         layer_asked = 0;     // and of the layer, by which that came
		int         start_asked = 0;
		float       seen        = 0;     // the background
		float       logo_seen   = 0;

		// The picture of a start waits in the main memory, one picture in all once the layer lies on it: a start has no time to ask for it, and a title that is only looked at needs no
		// room for it in the graphics card.
		TitlePicture start;
		TitlePicture layer;               // until it lies on that
		bool         start_whole = false; // it does, or there is none that is to
		Texture      started;             // that picture, while the title starts
		float        start_seen  = 0;
		float        logo_alone  = 0; // the title starts without that picture: the logo is seen by itself, and not a second time beside the one on its layer
	};

	static PictureSize SizeFor(int width, int height); // of the page, in pixels

	void Clear(); // before its ImGui context goes; the renderer has let go of all textures
	void BeginFrame();
	void LetAllGo();
	void Follow(AppData& data, const std::string& title, For use, const Page& page, uint64_t now_us, float seconds); // the page is about this title; empty: none
	void Rest(); // another page is shown

	[[nodiscard]] const Side&        Here() const { return m_here; }
	[[nodiscard]] const Side&        Before() const { return m_before; } // it goes, under the one above; without a title: none
	[[nodiscard]] const std::string& Title() const { return m_here.title; }
	[[nodiscard]] const std::string& Wanted() const { return m_wanted; } // it may not have stayed for long enough yet
	[[nodiscard]] bool               IsSeen() const { return m_here.seen > 0 || m_here.start_seen > 0 || m_before.seen > 0; }
	[[nodiscard]] size_t             Count() const; // of those that MOST is about

private:
	struct Leaving {
		Texture texture;
		bool    background = false;
	};
	void LetGo(Texture& texture, bool background);
	void LetGo(Side& side);
	void LetStartGo(Side& side);
	void Ask(AppData& data, For use, const Page& page);
	void AskForLayer(AppData& data, const Page& page);
	void AskForStart(AppData& data, PictureSize size);

	Side                 m_here;
	Side                 m_before;
	std::vector<Leaving> m_leaving;
	std::string          m_wanted;
	uint64_t             m_since = 0; // the page is about it
	float                m_turn  = 1; // from the one before to this one
};

} // namespace KytyLink

#endif // KYTYLINK_APP_UI_BACKDROP_H_
