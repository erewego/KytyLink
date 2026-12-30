# The service

With it the app shows the titles that a system has, starts one and closes it. For that something has to be there when no title runs: a small program of the emulator's, the **service**.
Without it all is as before: a title that runs has its own door, is found and pairs, and the app shows that one title. This is what the three do and why, for those who change one of them or build it into another emulator.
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

It is one packet over the socket `title`, a message as those below with the number 259, and with it exactly one descriptor. It alone may have more than 4,096 bytes, for there is a whole message in it: 6,144.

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
2. No service: `Session::Connect`, as before. `AppState::has_service` is false. Only the title that runs has answered, there is nothing else to choose, and so it is shown at once.
3. A service: Now, the list, and the page Library, always, also right after pairing. A title that runs is the first there, has the focus and says so; the app does not go to it, whoever has started it. Pressed, it offers two things: to see it, "Play", or "Continue" when this app has shown its picture before in
   the same run (`AppState::title_seen`), and "Close game", which asks once more. When `SystemNow::second` is there, "Player 2" stands beside the first, grey with "Taken" or "VR game"; for one who was player 2 in this run "Continue" goes on so, grey when somebody else is that by now, and "Player 1" stands there. With `SystemNow::watch` "Watch" is the last of these ways, grey in a VR game: picture and sound, and the pads are nobody's. Who watched is offered "Play", as player 1, and "Watch" goes on as he was. Above the buttons is what the system says he is now (`AppState::told_player`), but for a VR game.
   This question, and the others about one title (to close it, to close it for another one, a VR game on the screen or in VR), lie on a card with that title's picture and its logo, or its name.
   The start of a title is always for player 1. A device that may not start and close has only the ways to see it, and with one of them a press does it. When the title takes no apps, or has another one (`other_app`), that is said when the player wants to see it, in the words for any connection.
4. **Start**: the app says Start and shows Starting, Loading, over the title's own picture for that: pic1 with the whole of pic2 over it. Both are asked for while the title is only selected, after its icon and background, and first of all when
   it is asked about, for the host makes no copies while a title runs. A start does not wait for them: without pic1, and until what there is of the two has come, it shows pic0 and the logo. What is Later is asked for again when the title is over. As soon as `takes_app` is true for that run, `Session::Connect` with the address and key that it has. That may be before the title's first picture, and should be: many titles ask
   only once, at their start, how bright the screen is. The app goes to no other run by itself, neither here nor in 3 (but for "The system's own screen"): when somebody at the system was quicker with another title, the player reads that his was not started, and sees the other one on the page.
5. **To the pages and back**: the second connection stays, as today. Whoever leaves the picture comes to the page Library, with that title in the focus.
   **Lost while the player looks at it**: when the picture comes back it is shown again. That is no jump, for he has not left. So it is also when the system has put the app away meanwhile, and after "Try again" (`AppData::TryAgain`), if the same title still runs. After "Back", or from the pages, it is not.
6. **The title ends**: both connections say so. Session's Close is only the end of that connection; what the player reads comes from Now: `last`, when its run is one that this app has started or seen. The app is back on the page Library. Whoever has ended the title himself, with this app or in the title (Quit), reads nothing. When Now still
   says after three seconds that the title runs, it has only sent this app away: "Connection lost".
7. **The title starts itself again** (`goes_on`): the run stays the same and the step is Starting. The app shows that, and goes back to it as in 4.
8. **The library's connection is lost** while a title is seen: nothing is said over the title. The app looks for it again, and the buttons for starting and closing are grey meanwhile. The service that is back may give the same title another run: the app takes it over when the title's id is the same.
   A Close to an Enter does not mean "no service" any more once there was one: a title may have the door until it is back.
9. **Close**: CloseTitle with the run from Now. After NoAnswer the player is asked: wait (CloseTitle once more) or end it (`outside`). NoAnswer without a CloseTitle, after Starting: the same question, and to wait is to send nothing.
   An app that has seen neither (it came later) sends nothing either.
10. **Disconnect**: the player leaves the system, from the pages or from the panel (`AppData::Disconnect`). Both connections end, a title that runs goes on, and the app connects to nothing until he picks a system.

