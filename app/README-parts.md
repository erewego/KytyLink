# The parts of the app and where they meet

Each part sees of the others only the headers named here.

| Part | Folder | Makes | Gets |
|---|---|---|---|
| SystemList: finding hosts, pairing, the list of those that are known | `session/systemList.h` | `SystemList`, for `AppData` of any app; the host's side of it: `HostPairing`, `Announcer` | - |
| Session: connection, datagrams, greeting | `session/` | `Session`, `PlayerFeed`, `PadsLink`: all are `AppSession` (`session/appSession.h`, target `kytylink_app_session`) | - |
| Player: decoder, picture, menu over it, sound | `app/player/` | `Screen`, `SoundOut` (`parts.h`) | `PlayerFeed` |
| Pads | `app/pads/` | `Pads` (`parts.h`) | `PadsLink` |
| Pages | `app/ui/`, `app/icon/` | `Pages`, `SdlEvents` | `AppData` |
| Window: the loop (`AppWindow`), joins all of them; `PagesData` is the pages' `AppData` until there is a service; `WindowFeed` between session and screen | `app/window/`, `app/main.cpp` | the program | `Session`, `Screen`, `SoundOut`, `Pads`, `Pages` |

| Thread | Whose | Calls |
|---|---|---|
| First of the program | window | SDL events, pages, `Session`, `Screen` (and it `TakePicture`, `TakeOverlay`, `Wait`), Begin / End / Set of all parts |
| Sound | SDL's, for `SoundOut` | `PlayerFeed::TakeSound` only |
| Pads, each 1 to 2 ms | `Pads` | all of `PadsLink`, nothing else |
| Connection, datagrams | session | nobody outside |
| Pairing, only meanwhile; finding, which sleeps between its questions | `SystemList` | nobody outside |

No thread waits for another one but in `End`. The session locks for microseconds and copies nothing of a picture; the menu is unpacked by the connection's thread.
One object in the session owns the `DatagramWay` and all that seals with its `End()` (`PadSoundSender`, `PadMicrophone`), made anew for each connection.

**Order**: SDL, window, `Session`, `Screen`, `SoundOut`, `Pads`; the end the other way round. Feed and link stay as long as the session, with or without a connection.

**Alone in a test**: `tests/made-up-parts.h` has a session without a network, its feed and its link. The other way round a test calls the feed and link of an
`AppSession`, with a `HostSession` on the loopback and the made-up title of `tests/made-up-title.h`; the program `made_up_host` is that for trying the whole app by hand, on
this machine or another. Pads: SDL's virtual ones, never a real one. Sound: SDL's dummy driver. Picture: `Screen::Begin` without a window.

**Build**: each part has its own `app/<folder>/part.cmake`, which `CMakeLists.txt` takes in at its end when it is there: its libraries, and its tests
`if (PROJECT_IS_TOP_LEVEL)`. Paths in it begin at the repository. It links `kytylink_app_parts`; for SDL and ImGui it has `include(cmake/sdl3.cmake)` and
`include(cmake/imgui.cmake)`, which several parts may do. Style, warnings, no exceptions and no RTTI as for `transport/`, which with `protocol/` needs none of the two.

**To be known**
- All times are `NowUs()`. `PadSoundReceiver::BestTrip` wants `Heartbeat::BestTrip` after each ping; `Heartbeat::Heard` wants each batch of opened datagrams.
- Menu: straight colours of the screen, already multiplied by alpha: blend with ONE, ONE_MINUS_SRC_ALPHA, not as sRGB.
- What is pressed goes to one of two: to the title while `Pages::Alone()`, and then the pages do not even get the events; else to the pages. From them to the title it takes
  50 ms, because the pads' thread hears of a press later than the window.
- PyroWave does not divide a block, and in nearly every picture a few packets of the coarse part are larger than a datagram. `HostPictures` cuts them, the facts say which
  pieces belong together (`joined`), and `Feed` puts them together: nobody else sees it.
- Not in the protocol yet: which way the sound goes (`SoundAt`; the setting is grey, `AppState::sound_moves`), another picture size while connected (`PlayerCan` counts at the next Connect), service, titles.
- Hidden (`--hidden`) the app calls into no network, but for `--asks-at ADDRESS`, the only one then that is asked which hosts there are. `--keys FOLDER` keeps a test off the user's own key and systems.
