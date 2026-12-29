# The service

With it the app shows the titles that a system has, starts one and closes it. For that something has to be there when no title runs: a small program of the emulator's, the **service**.
Without it all is as before: a title that runs has its own door, is found and pairs, and the app shows that one title. **It is not built yet**; this is what it has to do, for those who build it.
The messages are in [PROTOCOL.md](PROTOCOL.md) ("The library"), what others can do to it in [SECURITY.md](SECURITY.md) ("When the service runs").

## Who does what

| Part | Does | Does not |
|---|---|---|
| Service (`session/linkService.h`) | has the door on port 47800, is found, pairs, has the list of devices; lists titles, sends their pictures, has one started and closed, says what goes on | see a picture or a sound of a title, or hold up anything between title and app |
| Running title (`session/titleAtService.h`, `HostSession`) | says to the service that it is there and what goes on; gets each app that wants to see it from the service, and is alone with it from then on | listen, pair, read or write the key and the list of devices while the service has them |
| Emulator, in the service (`TitlesHere`) | knows the titles and their files, starts and ends programs | hear anything of the network but a title's id that it has given itself |
| App (`app/library.h`, `app/session.h`) | keeps one connection to the library from the first moment to the last, and opens a second one while it shows a title | pair, look or ask for anything again when a title starts or ends |

## Who has the door

The folder of the pairing (`key`, `devices`, `new-devices`) belongs to the one who holds its lock (`flock` on the folder). **Whoever has the lock has the door, is found, pairs and writes the files; nobody
else does any of the four.** So there is one list, one count of wrong codes and one that shows a code, and when a program dies the system takes its lock away.

| When | Who |
|---|---|
| No service | the title, from its start to its end, as before |
| Service, no title | the service |
| Service, a title starts | the service. The title finds it before it opens a door (`TitleAtService::Begin`), and opens none |
| The service starts while a title runs | the title, until it sees the service's socket (two seconds): it attaches, closes its door and lets go of the lock. The service tries for the lock and the port each second, and when it has both it says Welcome once more, with entry 2. The app that sees the title stays connected |
| The service does not get the door, because another program has the port, for instance | nobody, until it does. The title does not take it back: it would need the same port, lock and files, and the two would take them from each other. By entry 2 of Welcome it knows, and its menu says "Not running" |
| The service is gone without a word, or says that it is back in a moment | nobody for ten seconds, then the title. When the service is back, as in the row above |
| The service says that KytyLink was switched off | nobody. The title sends its app away |

**There is one service.** Before it touches either socket it takes a lock of its own, the file `service.lock` in the same folder, which is never deleted, and keeps it to its end. So a second one cannot take the first one's sockets away. What a service lacks, this lock,
that of the folder, the port or an address in the home network, it tries for each second, and says so in its log once. It does not end because of it. **The order**: its own lock, the socket `title` (`LinkService::Begin`), the folder's lock and with it the files, the port
(`LinkService::Listen`). For a title that has the door lets go of it only when it sees the socket.

## An app comes

Every connection comes to the same door and has the same handshake. Its first message says what it is for:

| First message | What the service does |
|---|---|
| Enter | keeps it: this is a connection to the library |
| Greeting, and a title takes apps now | hands the connection to the title, with this message, and forgets it |
| Greeting, and a title is starting, or attached and not ready, or another connection is just on its way to it | Close, Broken, "The game is starting": an app tries again after that, for half a minute if it saw the title before, else for some seconds |
| Greeting, and nothing runs | Close, TitleEnded, "No game runs". In the first three seconds (below): Close, Broken |
| Close with Unpaired | takes the device off the list |
| anything else, or nothing for 2 seconds | Close, Broken |

**A title without a service** says Close to an Enter because it is no Greeting: the app takes any Close to its Enter but Busy, NoRoom and Unpaired for "there is no service here", and connects with a Greeting. So nothing has to be announced.

**For three seconds after its socket is there** a service does not know whether a title runs: one that was there before looks for it every two seconds. Until one attaches or the time is over nobody hears that nothing runs, for an app would take that for the title's end. So an Enter is
answered that much later, too; the app waits five seconds for it.

## Handed on