| `AppState` | From |
|---|---|
| `titles`, `titles_known` | Title; `LibraryStatus::titles` not 0. A title that runs and is not on the list is added by its name in Now |
| `has_service`, `may_start` | `LibraryStatus::service`, `SystemNow::may_start` |
| `step`, `title` | `SystemNow`. Without a service from Session, as before |
| `second` | `SystemNow::second` |
| `player` | `SessionStatus::player` while the session is there or being looked for: a pad may have joined, or been made to leave. Without it what the player here has chosen for this run (`Play`), 1 until then |
| `watch` | `SystemNow::watch` |
| `tv_only` | `SystemNow::alone` |
| `second_is_ours` | this app is player 2 and its session is there or being looked for |
| `title_seen` | the picture of the run in Now was here. Without a service always true |
| `service_away` | the library is not connected, though there was a service |
| `problem`, `problem_note`, `problem_title` | `last`: Quit is none, and Asked and Stopped are none when it was asked for with this app; Unknown and OutOfMemory are Ended, Asked by another device TitleClosed, Stopped TitleStopped, Crashed TitleCrashed, NotStarted that; with `text`. A title that was started here and is `alone` is TvOnly. `RunReply`: NotStarted or NotClosed, with `text` or a word or two for the number. Else as before |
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

**A title that runs without taking part** is on the page like any other that runs, whoever has started it (`TitlesHere::Alone`, asked once a second while an app looks at the library): Running, with `SystemNow::alone`. To see it is grey, "TV only"; to close it is offered to whoever may close titles, and to start another one in its place as well.
It hears nothing from the service, so CloseTitle ends it from outside at once, and Now says Asked all the same. Whoever has started it with his app is told "TV only", once, and is back on the page. When no app is in the library any more the service forgets it; the next one gets it with a new run.

**Another title attaches than the one that was started**: somebody at the system was quicker. The start is off (NotStarted, with its run), and the one that is there gets a run of its own. When it is there before `TitlesHere::Start` has returned, the start has no answer yet and no app knows its run:
then the answer is OtherRun, and Now says nothing of it. The player reads the same in both cases, that his was not started. One with `goes_on` is the same title still, whatever its id.

**How it ended**: what the title said last (Ending). Without that, what `HasEnded` finds within five seconds: the emulator's script knows the status of the program and whether memory ran out. Else Crashed.
**Quit is only for what the player did**, in the emulator's menu or in the title's own, for apps say nothing about it. An end that nobody can account for is Unknown.
After CloseTitle it is Asked in any case, and Stopped after `outside`.

**A start** is accepted when the device may, the title is on the list and its files are there, nothing is starting or closing, and the run that the app names in `ends` is the one that runs. That one is closed first, as by
CloseTitle, and Now says so; when it does not answer, the start is off and NoAnswer is said. One start at a time, and the next one that an app asks for no sooner than three seconds after a title has ended or a start has failed.

**The Answer** comes at once. When nothing has to be waited for it is what `TitlesHere::Start` says; else it is Accepted, and what goes wrong later is NotStarted in Now, with a few words.

**It waits until the one before is put away.** When a title has ended, its script is still busy: it shows how it ended, or a video, and has Steam come back. For so long `TitlesHere::Start` says NotYet, also in the moment
between the title's last word and the end of its program, for a start in its place comes right behind that word: the service says with it which title that was. It asks again each second, for 90 seconds at most. The step is Starting
meanwhile, and the two minutes count from when it was done. When a title runs that does not take part and that the service does not know of yet, that is no NotYet but Failed, with a word for the player.

## The system's own screen

An emulator may offer the whole screen of the system as one entry of its list (`TitleFacts::screen`), for whatever else is played there. A program of the emulator's shows it, which attaches as a title does, with entry 5 of Attach; so apps start, see and close it as any other,
also those that do not know of it. It differs in one thing: **a title that takes part shows itself better, and gets its place.**

| When | Then |
|---|---|
| A title is started at the system while the screen is seen | the service hears of it from the emulator (`TitlesHere::Begins`, asked five times a second), before the title attaches. It says EndTitle to the screen, whose controllers have to be gone at once: the title would take them for further players. Now has the title, Starting, with a run of its own. Nothing is said of an end, for the player has ended nothing |
| The screen does not go | nobody waits for it. Its place is free at once, and what it still says is not heard; after ten seconds its socket is closed |
| A title attaches that nobody has spoken of | the same, at that moment |
| The screen attaches while a title is there or on its way | it is hung up on |
| The title ends or does not get so far as to run | as with any title. The screen is not there by itself: an app that wants it back starts it |
| A device that may not start titles wants to see it | it is not handed on, whoever has started the screen: "Not allowed". There it could start anything |
| That right is taken from the device that sees it | within a quarter of a second the screen gets EndTitle. It ends as Stopped, "Not allowed" |

