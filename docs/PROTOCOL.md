# How the two ends talk

For whoever wants to write another end. The **host** has the title and sends pictures, sound and its menu; the **app** shows them and sends pads. All numbers
here have their lowest byte first; floats are IEEE's with 32 bits; text is UTF-8 without a zero at its end. `document_tests` compares the tables below with what
the code writes and reads, so they are what is spoken. The reasons for it all stand in the headers of `protocol/`.

## Two ways between them

1. **One TCP connection**, from the app to the host's port (47800 if nothing else is said). It keeps order and carries messages: greetings, pads that come and
   go, the menu.
2. **UDP datagrams**, both ways, between two ports that the ends tell each other over the first. They carry what is of no use when it is late.

The list of titles, and starting and closing them, have a TCP connection of their own, without datagrams: [The library](#the-library).

Both are always encrypted. How a connection begins, who may, and how its messages are sealed is in [SECURITY.md](SECURITY.md); two things of it are needed here.
Behind the handshake each record of the connection says what it is: 0 a message as below, 1 the end, 2 keys for datagrams (their number, 64 bits, and 32 random
bytes), 3 "I am here". And an end that is **cut off** (TCP reset) at the door had to make room for others and may try again, while one whose connection is
**ended** there was refused.

| Order | Who | What |
|---|---|---|
| 1 | both | the handshake |
| 2 | app | Greeting: what it can do |
| 3 | host | keys for datagrams, Greeting, Agreement, MediaWay; or Close, when nothing comes of it or another app is there |
| 4 | app | MediaWay. Then both send datagrams at once, so that firewalls take the other end's for an answer |
| 5 | both | all else, in any order, until one says Close |

The app gives the host 5 seconds for steps 2 to 3, the host the app 2 for its greeting and 3 for its MediaWay. Each end sends a Ping twice a second. One that
hears nothing for 4 seconds, neither messages nor datagrams, takes the other for gone; so does an app that gets no datagram for 5. An app that lost its
connection so comes back with the same Instance, and takes over its old one.

## Finding a host

With multicast DNS (RFC 6762) and DNS service discovery (RFC 6763). The service is `_kytylink._tcp.local`; the group 224.0.0.251 and ff02::fb, port 5353.

| Record | Of | Says |
|---|---|---|
| PTR | `_kytylink._tcp.local` | `kytylink-<mark>._kytylink._tcp.local` |
| SRV | that | the TCP port, and `kytylink-<mark>.local` |
| TXT | the same | `v=1` the version of the first message, `id=<mark>`, `name=` what the host calls itself, 63 bytes at most |
| A, AAAA | `kytylink-<mark>.local` | its addresses in the network of who asks |

**The mark** is of the host's lasting key: the first 8 bytes, as 16 hexadecimal digits, of BLAKE2b with 16 bytes over `KytyLink host` and the key. It stays when name and address
change.

The app asks for the PTR record from a port of its own. To such a question the host answers with all four, straight back, from port 5353 (RFC 6762, 6.7). The host is where the
answer came from, whatever the A records say. Answers count only from a machine in the same network, with the number of the question; and nothing in them counts as proved.

## The library

Which titles the host has, their pictures, starting and closing them, and what goes on. It goes over another connection to the same port, with the same handshake, which begins with an Enter where the other one has its
Greeting. It stays while titles come and go; to see one the app opens the other one beside it. A host has this only when something is there that is always there ([SERVICE.md](SERVICE.md)).

| Order | Who | What |
|---|---|---|
| 1 | both | the handshake |
| 2 | app | Enter |
| 3 | host | Now, Library, and a Title for each. Or Close |
| 4 | both | all else, in any order, until one says Close |

**A host without it** says Close, because an Enter is no Greeting. Any Close to the Enter but one with Busy, NoRoom or Unpaired means so, and the app connects with a Greeting. To a Greeting while no title runs a host with it says Close, TitleEnded.

The app gives the host 5 seconds for step 3, the host the app 2 for step 2. Pings and what follows from silence are as on the other connection. Messages of the one kind of connection mean nothing on the other: they are skipped.

**The list** comes whole each time that a title is new or gone: Library says its number and how many Titles with that number follow. The app shows it when all are there, and until then the one before. A Title with the number of a list that is whole
changes that one title. 1,000 titles at most.

**What goes on** is in Now, whole at each change. Each start has a number, the **run**, which stays while the title runs, also when it starts itself again. Whoever wants to close a title, or to start another one in its place, names the run that its player has
seen; if another one runs by now nothing is done. The app may open the connection that shows the title as soon as entry 5 is 1.

**Start and CloseTitle** get an Answer each, soon: whether it is done at all. What comes of it is in Now. Only a title of the list can be started, by its id; the app cannot name a file or an option.
A title that is to close is asked, as if its player had done it at the host. If it has not ended after ten seconds the step is NoAnswer: then CloseTitle once more asks it once more, and with entry 3 it is ended from outside.
NoAnswer is also a title that was started and is not there after two minutes. It has a run from the start on, and can be closed in the same way.
When another title comes than the one that was started, that one's run is NotStarted in entry 8 of Now, and the other one has another run. If it comes before the Start has its Answer, that is OtherRun, and Now has no such run.

**Pictures** come only when they are asked for: icon, background, the layer with the logo that lies over it, and the one that is shown under that layer while the title starts, the title's own, made smaller but never larger. The app keeps them, and sees by the numbers in Title when one is another. Each ArtAsk gets an Art, in the order of the questions; then its bytes in
ArtPieces, in order and with no other Art between them. 8,388,608 bytes at most. When more than 16 questions wait, the rest is answered with ArtLater.

## Pairing

On the port of all connections, on one of its own. The app speaks first. Before the handshake each message is one of these, without a size, for each kind has only one; the
first byte is the kind, but for Ask, which begins as every first message does ([SECURITY.md](SECURITY.md)).

| Message | Who | First byte | Then |
|---|---|---|---|
| Ask | app | 1, the version | the way (1), which is 3; 16 random bytes; the app's name (64) |
| Shown | host | 1 | 16 random bytes; for how many seconds the code is good (2); the host's name (64) |
| NotNow | host | 2 | why (1): 1 another device's code is on the screen, 2 asked too soon after the last time, 3 this device has typed too many wrong codes; for how many seconds (2) |
| Over | host | 3 | why (1): 1 nobody typed it in time, 2 the player there does not want it, 3 no new devices |
| Share | both | 4 | the share of CPace (32) |
| Proof | both | 5 | that this end had the right code (64) |
| Wrong | host | 6 | for how many seconds there is no other code for this device (2); 0: ask again |

Names are UTF-8 with zeros behind them, one at least.

| Order | Who | What |
|---|---|---|
| 1 | app | Ask |
| 2 | host | Shown, and the code is on its screen. Or NotNow, and the end |
| 3 | host | Over, if the code goes before the app's Share |
| 4 | app | Share, when the player has typed the code |
| 5 | host | Share |
| 6 | app | Proof |
| 7 | host | Proof. Or Wrong, and the end |
| 8 | both | the handshake by a secret, whole, with the secret that came of it |
| 9 | app | Card, a message as below |
| 10 | host | stores the app, then Card. Then both say that this is all |

An app that does not want the code any more ends the connection.

**After NotNow** the app asks again on a new connection when the seconds are over; with 1 after ten at the latest, for the other code may go before its time.

**Unpairing**: who takes the other one off its list says Close with the reason Unpaired, as the last word of a connection by lasting keys; the other one then does the same. An app that
is not connected may come only for that: Close instead of a Greeting or an Enter. A host hangs up on a device that is not on its list, like on a stranger.

**CPace** is that of draft-irtf-cfrg-cpace-21, suite CPACE-RISTR255-SHA512, the app being the one who speaks first. PRS: the six digits as ASCII. sid: the random bytes of Ask, then
those of Shown. CI: `lv_cat("KytyLink pairing", Ask, Shown)`, both whole as they were sent. ADa is `app` and ADb is `host`; they are not sent. **A Proof** is that of the draft's 10.4 with
HMAC-SHA-512: `mac_key` = SHA-512 of `CPaceMac`, sid, ISK; over `lv_cat(share, AD)` of the end that says it. **The secret** is HKDF-SHA-512 with sid as salt, ISK as key and
`KytyLink pairing: NNpsk0` as info, 32 bytes.

## Versions, and what is not known

There is no version that has to match, but for the one byte in the handshake. **What an end does not know it skips**: a message of another kind by its size, an
entry with another id by its size, a datagram of another channel or kind. What is not there means "no", "cannot", or "as before". An id keeps its meaning and
its size for ever; what changes gets a new one.

But what is known has to be right: with a wrong size, a number that cannot be, or without an entry that has to be there (a star in the tables), the message is
**refused**: it counts as if it had not come. For most that is all. An end that cannot go on without it says Close: the host for a first message that is neither
Greeting nor Enter (5), a Greeting with which there is no picture (4), and when no right MediaWay came in time (5); the app for the first Agreement (4), its MediaWay, the
menu and a picture's facts (5). What does not even begin as a message, or is too large, ends the connection.

The host sends no codec, colour or sound that the app's Greeting did not name. The menu and what pads are to do come unasked; who has no use for them skips them.

## Messages

Each has 8 bytes in front: `KYLK`, its number (16 bits), how many bytes follow (16 bits). At most 4,096 in all.

| Number | Message | Who |
|---|---|---|
| 1 | Greeting | both, first; app: again when its screen has become another, or its player wants something else |
| 2 | Agreement | host; again when the title's size, colour or speed changes, or the app has greeted again |
| 3 | Pad | app: one is there, or something about it changed |
| 4 | PadGone | app |
| 5 | Recentre | app: where the head is now is straight ahead. Host, to an app that has said Recentres: the player asks for that in the title. The app moves the seat to where the head is and says Recentre itself, or does nothing while it does not know where the head is. No entries |
| 6 | Close | both, last |
| 7 | Ping | both |
| 8 | Pong | both, the answer |
| 9 | MediaWay | both |
| 10 | Microphone | host |
| 11 | Overlay | host |
| 12 | OverlayPiece | host |
| 13 | Figures | app: about once a second |
| 14 | Network | host: about once a second while the title draws |
| 15 | Place | host: which player the app is now; when the app has come, and each time that it has become another |
| 16 | Covered | app: something of its system lies over the title, or no longer; at each change, and soon after it has come when it is so already |
| 17 | TvPicture | host, to an app that has said TvPicture: what the TV shows while a title is seen in the headset; when the app has come, each time that it has become another, and as the answer to each choice of the app's player |
| 32 | Card | both, only in pairing |
| 48 | Enter | app, first, in place of a Greeting: the connection is one to the library, and so are all below |
| 49 | Library | host: a list begins |
| 50 | Title | host: one title of it, or of the last one that has changed |
| 51 | Now | host: what goes on, at each change |
| 52 | Start | app |
| 53 | CloseTitle | app |
| 54 | Answer | host, to these two |
| 55 | ArtAsk | app |
| 56 | Art | host, the answer |
| 57 | ArtPiece | host |

Up to 47 is kept for pairing, up to 79 for the library; from 256 on they are for the inside of a machine and never come over the network. What follows is a list of **entries**: id (16 bits), size of the value (16 bits), value. If an id is there twice, the first
counts. In the tables below a star means that it has to be there, and "each" so many bytes for each of several.

### Greeting

A number has 1 to 8 bytes, a list 2 for each of its values, the best first. Filled up with entry 0 to 512 bytes with the 8 in front, or twice or three times that,
so that its size says nothing; any other size is understood too. The stars are for the app's. The host's has only 1, 9, 10, 21 and 24, and nothing in it has to be there.

Of an app's later greeting **only Colours, PictureRate, Ceiling, SdrWhite, Tone, Light, Player, Fine, Choice, SoundChannels, DueTimes, TvPicture, Room and, in Codecs, PyroWave1Full count**, and it has to name Sdr709: so the app says that its window has come to another
screen or its sound to another output, or what the player has just set. It is whole all the same. A host that does not know this skips it, and an older one keeps to the first PictureRate. Pictures that were on their way
then are still as before, and the app takes them.

| Id | Name | What |
|---|---|---|
| 0 | Padding | zeros |
| 1 | Name | text: of the device |
| 2* | Codecs | list. PyroWave1 has to be in it. PyroWave1Full as well: the app can unpack that, and its player wants it. The host takes it for flat pictures when it can make them, the Ceiling leaves them a quarter more bytes than 4:2:0 takes, and the network carries them, and else PyroWave1. It may go from one to the other at any time: the Agreement and each picture's facts say which |
| 3* | Colours | list |
| 4 | PictureWidth | the most that the app can use; 0: whatever the title has |
| 5 | PictureHeight | |
| 6 | PictureRate | the most pictures in 1000 seconds that the app wants: the refreshes of its screen, or fewer when its player says so. The host takes 1,000 to 1,000,000, and may keep the title itself to it. 0 or not there: it does not say, and gets 60,000 at most; in a later greeting: as before |
| 7* | PicturePieces | not 0: of the largest picture that there is room for |
| 8 | PictureBytes | wanted for one picture at most; 0: no wish |
| 9 | SoundFormats | list. From the host: of microphones |
| 10 | Pads | so many at once |
| 11 | Head | not 0: it is a headset and says where the head is |
| 12 | Eyes | not 0: and where they look |
| 13 | TwoEyes | not 0: it can show a picture for each eye |
| 14 | Instance | 16 random bytes, new each time the app starts |
| 15 | EyesWidth | as PictureWidth, for both eyes side by side; not there: PictureWidth counts |
| 16 | EyesHeight | |
| 17 | Ceiling | the most that the pictures may take of the network, in kbit/s with all that is sent around them; 0: as much as they need. The host takes 5,000 to 10,000,000. What was lost and is sent again comes on top |
| 18 | SdrWhite | for SDR that is made of an HDR picture: so many nits of it become the screen's white, 100 to 300; not there: 203 |
| 19 | Tone | the same: a ToneMapping |
| 20 | Light | of a screen that shows HDR, 12 bytes: its brightest in a small place, in all of it at once, and its darkest, in ten-thousandths of a nit. Only right with 100 to 10,000 nits, the second no more than the first, and at most 1 nit; else it is as if it were not there |
| 21 | Player | which player its own wants to be: 2, or 0 for none, he only watches; 1 with any other number, with one that the host has not offered, and when it is not there. From the host: the last one that can be asked for; not there: it gives the places by itself, and the app asks for none |
| 22 | Fine | not 0: the app unpacks SDR pictures with more than 8 bits a colour into planes that keep them, and shows them so. Not there: the host codes them from 8, and does not write entry 12 of the facts |
| 23 | Choice | from the app: another number, up to 4 bytes, each time that its player has chosen Player. So one that is chosen again counts as well: he may have become another since. The same number is the same choice, also after a lost connection. Not there: only another Player is a new choice |
| 24 | Watch | from the host, not 0: it knows 0 in Player. One without it may take that for 1, so an app says 0 to no such host |
| 25 | SoundChannels | from the app: its sound device has so many loudspeakers, 6 or 8, and the title's sound may come for them (Sound, kind 2). More than 8 is 8, 7 is 6, fewer than 6 are 2. Not there, in a later greeting too: 2 |
| 26 | DueTimes | not 0: the app can use the time at which a picture is due. Not there: the host does not write entry 13 of the facts |
| 27 | Recentres | not 0: the app has a headset and moves the seat when the host says Recentre. Not there: the host does not say it |
| 28 | Apart | not 0: the app has a headset and can hang the emulator's performance figures at a hand, a sleeve or an edge of the view (Overlay, entry 6). Not there: the host does not write that entry |
| 29 | TvPicture | from the app, only with Head: its player can choose what the TV shows while he sees a title with two eyes, and it takes the message TvPicture. 0; or in a later greeting, when he has just chosen, a TvShows, and in the next one 0 again. Not there: the host does not say that message |
| 30 | Room | from the app, only with Head, 8 bytes: the width (4) and the depth (4) of the free floor in millimetres, along x and along z around the point that "the seat in the room" counts from, 1 to 100,000 each. Not there, in a later greeting too: not known, or the headset's software has none |

**The player**: the app's first pad has that place as soon as it comes, without a press, and the others join as they do at the host. As 1 it takes the place of whoever has it; as 2 it does not: when somebody
is player 2 by now, the host says Close, Busy. In a later greeting another number changes the place at once. An app that comes back by itself says the same number as before. An app says 2 only to a host whose own greeting has 2 here, and 0 only to one with Watch, in a later greeting too; when its player wants that of another host, it closes with NoneShared.
With 0 the app's pads are there and are nobody's: they take no place, and whoever plays at the host goes on as if no app was there. One of them can still join as pads do at the host.
What he is then, he may not have chosen: a pad joins, somebody at the host changes places with it or has it leave. The host says it in Place.

### Agreement

| Id | Size | What |
|---|---|---|
| 1* | 4 | session: in every datagram, the one that belongs to the keys |
| 2 | 4 | codec (2), colour (2) |
| 3* | 8 | width, height of what is shown; both eyes side by side |
| 4 | 1 | 1: both eyes |
| 5 | 4 | pictures in 1000 seconds |
| 6* | 4 | bytes of a coded picture at most: without a ceiling a bit for each pixel, in HDR a quarter more, and with PyroWave1Full half as much again. The app's Ceiling is in it: it is one for a second, so when the title makes clearly fewer pictures than 5 says, each may have more, and the host says the Agreement again. Never more than without a ceiling. Where they would be less than a tenth of a bit for a pixel, 5 is a half, a third and so on instead |
| 7* | 4 | pieces of a picture at most |
| 8 | 9 | the title's sound: coding (2), samples a second (4), channels (1), frames in a piece (2). Not there: silent |
| 9 | 1 | 1: the title's own picture is HDR, whatever goes out; 0: it is not. Not there: the host does not say it, and SdrWhite and Tone do nothing there |
| 10 | 12 | what the title was told last of its screen, as Light: its HDR picture keeps to that, and the app's screen can be told so (HDR metadata). Not there: it has not asked |

### Pad

| Id | Size | What |
|---|---|---|
| 1* | 1 | its number, 0 to 15 |
| 2 | 4 | USB: maker (2), product (2) |
| 3 | 2 | type, as `SDL_GamepadType` |
| 4 | 4 | what it can, a bit each, see below |
| 5 | text | its name |
| 6 | text | of a headset's controller: its OpenXR interaction profile |
| 7 | 2 | 0 not known, 1 directly, 2 through Steam Input |
| 8 | 8 | of a headset's controllers: the buttons that the left one has (4) and the right one (4), a bit each, numbered as `SDL_GamepadButton` |
| 9 | 8 | their parts that can feel a finger, left (4), right (4), a bit each, see below |
| 10 | 2 | their grips, left (1), right (1): 0 none or not known, 1 pressed or not, 2 how far it is pulled, 3 that and a second stage beyond it |

What it can, from the lowest bit on: 0 touchpad, 1 gyro and acceleration, 2 trigger effects, 3 strength and frequency for each side, 4 light bar, 5 battery,
6 motors, 7 plays a sound with its actuators, 8 speaker, 9 headphones are plugged in, 10 lights for the player, 11 light of the mute button, 12 microphone that
the player allows.

Parts of a headset's controllers, from the lowest bit on: 0 trigger, 1 grip, 2 bumper, 3 stick, 4 A, 5 B, 6 X, 7 Y, 8 up, 9 down, 10 left, 11 right, 12 Menu, 13 View, 14 thumb rest,
15 trackpad. An app that does not say 8 to 10 is an older one. Controllers without a bumper have their grips stand in for the shoulder buttons: these are then held in the state
and not among the buttons of 8. A trackpad that stands in for a stick or for buttons is those: they are among the buttons of 8 and in the state, and 15 tells that a finger is on it. What
stands for what on each kind: README.md, "Controllers of other headsets".

### PadGone

| Id | Size | What |
|---|---|---|
| 1* | 1 | its number |

### Close

| Id | Size | What |
|---|---|---|
| 1 | 2 | the reason; one that is not known counts as 0 |
| 2 | text | a few words for the player |

### Pong

A Ping has only the first.

| Id | Size | What |
|---|---|---|
| 1* | 8 | the asker's number, given back: its clock in microseconds |
| 2 | 8 | the clock of the one who answers |

### MediaWay

| Id | Size | What |
|---|---|---|
| 1* | 4 | session |
| 2* | 2 | its UDP port |
| 3* | 16 each | the addresses where it is, 1 to 8, the likeliest first; IPv4 as ::ffff:a.b.c.d. An end may send to the address of the TCP connection instead, as these two do, because that one is known to work |

### Microphone

Said again each second while the title listens; without a word for 3 seconds the app stops.

| Id | Size | What |
|---|---|---|
| 1* | 1 | the pad |
| 2* | 1 | 1: listens |

### Overlay

The emulator's menu over the picture, as it changes: red, green, blue, alpha with 8 bits each, already multiplied by alpha. This message, then its coded bytes
in as many OverlayPieces as it takes; no other change comes in between. The first change of a connection, and each with a new size, is the whole. When there is
nothing to show 1 alone is enough, and the others are 0 if they are there.

| Id | Size | What |
|---|---|---|
| 1* | 4 | number of the change, from 1 |
| 2* | 8 | width, height of the whole, 4096 at most; 0: there is nothing to show |
| 3* | 16 | what changed: x, y, width, height |
| 4* | 4 | how many coded bytes come |
| 5 | 1 | 1: the pads are for the menu now and not for the title |
| 6 | 21 | only for an app with Apart: x, y, width, height of the part of the whole in which the performance figures are, and nothing else, all else is above that y; then 1 byte, where they hang: 1 below the left controller, 2 below the right one, 3 on the left wrist, 4 on the right one, and there they are seen only while the player looks that way; at an edge of what the player sees of the title: 5 top left, 6 top centre, 7 top right, 8 bottom right, 9 bottom centre, 10 bottom left; 0 or another number is top centre. Then 4 bytes: how many millimetres wide they are at a hand or a wrist, or at an edge as seen from 1.5 m, at most 2000, 0: as the app likes. It counts from this change on, whatever part that is of. Not there: there are none, or they are among the rest |

### OverlayPiece

| Id | Size | What |
|---|---|---|
| 1* | 4 | number of the change |
| 2 | 4 | where in the coded bytes it belongs |
| 3* | bytes | up to 4064 |

The first coded byte is 0 when the pixels follow as they are, row after row, and 1 when they follow in steps, each for one pixel or for a run that may go on into the
next rows. "Before" is the pixel to the left, or the end of the row above; outside the part everything is 0. Differences wrap.

| Step | What |
|---|---|
| `00iiiiii` | the pixel in place i of the table |
| `01rrggbb` | before, with r, g, b changed by -2 to 1: the bits less 2 |
| `10gggggg rrrrbbbb` | before, with g changed by -32 to 31, and r and b by that and -8 to 7 more |
| `110aaaaa` | before, with only alpha changed by -16 to 15 |
| `1110nnnn` | n + 1 pixels as the ones above them; n = 15: and as many more as follow, 7 bits a byte, the lowest first, the top bit: goes on |
| `1111nnnn` | n + 1 pixels as the one before; the same with n = 11, which is the last |
| `11111100 r g b` | that colour, alpha as before |
| `11111101 r g b a` | that pixel |
| `11111110 d` | before, with all four changed by d |

The table has 64 places, all 0 at first. A pixel, read as a number of 32 bits with red lowest, goes to the place `(pixel * 0x9e3779b1 mod 2^32) >> 26`, but only one
that came alone and not from the table.

### Figures

How the title was seen at the app since the last such message, for the host's own display of it: nothing else hangs on it. An app may leave it out, and a host may skip it.
A pair of times is the one in the middle and the worst, in microseconds; without the entry it is not known. A picture is shown when it is handed to the screen or the headset.

| Id | Size | What |
|---|---|---|
| 1* | 4 | over how many microseconds, 60 seconds at most |
| 2 | 8 | pictures shown, how many of them with holes |
| 3 | 8 | from a picture being whole to its being shown, also while it waited for its time (DueTimes) |
| 4 | 8 | from the title's picture being ready at the host to its being shown: entry 10 of its facts, and what followed by the host's clock |
| 5 | 4 | the longest time between two that were shown, or since the last one |
| 6 | 12 | not shown: lost on the way or not whole in time; whole, but another took its place, also while it waited for its time; the same without a refresh to spare for it |
| 7 | 4 | how often a piece of the title's sound was missing |
| 8 | 4 | of a headset that is worn: pictures it showed, whether the title had new ones or not |
| 9 | 8 | from asking it where the head is to showing the picture that was drawn for that |

### Network

What the host kept back in the last second, because the network does not carry more: the pictures become smaller and then fewer, and by what comes the app cannot tell it from a title
that draws little. It is only for the app's own display. A host may leave it out, and an app may skip it. A lack of memory at either end is not in it.

| Id | Size | What |
|---|---|---|
| 1 | 4 | so many per cent of the most bytes that the Agreement gives a picture were they allowed on average, 100 at most; without it 100. What the app's Ceiling does not allow is not missing. With PyroWave1Full, of two thirds of those: of what the picture takes in 4:2:0 |
| 2 | 8 | pictures sent, pictures not sent |

### Place

Which player the app is now, whatever has made it so. The host says it soon after the app has come, and at each change. It is only for the app's own display, and changes nothing of what the app
says in Player. A host may leave it out, and an app may skip it: then the app takes itself for what its player has chosen last.

| Id | Size | What |
|---|---|---|
| 1* | 1 | the first player that a pad of the app's has or gets back when it is switched on again; 0: none. While no pad of the app's has come yet, what was chosen |

### Covered

A menu of the app's own system is over the title, Steam's or the headset's for one, or the headset was taken off, so that its player cannot play: an emulator can tell the title what it tells it when its own menu is open, and many titles pause by
themselves then. Only an app that is a player says 1; as soon as it is none any more it says 0. Without this message nothing lies there. For the host as well it counts only while the app is there and is a
player: after a lost connection the app says it anew. A host that does not know this skips it, and the title goes on as before.

| Id | Size | What |
|---|---|---|
| 1* | 1 | 1: something lies over it, or nobody wears the headset |

### TvPicture

What the TV at the host shows while the app's player sees a title with two eyes. The setting is the host's, where it can be changed as well, and it stays when the app has gone. The player at the app changes it
with entry 29 of a later greeting. The host answers each such choice with what it has then, also when that is what it had said before, so that both show the same in the end, whoever was last. A greeting for another
reason has 0 there. An app that was told nothing has nothing to offer.

| Id | Size | What |
|---|---|---|
| 1* | 2 | a TvShows |

### Card

| Id | Size | What |
|---|---|---|
| 1* | 32 | the lasting key, the half that others may see |
| 2 | text | the name, the same as in Ask or Shown |

### Enter

| Id | Size | What |
|---|---|---|
| 1* | 16 | random, new each time the app starts. The same again takes the place of the connection before |

### Library

| Id | Size | What |
|---|---|---|
| 1* | 4 | number of the list, from 1 |
| 2* | 4 | how many Titles follow |

### Title

| Id | Size | What |
|---|---|---|
| 1* | 4 | number of the list |
| 2* | text | id: 1 to 32 of A-Z, a-z, 0-9, - and _, not beginning with -. It stays |
| 3 | text | name |
| 4 | 8 | last played: seconds since 1970; 0: never, or not known |
| 5 | 1 | 1: it can be played in a headset |
| 6 | 1 | Here or Away |
| 7 | 24 | for icon, background and logo a number of 8 bytes that is another one when the picture is; 0: there is none |
| 8 | 1 | 1: it is no title but the whole screen of the system, with whatever is started there. Started, seen and closed as a title. When a title that takes part is started there, that one is in Now with a run of its own, Starting at first, and nothing is said of an end. Not there: a title |
| 9 | 8 | the same for Start. Not there: there is none, or the host does not know that kind, and is not asked for it |

### Now

| Id | Size | What |
|---|---|---|
| 1* | 5 | step (1), run (4). The run is 0 with Nothing, and only then |
| 2* | text | the title's id; empty with Nothing. It need not be on the list |
| 3 | text | its name |
| 4 | 1 | 1: it is played in a headset |
| 5 | 1 | 1: a Greeting is answered now, and the title can be seen |
| 6 | 1 | 1: another device sees it, and a Greeting gets Busy |
| 7 | 1 | 1: this device may start and close titles |
| 8 | 5 | how the last one ended (1) and its run (4), until the next start |
| 9 | text | its id |
| 10 | text | a few words more |
| 11 | 1 | whether this device can be player 2: Free, Taken, or InVr; not there, or another number: the title's host does not know Player |
| 12 | 1 | 1: this device can only watch, but not with InVr. Whoever says it says 11 too; without that it counts as not there |
| 13 | 1 | 1: it runs without taking part. A Greeting gets Close with a few words, never a picture. It is closed as any other |

### Start

| Id | Size | What |
|---|---|---|
| 1* | 4 | number of the question, from 1, over Start and CloseTitle |
| 2* | text | the title's id |
| 3 | 1 | AsSet, OnScreen or InHeadset |
| 4 | 4 | the run that is to end first; 0: none runs |

### CloseTitle

| Id | Size | What |
|---|---|---|
| 1* | 4 | number of the question |
| 2* | 4 | the run |
| 3 | 1 | 1: from outside. Only with the step NoAnswer |

### Answer

| Id | Size | What |
|---|---|---|
| 1* | 4 | number of the question |
| 2* | 1 | Accepted, or why not |
| 3 | text | a few words more |

### ArtAsk

| Id | Size | What |
|---|---|---|
| 1* | 4 | number of the question, from 1, over all ArtAsks |
| 2* | text | the title's id |
| 3* | 1 | Icon, Background, Logo or Start |
| 4* | 1 | Small: an icon within 256x256, the others within 1280x720. Large: 512x512 and 1920x1080 |
| 5 | 1 | 1: the app can unpack JPEG as well as PNG |

### Art

| Id | Size | What |
|---|---|---|
| 1* | 4 | number of the question |
| 2 | 1 | Comes, NoArt or ArtLater. With the last two all below is 0, and no pieces follow |
| 3* | 14 | coding (2), width (4), height (4), bytes in all pieces (4) |
| 4* | 8 | the picture's number as in Title, of the one that comes now |

### ArtPiece

| Id | Size | What |
|---|---|---|
| 1* | 4 | number of the question |
| 2* | 4 | where in the picture's bytes it belongs |
| 3* | bytes | up to 4064 |

### Numbers in the library

A number that is not known counts as the one with a star; ArtKind and ArtCoding have none, for who does not know them says no.

| Name | Number | |
|---|---|---|
| Nothing | 0 | step: no title runs |
| Starting | 1 | step: it is not there yet |
| Loading | 2 | step*: it is there and has shown nothing yet |
| Running | 3 | step |
| Closing | 4 | step |
| NoAnswer | 5 | step: it was to close and has not for ten seconds, or was started and is not there after two minutes |
| Unknown | 0 | how it ended* |
| Quit | 1 | how it ended: the player did it at the host, in the title or in the emulator's menu. An app says nothing about it |
| Asked | 2 | how it ended: by CloseTitle |
| Crashed | 3 | how it ended |
| OutOfMemory | 4 | how it ended |
| NotStarted | 5 | how it ended: it did not get so far as to run |
| Stopped | 6 | how it ended: from outside |
| Free | 1 | player 2: nobody plays there |
| Taken | 2 | player 2: somebody does |
| InVr | 3 | player 2: there is none, for the title is played in VR |
| Here | 0 | files of a title* |
| Away | 1 | files: not there now, so it cannot be started |
| AsSet | 0 | start*: as at the host |
| OnScreen | 1 | start |
| InHeadset | 2 | start |
| Accepted | 1 | answer |
| NotAllowed | 2 | answer: this device may not |
| NotListed | 3 | answer |
| OtherRun | 4 | answer: another title runs than the app says, or none |
| NotYet | 5 | answer: something is being started or closed |
| NoFiles | 6 | answer: Away |
| NoScreen | 7 | answer: nobody is signed in at the host |
| Failed | 8 | answer* |
| Icon | 1 | kind of picture: square |
| Background | 2 | kind |
| Logo | 3 | kind: a layer over Background or Start, whole and as large as that, clear but for what is on it |
| Start | 4 | kind: under that layer while the title starts |
| Small | 1 | size |
| Large | 2 | size* |
| Comes | 0 | art |
| NoArt | 1 | art*: there is no such picture |
| ArtLater | 2 | art: not now. To be asked again when a title has ended, else on the next connection |
| Png | 1 | coding |
| Jpeg | 2 | coding |

## Datagrams

16 bytes that anyone can read: session (4), who sends (1), channel (1), kind (1), 0 (1), number (8). Then the body, encrypted, and a seal of 16 bytes that also
covers the 16 in front. 1,452 bytes at most, and none has to be cut on its way: each end finds out how much gets through (channel 0) and until then sends no
more than 1,200.

- **Number**: each end counts its datagrams from 1, over all channels, and uses none twice. The other end takes each once, and none that is over 8,192 behind
  the newest.
- **Keys**: `all` = BLAKE2b with 32 bytes, its key the 32 random bytes, over: `KLOF`, cipher (1), three zeros, the number of the keys (8), the handshake's hash
  (64). From it, with libsodium's `crypto_kdf_derive_from_key` and `KLdatagr`: 1 the host's key, 2 the app's, 3 sixteen bytes whose first four are the session
  (1 if they are 0). Datagram *n* is sealed with a key made in the same way from the sender's, with `KLrounds` and *n* / 2^26 as its number. The nonce is who
  sends (4 bytes) and *n* (8).

| Name | Number | |
|---|---|---|
| Host | 0 | who sends |
| App | 1 | |
| Control | 0 | channel: how much gets through |
| Picture | 1 | channel |
| Sound | 2 | channel |
| Input | 3 | channel, from the app |
| Effects | 4 | channel, from the host |

**Control**: kind 1 tries a size: a number (4), filled up with zeros to that size. Kind 2 is the answer with the same number. 0 as number only asks whether
anyone is there.

### Pictures

A picture is a row of **pieces**, one to a datagram: first its facts, cut into pieces of one size, then the coder's packets, the coarse parts first. Each can be
unpacked without the others, so a picture with holes in its fine parts can be shown. A packet that is too large for a datagram goes as several; the facts say
which belong together.

| Name | Number | |
|---|---|---|
| First | 1 | kind: in order, each once, spread over about two thirds of the time to the next picture |
| Second | 2 | kind: facts and coarse packets once more |
| Again | 3 | kind: asked for |
| Ask | 16 | kind, from the app |
| Report | 17 | kind, from the app |

In front of each piece 28 bytes: number of the picture from 1 (4), of the piece from 0, the facts' first (2), how many packets the picture has (2), of these coarse
(2), pieces sent for the first time so far (2), then in 32 bits the size of all facts (the lowest 20) and of each of their pieces but the last (12; 1024 to 1392),
when the picture began (4), when this datagram was sent (4), and the app's stamp (4). Times are microseconds, the lowest 32 bits.
**A stamp** is the sender's clock; the other end gives back the last one it got, advanced by how long it had it (0: none yet), and so both know the time there and
back.

**Mind the counts**: "packets" and "coarse" are without the facts' pieces. All others here, in questions and in reports count pieces, the facts' included. A picture has
as many pieces as its facts and its packets together. Its facts take their size divided by that of each piece, rounded up.

**Asking again**: the app sees by the first-time count, or because nothing comes any more, that something is missing, and asks: its stamp (4), the host's stamp
(4), picture (4), how many ranges (1), then for each its first piece (2) and count (2), in order and not overlapping. The host sends again what it had sent
before the moment that the app's answer speaks of. It answers for the newest picture only. The app should send each question twice, the second 0.7 ms after the
first: one can be lost too.

**Reports**: when a picture is whole or given up the app says how it fared; each report goes out four times, with the ones after it. The host sets its size and
pace by them. Its stamp (4), the host's (4), the room for a picture in pieces (2), how many reports (1, up to 4), bytes of each (1, now 33), then each: picture
(4), 1 whole + 2 can be shown (1), pieces (2), arrived (2), lost at first (2), asked for (2), then 4 bytes each: time from first piece to last, waited at its
end, waited at its beginning, time between first and last arrival, bytes that came in that time. An arrival is when the app's system had the datagram, not when the
app got round to it: the host takes these times for the network's, and an app that is often late by itself would get smaller pictures and lose full colour for it.
Linux and Android say when that was (SO_TIMESTAMPNS). Where nothing does, the moment of receiving has to do. The same holds for a stamp that is given back: it is
advanced from its arrival on. What was thrown away because the app came too late to make room counts as lost, and for
a second after it this library's app goes by the moment of receiving: smaller pictures do help then.

A picture count that falls while the datagrams' number rises means another sender: begin anew. The same holds for sound.

### Picture's facts

2 bytes with the size of the entries, the entries, then the tables of entry 9 with 2 bytes for each place. What is shown begins in the upper left corner of the
coded picture, so 4 and 5 need 3. With neither of the two there is nothing to show: black. Codec and colour count for this picture alone: when the title changes from SDR to
HDR, the first picture that says so is the first in HDR, whether the Agreement has come yet or not. It is the same with the codec when the player wants full colour, or no longer.

| Id | Size | What |
|---|---|---|
| 1 | 8 | the emulator's count of pictures |
| 2 | 4 | codec (2), colour (2) |
| 3 | 8 | width, height as coded, 16384 at most |
| 4 | 8 | width, height of a picture for a screen |
| 5 | 8 | or of one eye; both lie side by side |
| 6 | 8 | number of the headset's state that the eyes were drawn for |
| 7 | 28 | and its head: a pose |
| 8 | 20 | and its lenses |
| 9 | 8 | places in the tables for one eye's columns (4) and rows (4), which spread out a picture that was squeezed at its edges: left columns, left rows, right columns, right rows |
| 10 | 4 | microseconds from the title's picture being ready to the coded one |
| 11 | 2 each | packets (from 0, as pieces without the facts') that belong to the one before them |
| 12 | 1 | bits a colour, 9 to 16, that an SDR picture had before it was coded, for an app that has said Fine; not there: 8. The bitstream is the same: planes of 16 bits show what is in it, planes of 8 a picture as before |
| 13 | 4 | when the picture is due: when the host gave it to its own screen, in microseconds of its clock, the lowest 32 bits as in a piece's head. For an app that has said DueTimes. Not there: the host had not yet given it there, or does not know. Then the app shows the picture when it comes |

A **pose**: a quaternion x, y, z, w and a place x, y, z in metres, right-handed, y up, -z forward. **Lenses**: tangents of the left eye's view outwards,
inwards, up, down, and the distance from the middle to an eye in metres.

| Name | Number | |
|---|---|---|
| PyroWave1 | 1 | codec: PyroWave's bitstream 1, 4:2:0 |
| PyroWave1Full | 2 | codec: the same bitstream, 4:4:4: colour at every pixel. At most 18,874,368 pixels, for PyroWave counts its blocks with 16 bits |
| Sdr709 | 1 | colour: 8 bits, BT.709, full range |
| Hdr10 | 2 | colour: 10 bits, BT.2020, PQ (ST 2084, 1 being 10,000 nits), full range, luma and chroma of the PQ numbers (non-constant luminance) |
| Natural | 1 | ToneMapping: as for an SDR TV, brightness gives way from three quarters of white on |
| Highlights | 2 | ToneMapping: it begins sooner, and bright parts keep more of what is in them |
| Contrast | 3 | ToneMapping: it begins late, and dark and bright are farther apart |
| OneEye | 1 | TvShows: what one eye sees, as an ordinary picture |
| BothEyes | 2 | TvShows: side by side |
| Black | 3 | TvShows: nothing of it |
| Pcm16 | 1 | sound: samples of 16 bits, the channels in turn |

### Sound

Kind 1, the title's: number of the piece from 1 (4), its size (2), the size of the one before (2), the piece, and the one before once more: so one that is lost
is not heard. The host sends 2.5 ms in each.

Kind 2, the title's in more than two channels, only for an app that has said SoundChannels, and never more of them than it said last: as kind 1, with one byte more before the piece: how many
channels, 6 or 8. Samples of 16 bits (Pcm16), in the rate that the Agreement says, the channels in turn: front left, front right, centre, LFE, then with 6 left and right behind the
listener, with 8 back left, back right, side left, side right. The LFE is as loud as the title gives it, and nobody has added the 10 dB that a receiver may. How many frames there are, the size says; the
host sends 40, for two such pieces have to fit into a datagram. One where the size does not fit the channels is refused. Both kinds are numbered together. The host may go from one to the other
at any time without another Agreement, which speaks of kind 1 alone; the first datagram after that has no piece before it.

Kind 16 + pad is what a pad's two actuators do as a sound of two channels, 32 + pad its speaker, 48 + pad its microphone (from the app). Silence is not sent. 2
bytes with the size of the entries, then:

### Pad's sound

| Id | Size | What |
|---|---|---|
| 1* | 4 | number of the piece, from 1 |
| 2* | 10 | the sender's clock (8), and how much later the piece's time is (2), in microseconds |
| 3* | 9 | coding (2), samples a second (4), channels (1), frames (2) |
| 4* | bytes | the piece, 640 at most |
| 5 | bytes | pieces before it: how much earlier each was (2), and the piece, the latest first |

### Pads and headset

On Input with kind 1 + pad its state, with kind 64 the headset's; on Effects with kind 1 + pad what the pad is to do. Each is the **whole state**: the newest
counts and a lost one is made up for by the next. So it is sent when something changes, soon once more if nothing newer has followed, and at least each tenth of a second; an end that hears nothing
for a second lets go of all. Many small datagrams take the air of a Wi-Fi from the pictures. So the app sends at once only what begins or ends: a button, a finger that comes or goes, a trigger that is
pulled or let go. What only flows (motion, sticks, a finger that moves) goes at most each 8 ms, for all pads at the same moment, each in its datagram. Turning is then the mean since the state before, so that
turning multiplied by the clock's step is the whole angle; when the sensor says nothing more its last value follows, a microsecond later by the clock. A state of a pad that no message described is thrown away. 2 bytes with the size of the entries, then:

### Pad's state

| Id | Size | What |
|---|---|---|
| 1 | 4 | buttons that are held, a bit each, numbered as `SDL_GamepadButton` |
| 2 | 32 | how often each was pressed since the pad was described; after 255 comes 0. So no short press is lost |
| 3 | 8 | sticks: left x, y, right x, y, signed; right and down are positive |
| 4 | 4 | triggers left, right, 0 to 32767 |
| 5 | 4 | the same for a headset's grips |
| 6 | 12 | two fingers on the touchpad, each: 1 down (1), count of touches (1), x (2), y (2), 65535 being right and bottom |
| 7 | 28 | clock (4), turning x, y, z in radians a second, acceleration x, y, z in m/s2 with gravity. The axes are SDL's: x to the right, y up out of the pad's face, z towards the player, each turning counter-clockwise for whoever looks from its end. A headset's controllers, as one pad, have that of one of them, whose front is where it points; its acceleration is gravity alone |
| 8 | 2 | battery: percent (1), 1 charging (1) |
| 9 | 4 | the app's clock when it heard of the last press or move that is in it, the lowest 32 bits; not 0. For how long that takes to the title |
| 10 | 8 | parts of a headset's controllers with a finger on them, pressed or not: left (4), right (4), bits as in Pad. Not there: none. It is no press, and none while the app's pages have the controllers |
| 11 | 4 | how near a finger is to the left and right trigger, the left and right grip: 0 far or not known, 255 on it. Not there: they do not tell |
| 12 | 4 | the second stage of the grips, left, right, 0 to 32767; one that only clicks has nothing in between. Not there: 0 |

### Pad's effects

| Id | Size | What |
|---|---|---|
| 1 | 4 | the low and the high motor, 65535 all they can |
| 2 | 16 | left, then right: strength 0 to 1, frequency in Hz (0: as the pad likes) |
| 3 | bytes | the left trigger's effect as the pad takes it, 16 at most. Empty: none, the trigger moves freely |
| 4 | bytes | the right one's |
| 5 | 3 | light: red, green, blue |
| 6 | 1 | the five lights for the player, a bit each |
| 7 | 1 | light of the mute button: 0 off, 1 on, 2 breathing |

### Headset's state

| Id | Size | What |
|---|---|---|
| 1* | 8 | its number, from 1 |
| 2 | 1 | 1: it is worn |
| 3 | 28 | the head's pose when the picture will be seen, from the seat |
| 4 | 28 | the seat in the room |
| 5 | 28 | the left hand, as it holds the controller |
| 6 | 28 | the right hand |
| 7 | 12 | where the eyes look, as the head sees it: a direction x, y, z of length 1 |
| 8 | 20 | the lenses |
| 9 | 28 | where the left controller points: along -z. Not there: not known, and 5 is not it |
| 10 | 28 | the right one |
| 11 | 2 | the left controller, then the right one: 0 it is off or not there, 1 it is there and nobody knows where, 2 its place is guessed, 3 it is seen. Not there: nobody can say now, as the headset's own menu has them or nobody wears it, or the app does not know this entry; then a controller that was there still is |

## Reasons to close

| Name | Number | |
|---|---|---|
| Other | 0 | |
| Left | 1 | the player did it |
| TitleEnded | 2 | not how: that a host with a service says (Now) |
| NoRoom | 3 | no memory for what was asked for |
| NoneShared | 4 | no picture that both can: no codec or colour in common, no room for one, or an entry for it was missing |
| Broken | 5 | the other end sent what cannot be, or not what was needed in time |
| Busy | 6 | another app is there |
| Unpaired | 7 | who says it has taken the other one off its list |