The title gets the connection itself, not what is said on it: the socket, and what `ControlWay` knows of it (`transport/handOver.h`). From then on `HostSession` has it as if it had come through its own door, and the
service has no keys of it any more. The keys for datagrams are drawn in the title, as always. The service does it after the app's first message and before anything was answered, but for a Ping.

It is one packet over the socket `title`, a message as those below with the number 259, and with it exactly one descriptor.

| Entry | Size | What |
|---|---|---|
| 1* | 2 | the layout of all this: 1. The title has said the newest that it reads. Another layout is another number, not more entries |
| 2* | bytes | the app's first message, whole |
| 3* | 23 | where it comes from: family (1: 4 or 6), port (2), scope (4), address (16) |
| 4* | 64 | the handshake's hash |
| 5* | 1 | the cipher for datagrams |
| 6* | 40 | what opens the app's records: key (32), count (8) |
| 7* | 40 | what seals the host's: the same |
| 8* | 8 | the number of the last keys for datagrams that were offered on it |
| 9 | 32 | the device's lasting key; not there: it came in by a secret |
| 10 | bytes | of a record that has begun to come, 1,024 at most |
| 11 | text | the device's name, from the list |
| 12* | 4 | its number: the service counts what it hands on, from 1 |

**A key has one sender.** Before the packet goes, the service takes the keys out of its `ControlWay` and wipes them after it, whether it went or not. If it did not, or the title reads another layout,
the connection is cut: the app sees no end but a cut, and tries again. The title wipes the packet when it has read it.

**One at a time, and not to one that hangs.** The title says Taken as soon as `HostSession` has the connection. Until then the service keeps a second descriptor of it, with which it can do nothing but end it, and hands on no other. When no Taken has come after a second, it ends the
connection (`shutdown`: closing its own descriptor would not do, for the one in the packet holds it open), and until the title says something again it counts as one that takes no apps. So nothing piles up, and the app tries again at once and does not wait for an answer.

## In the app

1. The player picks a system: `TitleLibrary::Connect`. Not there, not paired, busy: as before, by the same words.
2. No service: `Session::Connect`, as before. `AppState::has_service` is false.
3. A service: Now, the list, and the page Library. Runs a title that the app can see (`takes_app`, not `other_app`), the app goes to it at once, as it does today. That is so only here, when the player has just picked the system.
4. **Start**: the app says Start and shows Starting, Loading. As soon as `takes_app` is true for that run, `Session::Connect` with the address and key that it has. That may be before the title's first picture, and should be: many titles ask
   only once, at their start, how bright the screen is. The app goes to no other run by itself: when somebody at the system was quicker with another title, the player reads that his was not started, and sees the other one on the page.
5. **To the pages and back**: the second connection stays, as today.
6. **The title ends**: both connections say so. Session's Close is only the end of that connection; what the player reads comes from Now: `last`, when its run is one that this app has started or seen. The app is back on the page Library.
7. **The title starts itself again** (`goes_on`): the run stays the same and the step is Starting. The app shows that, and goes back to it as in 4.
8. **The library's connection is lost** while a title is seen: nothing is said over the title. The app looks for it again, and the buttons for closing are grey meanwhile.
9. **Close**: CloseTitle with the run from Now. After NoAnswer the player is asked: wait (CloseTitle once more) or end it (`outside`). NoAnswer without a CloseTitle, after Starting: the same question, and to wait is to send nothing.

| `AppState` | From |
|---|---|
| `titles`, `titles_known` | Title; `LibraryStatus::titles` not 0. A title that runs and is not on the list is added by its name in Now |
| `has_service`, `may_start` | `LibraryStatus::service`, `SystemNow::may_start` |
| `step`, `title` | `SystemNow`. Without a service from Session, as before |
| `problem`, `problem_note` | `last` and `RunReply` (Ended, NotStarted), else as before |
| `Start(title, in_vr, running)`, `CloseTitle(running)`, `EndTitle(running)` | `ends` and `run`: that of Now at the moment when the player was asked, if its title is `running`; else nothing is sent. `WaitLonger`: CloseTitle again |

## What goes on