**The app** has it as the first tile, whatever was played last, grey with "Desktop mode" when the system does not show it now. It is closed by "Close", and nobody is asked twice or told to save: nothing is lost with it. Else:

- **A title takes its place while the player looks at it**: the app goes over to that title as soon as it takes apps, as player 1. This is the one jump to a run that nobody has asked for here; the player has started it himself, on that very screen. Whoever is at the pages stays there.
- **That title ends**: the app starts the screen again. When the player has left the title himself nothing is said; anything else is said first, and "Ok" goes back. NotYet is no answer that he reads: it is asked again each second, for 100 seconds, for Steam or what else is shown there may have to be started first.
  What else the emulator has against it is said once, as with any start.
- **Not** when the player has gone to the pages, has started something else there, or has disconnected.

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
| 5 | 1 | 1: it is the system's own screen, and goes as soon as a title comes ("The system's own screen") |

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
| 6 | 1 | as entry 11 of Now, which has it from here. While the title is not attached Now has none |
| 7 | 1 | the same for entry 12 |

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
| `list` and all others that there are | what they got before, and behind the `device` lines one `watch-only <id>` for each device that may not start and close. `new blocked` has a line `guessed` right behind it when nobody but the service has blocked new devices |
| `starts <id> allowed`, `starts <id> blocked` | the same |
| `watch` | the same at once and again at each change, a packet each, for as long as the connection stays, and here alone a line `code <six digits>` right behind `asks`. Whoever says it promises to show the code to the player; 4 at most |
| `told` | asked by whoever sees `guessed` and has a screen, before he tells the player: "New devices", "Blocked". One alone gets the same as with `list`, and tells him; for all others, and after every new start, it is an error. So the player reads it once for each time that it comes |

The title that is attached is one of these: for the code on the TV and for its own page of linked devices. **When nobody watches there is no place for a code**, and the service lets nobody ask for one (`HostPairing::Allow`).

**Two files more** are in the folder, each with mode 0600, written whole or not at all, and only by who has the lock:

| File | What | Not there | Of no use |
|---|---|---|---|
| `new-devices` | whether new devices may ask, and the wrong codes. A word in each line: `allowed`; `allowed`, `wrong <1 to 99>`: so many since the last right code; `blocked`: by the player; `blocked`, `guessed`: there were a hundred ([SECURITY.md](SECURITY.md)); the same and `told`: he has read it | allowed, no wrong codes | blocked |
| `watch-only` | the 64 digits of the key of each device that may not start and close, a line each. Unpairing leaves the line: paired again it has not got the right back | all may | nobody may |

**The block and the count go on** from one title or service to the next, and when the machine is started anew: `HostPairing::GoOnFrom` has the number from the file, and `PairingScreen::WrongCodes` says each new one before the device hears that its code was
wrong. Only the player's `new allowed` takes the block away; that or a right code sets the count to 0.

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

8 apps in the library, 2 of one device; 8 more connections that have not said yet what they want, 4 of one device; one title, and one connection on its way to it; 1,000 titles on the list; for each app 16 questions for pictures that wait and one picture on its way, 8 MiB at most.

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
| `session/titleAtService.h`, `transport/handOver.h` | the title's end. `HostSettings` has a pointer to `TitleAtService`; with that a session needs neither doors nor pairing, and gets them by `HostSession::Listen` when there is no service |
| `transport/localSocket.h` | the sockets on the machine, and `OwnLock` for the folder of the pairing |
| `app/library.h` | `TitleLibrary`, for whoever fills `AppState` |

## The parts

**The library's end**: `session/linkService.*`, `session/titleAtService.*`, `transport/handOver.*`, `transport/localSocket.*`. `tests/service-tests.cpp` does what is said above, and `made_up_service --keys FOLDER --titles N` is one to try an app with: a made-up list, pictures that it draws itself, and
`made_up_host` in another process as the title. `--each` lets the first titles each do something that a title should not: slow, crash, want of memory, stop, not answer, never attach, another one attaches, its files are away, the one before is not put away yet.

