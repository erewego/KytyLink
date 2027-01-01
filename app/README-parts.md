# The parts of the app and where they meet

Each part sees of the others only the headers named here.

| Part | Folder | Makes | Gets |
|---|---|---|---|
| SystemList: finding hosts, pairing, the list of those that are known | `session/systemList.h` | `SystemList`, for `AppData` of any app; the host's side of it: `HostPairing`, `Announcer` | - |
| Session: connection, datagrams, greeting | `session/` | `Session`, `PlayerFeed`, `PadsLink`: all are `AppSession` (`session/appSession.h`, target `kytylink_app_session`) | - |
| Library: the titles of a system, their pictures, starting and closing ([SERVICE.md](../docs/SERVICE.md)) | `session/appLibrary.h`, `session/keptArt.h` | `TitleLibrary` (`app/library.h`): `AppLibrary`, target `kytylink_app_library`, which has SDL for PNG | - |
| Player: decoder, picture, menu over it, sound | `app/player/` | `Screen`, `SoundOut` (`parts.h`) | `PlayerFeed` |
| Pads | `app/pads/` | `Pads` (`parts.h`) | `PadsLink` |
| Pages | `app/ui/`, `app/icon/` | `Pages`, `SdlEvents` | `AppData` |
| System: what each operating system does in its own way. One file for each | `app/system/` | `ThisSystem::` | - |
| Report: `report.txt`, crashes, hangs | `app/report/` | `ReportFile` | what the window and the screens write |
| Headset: OpenXR, what hangs in the room, its controllers. In place of the player's `Screen` | `app/headset/` | `HeadsetScreen` (a `PlayerScreen`), `ControllerPad` | `PlayerFeed`, `PadsLink` |
| Update: looks for a newer version of the app, and puts it in place ([SECURITY.md](../docs/SECURITY.md#a-newer-version)). Each system has its own way to fetch (`fetcher.h`) and its own place (`place.h`) | `app/update/` | `Updater` | - |
| Window: the loop (`AppWindow`) for window and headset, joins all of them; `PagesData` is the pages' `AppData`, and joins library and session; `WindowFeed` between session and screen | `app/window/`, `app/main.cpp` | the program | `Session`, `TitleLibrary`, `Screen` or `HeadsetScreen`, `SoundOut`, `Pads`, `Pages` |

| Thread | Whose | Calls |
|---|---|---|
| First of the program | window | SDL events, pages, `Session`, `Screen` (and it `TakePicture`, `TakeOverlay`, `Wait`), Begin / End / Set of all parts |
| Sound | SDL's, for `SoundOut` | `PlayerFeed::TakeSound` only |
| Pads, each 1 to 2 ms | `Pads` | all of `PadsLink`, nothing else |
| Connection, datagrams | session | nobody outside |
| Library's connection; its pictures: the disk, unpacking. Both only when there is something of it | `AppLibrary` | nobody outside |
| Controllers' models (`HandModels`): reads the files that a headset gives. Only while there is one to read | headset | nobody outside |
| Updates: looks, downloads, unpacks; else it sleeps. Ends at once, whatever the network is at. Only in a build with keys (`app/update/releaseKeys.h`) | `Updater` | nobody outside |
| Pairing, only meanwhile; finding, which sleeps between its questions | `SystemList` | nobody outside |

No thread waits for another one but in `End`. The session locks for microseconds and copies nothing of a picture; the menu is unpacked by the connection's thread.
One object in the session owns the `DatagramWay` and all that seals with its `End()` (`PadSoundSender`, `PadMicrophone`), made anew for each connection.

**Order**: SDL, window, `Session` and library, `Screen`, `SoundOut`, `Pads`; the end the other way round. Feed and link stay as long as the session, with or without a connection.

**Alone in a test**: `tests/made-up-parts.h` has a session without a network, its feed and its link, and a library (`MadeUpLibrary`). The other way round a test calls the feed and link of an
`AppSession`, with a `HostSession` on the loopback and the made-up title of `tests/made-up-title.h`; the program `made_up_host` is that for trying the whole app by hand, on
this machine or another. A headset: `tests/made-up-headset.h` answers OpenXR's calls within the program and shows what each eye sees; no test may ask the real loader, which would start
SteamVR. Pads: SDL's virtual ones, never a real one. Sound: SDL's dummy driver. Picture: `Screen::Begin` without a window.

**Build**: each part has its own `app/<folder>/part.cmake`, which `CMakeLists.txt` takes in at its end when it is there: its libraries, and its tests
`if (PROJECT_IS_TOP_LEVEL)`. Paths in it begin at the repository. It links `kytylink_app_parts`; for SDL and ImGui it has `include(cmake/sdl3.cmake)` and
`include(cmake/imgui.cmake)`, which several parts may do. Style, warnings, no exceptions and no RTTI as for `transport/`, which with `protocol/` needs none of the two.

**In a headset** a refresh is `HeadsetScreen::Look` (waits for its turn; where the player is, the controllers), the pages, `Draw`. The headset's state goes to `AppSession` with each `Look`,
also while nobody wears it. Its controllers are one pad with a number that `SdlPads::Reserve` keeps free, and the only one that the window's thread serves. `HandMotion` makes that pad's gyro of one of them, by how it is
turned from one refresh to the next, and not by the speed that OpenXR gives, which is wrong in some runtimes (the report says what `SpeedCheck` finds). Everything is placed
from the seat: the room's forward at the head's height, or where the player recentred, in the headset's own software or in the title (`Headset::Recentre`). `app/headset/` knows no window and no maker's extension that it could not do without, and of SDL only how a picture is unpacked.

**The controllers beside the pages**: `HandModels` asks the headset's software for its models (`XR_EXT_interaction_render_model`, whose buttons move, or `XR_FB_render_model`) and says where each part is; `HandsLayer` draws them, one layer
for each hand, into the part of the eyes' view that the hand covers. Nothing is drawn while nothing moves, and neither is called while a title is alone. The files are data from outside: `glbReader`, `json` and `modelPicture` have bounds for all of it, and what cannot be read is
replaced by `PlainHand` with a line in the report. No model of any maker is in this repository or in a test (`tests/made-up-model.h` makes its own). Pictures in KTX2 are not read: such a model is grey. `KYTYLINK_HANDS=plain` shows the
app's own shape, and `off` the beam alone.

**The pointer** is a dot where a headset's laser points. In the app's own VR pages `HeadsetScreen` hangs it where the beam meets the page, as a layer of its own: the pages draw none and stay as they are while it moves. In the window it is a
cursor of SDL's (`WindowPointer`), and only on SteamOS for a headset (`VARIANT_ID=vr`) when its gamescope shows the window directly; its desktop, and every other system, keep their arrow. The report says which and why, and
`KYTYLINK_POINTER=dot` or `arrow` settles it by hand.

**A window that goes into the headset** (`Face::Automatic`): `PagesData::WantsHeadset` says when. With a service that is `SystemNow::headset` of the title that the player is on his way to, as soon as it takes apps and before
the session is opened, so that there is one connection and the host hears of the headset at once; without one it is `Agreement::eyes`, and the session is opened anew, because what kind of app it is a host hears only
in the greeting. `AppWindow::FollowTitle` then ends the window's screen, starts the headset's software and gives the feed to its screen, and the other way round. Of the two screens one is begun at a time. A headset
that is lost is not waited for there: the library comes, and the session stays as it is, with a headset that nobody wears, until the player goes to the title again.

**SteamVR's menu before the title** (Linux, `app/window/steamVrMenu.h`): a flat app is seen in that menu, and it may stay open when the app goes into the headset: the session is then seen, but without focus. `MenuInTheWay` says when that is so (worn, without focus for 0.4 s, in the first 15 s after the app has come in), and `SteamVrTool` runs SteamVR's own `vrcmd --hidedashboard` once. A menu that the player opens afterwards stays open.

**The emulator's figures at a hand** (`app/headset/overlayPlace.h`): `OverlayPlace` says where they hang, as the grip sees it, and the runtime puts them there. While the emulator's menu is open (`OverlayHead::wants_input`) the other hand can take them: `Take` comes
at the beginning of a refresh, before anybody else has the controllers, and leaves out what that hand does with them. Where they were put goes to `Settings::figures` by way of `HeadsetLook::figures`, and comes back with `HeadsetScreen::FiguresAt`.

**The report** (`ReportFile`) has each line at once, so that a crash loses none. At 384 KB it is written anew, from its first 32 KB, a line that says how much is left out, and its latest 256 KB. The thread that looks for hangs does
that beside the others, in `report-next.txt`, which is then renamed: one of the two is whole at any time, and a crash in between is found at the next start. Where that fails it is full at 480 KB, and says so. What may come often
has bounds of its own for each session (`HeadsetFacts`, `FewLines`), so that one session does not push out the others.

**A page that stands still** is not drawn at each refresh in a window. `ScreenVulkan` alone decides: it has the picture's print (`PagesDrawing::Print`, of all corners, clips and textures) and draws when that is another one, when the
window or a screen has changed, and each half second, should the system have lost it. When it has been the same for a second and nobody has touched anything, `AppWindow::WaitWhileStill` also makes the page only 20 times a second, and
looks for presses each 8 ms meanwhile; the first one ends the waiting. With a title, on the way to one and in the headset nothing of this is so. `KYTYLINK_DRAW=always` in the environment draws at each refresh, as before, to compare.
On a desktop Steam draws its overlay with the window's own pictures and the app is not told: there, started by Steam, each refresh is drawn as before. gamescope draws over the window itself; whether that wants more than two pictures a second from it was not tried.

**Another system** takes a file beside `app/system/thisSystem.h`: folders, names, how the network is kept awake, how a fault is shown. The clock (`NowUs`), the sockets and the threads are
those of `transport/` and `session/`; window, sound, pads and what keeps the screen on are SDL's. On Android SDL's activity starts `main` (packages/quest), there is no window, and only
`app/headset/xrStart.cpp` and `cmake/openxr.cmake` know of it beside that. When the system puts the app away the connection ends, and comes back with it (`PagesData::Rest`).

**How pictures are unpacked** is found out for each graphics card and driver at the first start (`DecoderChoice`): PyroWave has two ways, and a known picture says which is right and quicker. It
goes on between two refreshes while the pages are seen, is kept in `decoder.txt` beside the report, and a way that ended the program is not tried again until the player asks for a report.
Full colour (4:4:4) is on by default, and the host decides when it runs (`session/fullColour.h`). A second known picture then says whether the chosen way is right in full colour too. If not, or when there is no room for the planes of such a picture, `Screen::Can` says so, the host is
told, and pictures come in 4:2:0. A headset does not ask for full colour yet.

**Two connections** (`PagesData`): picking a system asks for its library first. Nobody there has one: the session is opened as if there were no such thing, and all that follows is about the one title. Else the library's
connection stays, and the session's comes and goes with the title. What the pages say of a title is the library's word (`SystemNow`), but whether it is *seen* is the session's: `TitleStep::Running` needs a picture here
while the session is open. Only a start by this player opens it by itself, or that the picture was lost while he looked at it (`m_watched`); a title that runs when he comes waits on the page for his press. The run (`SystemNow::run`) says which title is meant; it changes under a title that is seen when the service was started anew. No list and no picture is asked for while the title has the screen.

**The titles' pictures** are asked for by the pages in each frame until they are there, so what nobody asks for any more is forgotten after a second. They are kept as they came, in `art/<mark of the system's key>/`
beside the settings, 256 MB at most over all systems; the number in the file's name is the host's (`TitleFacts::art`), and another number is another picture.

**A newer version** (`app/update/`): `AppWindow::FollowUpdates` says in each step whether the player wants it and whether now is a time for it, and gives the pages what there is to say. After an update the app ends as by Quit, and only then does `main` start the new one in its place (`StartInstead`), so that
all is written and the system was told goodbye. When it looked last, and the signed text that it found, are in `update` beside the settings.

**To be known**
- All times are `NowUs()`. `PadSoundReceiver::BestTrip` wants `Heartbeat::BestTrip` after each ping; `Heartbeat::Heard` wants each batch of opened datagrams.
- Menu: straight colours of the screen, already multiplied by alpha: blend with ONE, ONE_MINUS_SRC_ALPHA, not as sRGB.
- HDR: the window's images are PQ while the title's picture is and the screen shows it (`HdrScreen` finds that out), else SDR. The menu and the pages are always SDR: over PQ their colours are
  turned into it in the last step (`shaders/shown.glsl`), with the white that Windows has for SDR beside HDR, else 203 nits, and mixed as the screen's numbers, as the emulator does it on its own.
  What a picture is, its facts say, each for itself. `Session::Wish` tells the host when the screen has become another; what comes in PQ all the same is turned into SDR here.
  How bright and dark the window's screen goes (`ThisSystem::LightOf`, on Windows) goes to the host, which gives it to the title in place of what was adjusted for the TV. What the title was told
  last comes back (`Agreement::title_light`) and is handed to the screen as HDR metadata; when it has not asked, nothing is.
- HDR in a headset: `app/headset/hdrWay.h` says which way a runtime can offer it and what the registry has; only the title's picture goes that way, the menu and the pages stay SDR and the runtime mixes them. How bright
  a picture becomes is in `app/headset/shownLight.h` alone. Offered and then refused, or gone after the headset's software came back: the same picture without it at once, PQ that still comes is made SDR, the row and
  the report say so. **Not tried on a real HDR headset.**
- What is pressed goes to one of two: to the title while `Pages::Alone()`, and then the pages do not even get the events; else to the pages. From them to the title it takes
  50 ms, because the pads' thread hears of a press later than the window.
- PyroWave does not divide a block, and in nearly every picture a few packets of the coarse part are larger than a datagram. `HostPictures` cuts them, the facts say which
  pieces belong together (`joined`), and `Feed` puts them together: nobody else sees it.
- Which player the one here wants to be (`AppData::Play`) goes the same way, `PlayerCan::player`. `PagesData` keeps it for the run, so a connection that comes back says it again.
- What the player sets for the picture (frame rate, bitrate, HDR, brightness, tone mapping) goes to the host at once by `Session::Wish`, in a greeting that is said again; the host does it. The bitrate's
  ceiling is in `Agreement::picture_bytes` and `rate`: whoever says how good a picture is measures it against these, or a ceiling looks like a fault of the network. `UsualBytes` is what the size
  asks for. The ceiling is one for a second: a title that makes fewer pictures than were agreed on has more for each (`Settle`, by the pace that `HostPictures` has seen), and when it is suddenly quicker
  `HostPictures` gives no more than what came together since the last picture. Brightness and tone mapping count only where the host makes SDR of an HDR title
  (`AppState::makes_sdr`), and not for what this app turns into SDR itself while its window moves. For a VR title in a headset brightness is done here (`AppState::brightens_here`,
  `app/headset/shownLight.h`), and tone mapping is grey; the row then shows and changes a value of its own, `Settings::vr_brightness`, which no flat picture goes by. So it is for the pictures in HDR that still come when a headset shows none any more: they are made SDR here, with the numbers that the host and the
  window would give them (`shaders/shown.glsl`), read as such a screen reads them, by gamma 2.2 (`AppState::whitens_here`).
- The frame rate is `PlayerCan::rate`, the lower of the screen's and the player's, and is said again when the window comes to another screen. The host sends no more than that, and Kyty has it as
  `HostStatus::app.rate` for the title's own limit. In a headset the row is not there.
- Pictures of a flat game that are here before their time wait for it in `Feed` (`session/pacer.h` has the rule, and is without a clock): `TakePicture` has nothing to give until then, and `Wait` comes back at that moment.
  So nothing is held up in the window's thread, and one that waits is replaced by the next one like any other. `PlayerCan::due_times` asks the host for the times, `Session::Paces` says how they are used, and in a headset
  that is not at all. Whether the row can offer Even (`Figures::even_fits`) and whether the host says the times (`Figures::says_due`) comes with the other figures, once a second.
- Whether the network is the trouble is said in two places and reckoned in one: `Figures::quality`, once a second, for the panel. In it are what was lost and had holes, as the app sees it, and what the
  host kept back (`NetworkFigures`), which the app cannot see: a slow network loses little, because the pictures become smaller and fewer. It goes by what is seen and not by what was wanted: fewer
  bytes count from where on a picture looks coarse (`Coarseness`, measured with `full_colour coarse`), and holes when more than a piece in twenty is missing. `NetworkSign` makes of these seconds,
  and of those that `Evenness` finds uneven on the way, the sign over the title, and says in the report why (`Figures::weakness`). Pictures that were not sent because the title handed over several at once
  (`HostStatus::crowded`) are not in it: that is no fault of the network's. It is drawn by the pages, which then have triangles though `Pages::Alone()` is true. In a headset there is none yet.
- The settings are kept in the file `settings` beside the device's key (`SettingsFile`): without a folder, as with `--secret`, they are not.
- Not in the protocol yet: which way the sound goes (`SoundAt`; the setting is grey, `AppState::sound_moves`; over the system's own screen it says "Now Both", for the system goes on playing, `AppState::plays_on`), another picture size while connected (`PlayerCan` counts at the next Connect).
- Hidden (`--hidden`) the app calls into no network, but for `--asks-at ADDRESS`, the only one then that is asked which hosts there are. `--keys FOLDER` keeps a test off the user's own key and systems.