| Step | From | Until |
|---|---|---|
| Starting | the start was accepted; or the title has said that it goes on (Ending, `goes_on`) | it attaches. As soon as `TitlesHere::HasEnded` says so: Nothing, NotStarted. After two minutes: NoAnswer |
| Loading | a title attaches, whoever started it | its first picture |
| Running | TitleNow | |
| Closing | CloseTitle, which the title gets as EndTitle, as soon as it is there; or it says so itself, because the player ends it there | its connection to the service ends, or `HasEnded` says so |
| NoAnswer | ten seconds of Closing after CloseTitle; two minutes of Starting | it ends, attaches after all, or is asked again |
| Nothing | the title has ended | a start |

**A title that was started and never attaches**, because it hangs before that or does not take part, keeps its run until `HasEnded` says that it has ended. It is closed as any other: CloseTitle, and with NoAnswer from outside. So nobody has to go to the system for it. When nothing of it is there after the two minutes,
or after it was ended from outside, it has ended: `HasEnded` may not leave that open, or the run would stay for ever.

**Another title attaches than the one that was started**: somebody at the system was quicker. The start is off (NotStarted, with its run), and the one that is there gets a run of its own. One with `goes_on` is the same title still, whatever its id.

**How it ended**: what the title said last (Ending). Without that, what `HasEnded` finds within five seconds: the emulator's script knows the status of the program and whether memory ran out. Else Crashed.
After CloseTitle it is Asked in any case, and Stopped after `outside`.

**A start** is accepted when the device may, the title is on the list and its files are there, nothing is starting or closing, and the run that the app names in `ends` is the one that runs. That one is closed first, as by
CloseTitle, and Now says so; when it does not answer, the start is off and NoAnswer is said. One start at a time, and the next one that an app asks for no sooner than three seconds after a title has ended or a start has failed.

**The Answer** comes at once. When nothing has to be waited for it is what `TitlesHere::Start` says; else it is Accepted, and what goes wrong later is NotStarted in Now, with a few words.

**It waits until the one before is put away.** When a title has ended, its script is still busy: it shows how it ended, or a video, and has Steam come back. For so long `TitlesHere::Start` says NotYet, and the service asks it again each second, for 90 seconds at most. The step is Starting
meanwhile, and the two minutes count from when it was done. When a title runs that does not take part, that is no NotYet but Failed, with a word for the player.

## On the machine

Two sockets lie in the folder of the pairing, which only the user can open (0700). Both ends look who the other one is (`SO_PEERCRED`): the same user, or for `control` also root, which the Decky plugin runs as.

**`title`**: SOCK_SEQPACKET. The service listens, a title connects and stays. Each packet is a message as in PROTOCOL.md, with 8 bytes in front and entries, and numbers from 256 on. The rules for what is not known are the same,
because the two are often not of the same build: a title that was started before an update runs on.

| Number | Message | Who |
|---|---|---|
| 256 | Attach | title, first. Without it for two seconds, the service hangs up |
| 257 | Welcome | service, the answer. It hangs up instead when another title is attached. Once more when entry 2 changes |
| 258 | TitleNow | title, after Welcome and at each change |
| 259 | Handed | service, see above |
| 260 | EndTitle | service |
| 261 | Drop | service: the device is not paired any more. Its connection ends with Unpaired |
| 262 | Left | title: the device has said Unpaired. The service takes it off the list |
| 263 | Ending | title, last |
| 264 | Leaving | service, last |
| 265 | Taken | title: it has the connection from Handed |

### Attach

| Id | Size | What |
|---|---|---|
| 1* | 2 | the newest layout of Handed that it reads |
| 2* | text | the title's id |
| 3 | text | its name |
| 4 | 1 | 1: it was there a moment ago and goes on |

### Welcome

| Id | Size | What |
|---|---|---|
| 1* | 4 | the run |
| 2 | 1 | 1: the service has the door. Else no app can come ("Who has the door") |

### TitleNow

| Id | Size | What |
|---|---|---|
| 1* | 1 | the step: 2, 3 or 4 |
| 2 | 1 | 1: it takes apps now |
| 3 | 1 | 1: it is played in a headset |
| 4 | 1 | 1: an app sees it |
| 5 | 32 | the lasting key of that app's device |