**The app's**: `session/appLibrary.*` (the connection), `session/keptArt.*` (the pictures on the disk), and `app/window/pagesData.*`, which joins library and session. `tests/library-tests.cpp` has a host that says also what no right one would, `tests/window-tests.cpp` goes through the rules above with
a made-up library, and `window_tests library MADE_UP_SERVICE` does it all with the whole app and a real service: with the keys, a pad and a pointer.

Pictures: kept as `art/<mark>/<title>-<kind>-<size>-<stamp>.png` or `.jpg` beside the settings, never under a name that the host has made up but for the id, which `IsTitleId` has seen. The mark is that of the system's lasting key (`MarkOf`), 16 digits: `SystemInfo::id` can be an address, which is
no name for a folder on Windows and another one tomorrow. Of a system that is seen by a secret nothing is kept. Unpairing deletes them.

**The emulator's**, as Kyty has it: `src/link_service/` is the service, `kyty_emulator --link-service`; `src/graphics/presentation/link/` the title's end, and the pairing for both; `tools/kytyps5-native/kytyps5-run.sh` starts a title; `tools/kytyps5-native/kytyps5-link.py` is the switch, the unit and the list; the
Decky plugin shows all that. What goes for each:

- **Starting**: `steam steam://rungameid/<steam>` when Steam is up, else the run script. Both by `systemd-run --user` **in a unit of their own**, with their words as a list and never through a shell: a program that the service starts itself has its bounds for memory and threads, and the word `steam` starts the whole of
  Steam when that is just going. While Steam is coming back, or the script still has its lock and has written that its title has ended: NotYet. The lock without that: Failed, "Another game runs". Without Steam the title is shown as the script does it when it has unloaded Steam, and Steam is left alone.
- **What the script and the service say to each other** is in small files. From the script: which title it runs, by which process and unit, and whether it runs or has ended and is put away; how each title ended; that Steam is being brought back. From the service: how the next start of a title is to be, on the screen, in a
  headset or as it is set, for this once and for three minutes, or that a title waits, said again each second, to which the end screen after a crash gives way; and that a title is ended from outside, of which nothing is shown then.
- **From outside**, also one that has not attached: the emulator below the script gets SIGTERM and three seconds later SIGKILL; without one the script's unit is ended, else the script. Nothing is ended when the script says that it runs another title.
- **CloseTitle** ends the title as its own menu's "Exit game" does. The screen says "Closing" with the device's name for two seconds before; nobody there has to agree.
- **A device that may not start and close** plays, but "Exit game" and "Restart game" in the emulator's menu do nothing for its pads, nor do they get to the page of linked devices. The code of a new device is not in the overlay that it
  gets: a second device of the same owner, let in by it, would have the right.
- **One switch**: it writes the list, makes the unit and starts it; off, it takes the switch's file away first, by which the service knows that it was switched off, then stops the unit and deletes it, the list and the copies of the pictures. The devices stay, and an empty `service.lock`. The unit is `~/.config/systemd/user/kytylink.service`, so an update of the
  system leaves it alone: `Type=simple`, `Restart=always`, `RestartSec=1`, `StartLimitIntervalSec=0` (else five quick ends are the last), `TimeoutStopSec=10`, `NoNewPrivileges=yes`, `MemoryMax=192M`, `TasksMax=32`, `WantedBy=default.target`. The plugin has it, and `kytyps5-run.sh --kytylink on` and `off`.
- **The list** is written again when titles, names or Steam entries change, and when Decky starts; without the plugin by each `--kytylink on`.
- **The plugin watches** for as long as Steam's side of it is there, for only that can show a code. The code is shown at once wherever Steam is; each linked device has a switch "Can start games".
- **Pictures**: `icon0`, `pic0`, `pic2` and `pic1` of `sce_sys` (Icon, Background, Logo, Start), each a `.png` or a `.dds`, from the overlay, the folder or the archive. `pic2` is sent whole and in its own shape, also when a figure or an opaque picture is in it, in the smaller size when it has too many bytes; there is none only when nothing can be seen in it. What of it is a logo the app decides, and cuts out itself; while the title starts it lays the whole of it over `pic1`.
- **The service is no title** for whoever looks which one runs: its process is called `KytyLink`.
