#include "app/window/options.h"

#include <cstdlib>
#include <string_view>

namespace KytyLink {

namespace {

constexpr uint32_t MOST_SIZE = 16384;

std::filesystem::path PathOf(const char* text) {
	return {std::u8string(reinterpret_cast<const char8_t*>(text))};
}

bool ReadNumber(const char* text, const char*& end, uint32_t most, uint32_t& number) {
	char*               after = nullptr;
	const unsigned long n     = std::strtoul(text, &after, 10);
	number                    = static_cast<uint32_t>(n);
	end                       = after;
	return *text >= '0' && *text <= '9' && n != 0 && n <= most;
}

bool ReadSize(const char* text, uint32_t& width, uint32_t& height) {
	return ReadNumber(text, text, MOST_SIZE, width) && *text == 'x' && ReadNumber(text + 1, text, MOST_SIZE, height) && *text == '\0';
}

} // namespace

const char USAGE[] = "kytylink [...]\n"
                     "\n"
                     "  --connect ADDRESS  of the host, ADDRESS:PORT or [ADDRESS]:PORT; the port is 47800 if not said\n"
                     "  --window           in a window, a VR game too. If nothing is said, such a game goes into the headset when there is one, and all else is in the window\n"
                     "  --fullscreen       the window over the whole screen. Without this it opens as the settings page says, with --window alone in a window\n"
                     "  --headset          all of it in the headset, and waits for it when it is not there yet\n"
                     "  --size WxH         of the window, 1280x720 if not said\n"
                     "  --picture WxH      of the title at most; if not said, what the screen has. Also on the settings page\n"
                     "  --full-colour W    on or off, whatever the settings page says, until it is changed there\n"
                     "  --due-times W      off, on or even: Frame pacing in the same way. Or compare: off and even in turn, ten seconds each, and report.txt says each minute what came of either\n"
                     "  --grip-haptics     a title's fine haptics on the grips of a Steam Controller (2026). For trying: nobody has done it with a real one yet\n"
                     "  --plain-vibration  a Steam Controller vibrates simply, without the fine haptics on its grips, whatever else is said\n"
                     "  --stereo           sound in two channels, also with a 5.1 or 7.1 output\n"
                     "  --mark-video       marks what the app sends as video (DSCP AF41). For trying: on some Wi-Fi more is lost with it. What Kyty sends is Kyty's to mark\n"
                     "  --log FILE         writes there what happens, and each second how it goes\n"
                     "  --report FOLDER    for report.txt, which is written at each start; if not said, the app's own. With --hidden there is none\n"
                     "\n"
                     "Only from the package for a Steam Frame:\n"
                     "  --install          asks, then puts the package where it stays, ~/.local/share/kytylink/app, in place of an older one, and adds it to the menu and to Steam\n"
                     "  --yes              with --install: it does not ask, but leaves a newer version alone; with --older not that either\n"
                     "  --files            with --install: the package and the menu, and nothing of Steam's. So the app updates itself\n"
                     "  --remove           asks, and takes all of that away again\n"
                     "\n"
                     "For tests:\n"
                     "  --secret FILE      in place of pairing. The host needs the same; \"two_ends secret FILE\" makes one\n"
                     "  --keys FOLDER      for this device's key and the hosts it is paired with, in place of the user's own; it has to be there\n"
                     "  --asks-at ADDRESS  only there, ADDRESS:PORT, it asks which hosts there are; with --hidden it asks nobody if this is not said\n"
                     "  --steam FOLDER     in place of the player's Steam; with --hidden there is none if this is not said\n"
                     "  --picture-test     in a headset: for 20 seconds a picture that shows what it does with fine steps and with light beyond white\n"
                     "  --self-check       says its version and ends. A KytyLink asks a newer one so, before that takes its place, whether it starts here\n"
                     "  --hidden           nothing is to be seen or heard, and no real controller is touched\n"
                     "  --seconds N        ends after that\n"
                     "  --trace FILE       writes there when each picture was taken and shown, and when it was seen if the graphics card's driver says it\n"
                     "  --fkat FILE        the same, and what the marks of a host that draws some into its pictures say of each: for tools/fkat.py. Not in a headset\n";

bool ReadOptions(int count, const char* const* args, Options& options) {
	options = {};
	for (int i = 0; i < count; i++) {
		const std::string_view word = args[i];
		if (word == "--window") {
			options.face       = Face::Window;
			options.fullscreen = options.fullscreen.value_or(false); // (a start script may have said the other)
			continue;
		}
		if (word == "--fullscreen") {
			options.fullscreen = true;
			continue;
		}
		if (word == "--install" || word == "--remove") {
			options.task = word == "--install" ? Task::Install : Task::Remove;
			continue;
		}
		if (word == "--self-check") {
			options.task = Task::SelfCheck;
			continue;
		}
		if (word == "--files") {
			options.files = true;
			continue;
		}
		if (word == "--yes") {
			options.yes = true;
			continue;
		}
		if (word == "--older") {
			options.older = true;
			continue;
		}
		if (word == "--headset") {
			options.face = Face::Headset;
			continue;
		}
		if (word == "--grip-haptics") {
			options.grip_haptics = true;
			continue;
		}
		if (word == "--plain-vibration") {
			options.plain_vibration = true;
			continue;
		}
		if (word == "--mark-video") {
			options.mark_video = true;
			continue;
		}
		if (word == "--stereo") {
			options.stereo = true;
			continue;
		}
		if (word == "--hidden") {
			options.hidden = true;
			continue;
		}
		if (word == "--picture-test") {
			options.picture_test = true;
			continue;
		}
		if (++i == count || *args[i] == '\0') {
			return false;
		}
		const char* value = args[i];
		const char* end   = value;
		if (word == "--connect") {
			options.connect = value;
		} else if (word == "--secret") {
			options.secret = PathOf(value);
		} else if (word == "--keys") {
			options.keys = PathOf(value);
		} else if (word == "--asks-at") {
			Address at;
			options.asks_at = value;
			if (!ReadAddress(value, at)) {
				return false;
			}
		} else if (word == "--log") {
			options.log = PathOf(value);
		} else if (word == "--report") {
			options.report = PathOf(value);
		} else if (word == "--steam") {
			options.steam = PathOf(value);
		} else if (word == "--full-colour") {
			options.full_colour = std::string_view(value) == "on";
			if (!*options.full_colour && std::string_view(value) != "off") {
				return false;
			}
		} else if (word == "--due-times") {
			const std::string_view is = value;
			options.pacing            = is == "off" ? Pacing::Off : is == "on" ? Pacing::Automatic : is == "even" ? Pacing::Even : Pacing::Compare;
			if (*options.pacing == Pacing::Compare && is != "compare") {
				return false;
			}
		} else if (word == "--trace") {
			options.trace = PathOf(value);
		} else if (word == "--fkat") {
			options.fkat = PathOf(value);
		} else if (word == "--size") {
			if (!ReadSize(value, options.width, options.height)) {
				return false;
			}
		} else if (word == "--picture") {
			if (!ReadSize(value, options.picture_width, options.picture_height)) {
				return false;
			}
		} else if (word != "--seconds" || !ReadNumber(value, end, 1000000, options.seconds) || *end != '\0') {
			return false;
		}
	}
	options.plain = count == 0 || (count == 1 && std::string_view(args[0]) == "--fullscreen");
	return options.secret.empty() || options.keys.empty();
}

bool ReadHost(const std::string& text, Address& address) {
	const std::string port = ":" + std::to_string(DEFAULT_PORT);
	return ReadAddress(text.c_str(), address) || ReadAddress((text + port).c_str(), address) || ReadAddress(("[" + text + "]" + port).c_str(), address);
}

} // namespace KytyLink