### EndTitle

| Id | Size | What |
|---|---|---|
| 1 | text | the name of the device that has asked for it, for the screen |

### Drop

| Id | Size | What |
|---|---|---|
| 1* | 32 | the device's lasting key |

### Left

| Id | Size | What |
|---|---|---|
| 1* | 32 | the device's lasting key |

### Ending

| Id | Size | What |
|---|---|---|
| 1 | 1 | why, as `last` in Now |
| 2 | 1 | 1: it goes on in a moment |
| 3 | text | a few words more |

### Leaving

| Id | Size | What |
|---|---|---|
| 1 | 1 | 1: KytyLink was switched off |

### Taken

| Id | Size | What |
|---|---|---|
| 1* | 4 | the number in Handed |

**`control`**: the questions in text that the emulator has for its Decky plugin already, answered by the one who has the lock. New in it:

| Question | Answer |
|---|---|
| `list` and all others that there are | what they get now, and a line `watch-only <id>` for each device that may not start and close |
| `starts <id> allowed`, `starts <id> blocked` | the same |
| `watch` | the same at once and again at each change, for as long as the connection stays, and here alone a line `code <six digits>` behind `asks`. Whoever says it promises to show the code to the player; 4 at most |

The title that is attached is one of these: for the code on the TV and for its own page of linked devices. **When nobody watches there is no place for a code**, and the service lets nobody ask for one (`HostPairing::Allow`).

**The list of titles** is a file, `titles.json` in the same folder, written whole by the Decky plugin (or the run script) and read by the service, which looks once a second while an app is there. The service keeps nothing else of it, and it is there without Steam and
Decky. A megabyte and 1,000 titles at most; a title with something wrong in it is left out, a file that cannot be read changes nothing.

```
{"version": 1, "titles": [{"id": "MADE00001", "name": "Made-up", "path": "/games/made-up", "steam": "12345678901234567890", "options": ["--keep-steam"], "vr": false, "last_played": 1790000000}]}
```

`steam`: the number of its Steam entry (64 bits, as text), or not there. `options`: of the run script's, one word each. What is not known is skipped.

## When something ends that should not

| What | Then |
|---|---|
| The title dies | the app loses the picture at once, by the socket. The service sees its connection end, finds out why, and says it over the library |
| The service dies | the title and the app that sees it go on. The system starts the service again after a second; the title attaches again and keeps the run's app, the app's library comes back within some seconds. The new service counts runs from where the time says (seconds since 1970), so no old run is taken for a new one |
| The service dies while a title starts | the new one knows nothing of the start; the title attaches when it is there, and is Loading. If it never does, a start is answered as with a title that does not take part |
| The title hangs | an app that comes is cut after a second ("Handed on"). CloseTitle ends in NoAnswer, and then it is ended from outside |
| Both | all is as at a start |
| The app dies or the network goes | both connections end after four seconds. The title goes on. The same app takes its own places again (Instance) |
| KytyLink is switched off while a title runs | Leaving with 1; Close with Left, "Switched off", to every library. The title goes on for the player at the TV |
| The service's program is updated | it sees that its own file is another one, and ends (Leaving with 0) as soon as nothing starts or closes. The system starts the new one |

| Of different builds | Then |
|---|---|
| The emulator was updated while a title runs: the service is newer than the title | entries that are not known are skipped. A layout of Handed that the title cannot read: the app is told Close, Other, "Start the game again" |

## Bounds

8 apps in the library, 2 of one device; one title, and one connection on its way to it; 1,000 titles on the list; for each app 16 questions for pictures that wait and one picture on its way, 8 MiB at most.

**Pictures on their way take no memory**: each is sent from the small copy on the disk, a piece at a time, and one that is open can be deleted meanwhile. The copies have 256 MiB, and those that were not asked for longest go first. When one cannot be written the answer is ArtLater. The app keeps
256 MiB as well.

**Made small** is one at a time, and none while a title runs. The title's own picture may have 32 MiB and 3840x2160 pixels of 8 bits for each colour; the size is looked at before it is unpacked, and a larger one counts as none. Unpacked as a whole it takes some 100 MB for a moment (the file, and
twice 33 MB), and these go back to the system at once.

While it waits the service is to take less than 20 MB and nothing of the graphics card. When memory runs out there is nothing to be gained by ending it, so it does not ask to be the first; when it goes all the same, the system starts it again.

## What else was looked at

- **The service passes on all messages between app and title**, and only datagrams go directly. One connection for the app, and `ControlWay::OfferKeys` is there for it. But then each pad that comes and the whole menu go through a second program, the title loses its app
  when the service dies, and `HostSession` would need a second kind of connection. Handing on the socket gives it the one that it has.
- **The title has a port of its own**, and the service tells the app which. But then the title has to let in devices too: two doors, two counts of wrong codes and two to write one list.
- **The service gives the port to the title and takes it back.** Then nobody is there to say what goes on, just when it matters.

## Interfaces

| Header | For |
|---|---|
| `protocol/library.h`, `protocol/local.h` | the messages, built and tested |
| `session/linkService.h` | `LinkService`, and `TitlesHere`, which an emulator supplies: list, pictures, start, close |
| `session/titleAtService.h`, `transport/handOver.h` | the title's end. `HostSettings` gets a pointer to `TitleAtService`, in place of doors and pairing |
| `app/library.h` | `TitleLibrary`, for whoever fills `AppState` |

## What is to be built

In parts that touch different files. All four can begin at once; (c) needs (a) as soon as what attaches is to be compiled. They come together in this order: a, b, c, d. This chapter goes when they are there.

### a. The service's end in the library

Files: `session/linkService.*`, `session/titleAtService.*`, `transport/handOver.*`, `session/service.cmake`; small changes in `session/hostSession.*` (apps from `TitleAtService` in place of the doors; the device may stay unless it was dropped), `transport/controlWay.*` and
`transport/noise.h` (friends of `HandOver`), `transport/tcpSocket.*` (take a descriptor, give a second one, end the connection for all who hold it); `tests/service-tests.cpp`, `tests/made-up-service.cpp`.

`made_up_service --keys FOLDER --titles N` is a service with a made-up list, pictures that it draws itself and a "title" that is `made_up_host` as another process; options make it slow, crash, stop (`SIGSTOP`), not answer, not attach or attach as another one. (b) tries the app with it.

Done when tests on the loopback show: Enter and Greeting, each against a service with and without a title and against a `HostSession` alone; the picture goes on when the service is killed, and all is right when it is back; a title that is killed is
Crashed over the library; switched on and off while a title runs; each layout but 1 refused; no keys in the service's memory after handing on; two apps, one of which may not start; rubbish on `title` and in every message; the bounds, with 8 apps that each take a picture of 8 MiB slowly, and the service's memory as before; the port taken by another program: the title is told so, and is seen without a new start as soon as the port is free; a second service, which changes nothing for the first; an app that comes in the
first second of a new service while a title runs, and is not told that none does; a title that never attaches, closed from outside; another one attaching than was started; a start that has to wait for the one before; a title that is stopped, to which ten apps come one after the other: no descriptor stays; 50 times start and end with memory as before. No thread sanitizer finds anything.

### b. The app

Files: `session/appLibrary.*`, `session/appLibrary.cmake`; `app/window/pagesData.*`, `app/window/appWindow.cpp`; `app/ui/` (`data.h`, `layout.cpp`, `pages.cpp`, `texts.*`) where a word or a state is missing: files that are away, buttons that are grey while the library is lost;
`README.md` (what it does, and what was tried), `app/README-parts.md`; `tests/library-tests.cpp`, `tests/window-tests.cpp`, `tests/made-up-parts.h`, `tests/ui-tests.cpp`.

Pictures: PNG by SDL, unpacked in a thread; kept as `art/<mark>/<title>-<kind>-<size>-<stamp>.png` beside the settings, never under a name that the host has made up but for the id, which `IsTitleId` has seen. The mark is that of the system's lasting key (`MarkOf`), 16 digits: `SystemInfo::id` can be an address, which is
no name for a folder on Windows and another one tomorrow. Of a system that is seen by a secret nothing is kept. Unpairing deletes them.

Done when, with `made_up_service` (before that with a made-up `TitleLibrary`): the page has 300 titles with pictures and none comes twice over the network after a new start of the app; start, see, leave, come back and close, with a pad alone, the keys alone and a pointer alone; each way a title can end has its words; against a title without a service the page shows that one alone, and Start and Close are not offered; a start with which somebody at the system was quicker; a system whose address was typed: its pictures are there again after a new start of the app and at another address.

### c. Kyty

Files: `src/main.cpp` (`--link-service`, before anything of the graphics card or the title is there); a new folder `src/link_service/` (`TitlesHere`: `titles.json`, pictures from `sce_sys` of folder, archive and overlay, start, how it ended, end from outside; the doors' addresses, announcer, log);
`src/graphics/presentation/link/` (`host.cpp`, `pairing.*`, `control.*`: attach, let go of the door and take it again, EndTitle as the menu's own exit, `watch`, who may start); `tools/kytyps5-native/kytyps5-run.sh`; `docs/KYTYLINK.md`; tests beside those of `link/`.

Starting: `steam steam://rungameid/<steam>` when Steam is up, else the run script. **Both by `systemd-run --user` in a unit of their own**, with their words as a list and never through a shell: a program that the service starts itself has its bounds for memory and threads, and the word `steam` starts
the whole of Steam when that is just going. While Steam is coming back, or the script still has its lock and has written that its title has ended: NotYet. The lock without that: Failed, "Another game runs". Without Steam the unit is `kytyps5-<title>` with the same settings for memory as the
script gives it, `KYTYPS5_DETACHED=1` and `KYTYPS5_SERIES_STEAM_DOWN=1`: the title is shown as without Steam, and Steam is left alone. On the screen or in a headset for one start: a file `next-start` in the user's runtime folder with id, word and time, which the
run script takes away and heeds for three minutes. How it ended: the run script leaves the status and its reason in a file for each title. The end screen after a crash (60 seconds) must give way to a new start: it looks for `next-start`.

From outside, also one that has not attached: the script's unit when it has one, else the processes of the one that holds its lock. The script writes beside the lock which title it runs, and nothing is ended when that is another one.

New devices: after 20 wrong codes since the player last allowed them the switch goes to Blocked by itself, with a notice (`pairing.*`; [SECURITY.md](SECURITY.md)).

Done when tests show, with a program in place of the emulator and one in place of Steam: exactly the right words are started, also for a path with spaces and quotes; an id that is not on the list starts nothing; a title that hangs is ended and nobody else, also before it has attached; a start during the end screen and while Steam comes back; nothing that was started is in the service's own unit; pictures of 3840x2160, of more, of 16 bits, cut off and none; the 20th wrong code; the service takes no graphics card and less than 20 MB. With `KYTY_KYTYLINK=OFF` the option says so and
ends. Then, once, on the real machine: start and close three titles from another device, with Steam up and unloaded, and a run with and without the service for frames and memory.

### d. Decky plugin and the unit

Files: `tools/kytyps5-native/kytyps5-link.py` (writes `titles.json`; makes, starts and removes the unit; also for the run script's `--kytylink on|off`, without Decky), `decky-plugin/main.py`, `decky-plugin/src/link.tsx`, their tests.

The unit is `~/.config/systemd/user/kytylink.service`, so an update of the system leaves it alone: `Type=simple`, `Restart=always`, `RestartSec=1`, `StartLimitIntervalSec=0` (else five quick ends are the last), `NoNewPrivileges=yes`, `MemoryMax=192M`, `TasksMax=32`, `WantedBy=default.target`. The switch **KytyLink** writes the list, makes the unit and starts it;
off, it removes the switch's file first, by which the service knows that it was switched off, then stops and deletes unit and list. The devices stay. The list is written again when titles, names or Steam entries change, and when Decky starts. The code: a connection with `watch` for as long as the plugin runs, shown at once wherever Steam is; each linked device has a row
"Can start games".

Done when tests show, with a made-up `systemctl` and a made-up `control`: on, off, on again and an update leave exactly the files that belong there; nothing is left when it is off but the pairing and the empty `service.lock`; a list with 1,000 titles.
