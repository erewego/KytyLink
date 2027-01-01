# Who can connect, and what others can see

The **host** is the machine on which the game runs, the **app** is on the other device. They have one TCP connection for messages and send pictures, sound
and pads as UDP datagrams. Both are always encrypted, also at home, and there is no switch to turn it off. Beside that the app asks the internet for one thing: [a newer version of itself](#a-newer-version). What is sent, and what is kept where, in the words of a player: [PRIVACY.md](../PRIVACY.md).

Nothing here is a cipher or a protocol of our own. The connection begins with the [Noise protocol](https://noiseprotocol.org/noise.html), revision 34, a new
device is paired with [CPace](https://datatracker.ietf.org/doc/draft-irtf-cfrg-cpace/), draft 21, and libsodium does the calculating. `transport/noise.cpp` and
`transport/cpace.cpp` are checked against published values, `tests/security-tests.cpp` and `tests/pairing-tests.cpp` do what is claimed below.

## Against whom

| Who | What he can do | What he cannot do |
|---|---|---|
| Somebody who listens in the network | see that the two talk, when, how much, and by which of the two ways they know each other; of each datagram its number, channel (picture, sound, pads), kind and session number. While a device is paired: both names, and whether the code was right. What a host announces (below) | read or change anything else. He sees no lasting key, and nothing by which he could try codes at home |
| The same with recordings, who later steals the host's key or the secret | read the first message of each connection: the list of ciphers and, by lasting keys, which device it was | read anything said after it: that needs the throwaway keys, and they are gone |
| A stranger who can reach the host's port | learn that a KytyLink host listens there, its name and by which ways it lets in, use its time (below), have a code on its screen, from one address nearly always for ten minutes and then half of the time, from many always; guess 20 times and then once a minute, 100 times in all, and then no new device gets a code until the player allows that again; and keep others from being paired (all below). The player ends that with **New devices: Blocked** | get any other answer, unless he has recorded a first message (below); learn whether a name or a device is known there |
| Somebody in between, who can change or hold back packets | cut the connection, or not let it come about; guess once at each code that the player types | read, change, repeat or leave out a message unnoticed, make the two use a weaker cipher or another version |
| The finder of a paired device | connect as this device, until it is removed from the host's list | read recordings of earlier connections, or be another device |
| Somebody with the host's key file | pretend to the paired devices that he is the host | be one of the devices towards the real host |
| Somebody who knows the *secret*, where one is used | be either of the two, and stand between them | read recordings after the first message |

**Not protected against:** another program that runs as the same user on one of the two machines; traffic that shows by its size and its time what goes on
(how much moves in the picture, when a key is typed); somebody who floods the network or the port.

## The two ways to know each other

- **By lasting keys**: `Noise_IK_25519_ChaChaPoly_BLAKE2b`. Each device has a key of its own, and each knows the other's public half from
  pairing.
- **By a secret**: `Noise_NNpsk0_25519_ChaChaPoly_BLAKE2b`, with 32 random bytes that both have as its `psk`. It is for tests, and for the
  moment of pairing. It must be random: a short code is no secret.

The app says which one, by what it was given. The host lets in only by the ways that it has opened. Neither tries the other one when the first fails.

*Why IK and not KK*, the other pattern for two that know each other: with KK the host must know who calls before it can read the first message. The device
would have to say it openly, or the host try every device it knows for each stranger. Against stolen keys and repeated messages the two are equally good.
The price of IK is that the host's stolen key shows in old recordings which device it was.

## The messages

What stands in [ ] is encrypted, and each such piece is 16 bytes longer than what is in it.

| | By lasting keys | By a secret |
|---|---|---|
| 1. App | version (1), way (1), throwaway key (32), [its lasting key (32)], [ciphers it has (1)]: **99 bytes** | version (1), way (1), throwaway key (32), [ciphers it has (1)]: **51 bytes** |
| 2. Host | throwaway key (32), [the cipher (1)]: **49 bytes** | the same |
| 3. App | size (2), ["I am here" (1)]: **19 bytes** | the same |

Numbers have their lowest byte first. The version is 1. Ways: 1 by a secret, 2 by lasting keys. Ciphers: 1 AES-256-GCM, 2 ChaCha20-Poly1305, 3 both; from the
host 0 means none in common.

- The two bytes in the clear tell the host how to read the rest. They also go into the hash with which every encrypted piece of the handshake is checked
  (Noise's prologue: `KytyLink`, version, way), so changing them only breaks the connection.
- The cipher is for the datagrams: AES when both have it. It is settled inside the encrypted parts.
- **The host answers only a first message that is right** and, by lasting keys, comes from a device on its list. All others are hung up on, whatever the
  reason; the host's log has it, the caller does not.
- **A recorded first message** is right too. The host remembers the last 4,096 that it has answered, at all its doors, and does not answer them again. It
  does answer one that it does not remember: after a restart, or one that was held back and never came. Whoever sent it cannot read the answer without the
  throwaway key, so message 3 does not come, and nobody is let in before that. The same stops somebody who writes a device's first message with the host's
  stolen key.
- **What such an answer gives away:** that this is the host for which the message was meant, also at another address, and that the device is still on its
  list. A device that was removed can recognise the host by the time as well: it is hung up on a little later than one that does not know the host's key (125
  and 80 microseconds, measured inside one machine).
- A device that is removed is refused from its next connection on, also between messages 1 and 3. One that is connected has to be cut off by the program
  that removes it (`ControlWay::Device` says who it is); `HostSession` does so, and says why: `Unpaired`. One that comes later is hung up on like a stranger,
  so an app that is refused can only suppose that it was unpaired. It keeps its pairing until the player removes it or pairs again.
- A device can take itself off the host's list, by the same word as the last one of a connection by lasting keys. So nobody else can say it in its place.

**After that**, and already in message 3, each message is: size (2 bytes, in the clear), then encrypted one byte that says what it is (0 a message, 1 the last
one, 2 keys for datagrams, 3 "I am here") and up to 4,096 bytes. It is always ChaCha20-Poly1305, with one key for each direction. The nonce counts the
messages and is not sent, so one that is repeated, swapped or missing cannot be opened, and the connection ends. After each message its key is replaced by
one that follows from it (Noise's Rekey), from which there is no way back. A connection that was cut has no last message. Greetings, which hold the device's
name, are filled up to 512 bytes, so that their size does not tell its length.

## Pairing

The app asks, the host shows six digits on its screen, the player types them in the app. From the digits both make a strong secret with CPace, prove to each other that they
have it, begin a connection with it (NNpsk0), and in that tell each other their lasting keys and names. From then on they come together by the keys. The bytes are in
[PROTOCOL.md](PROTOCOL.md).

**Why not simply the digits as the secret**: whoever has recorded one handshake tries all million of them within seconds. With CPace each guess takes a new code on the
screen, and a listener gets nothing to try them on.

**What both have to have the same**, or their secrets differ as with a wrong code:

| CPace's | Is | So that |
|---|---|---|
| PRS | the six digits | |
| sid | 16 random bytes of each | nothing recorded fits a second time |
| CI | `KytyLink pairing`, the app's whole first message and the host's whole answer, in this order | nobody in between can have changed the version, either name or anything else in them: the name that the player reads on the screen is that of the app which gets in |
| ADa, ADb | `app`, `host` | nobody can give one end its own words back as the other's |

The addresses are not in it: behind an SSH tunnel or a router each end sees other ones, and an attacker who passes everything on unchanged gets nothing by it. The lasting
keys are not in it either: they come afterwards, inside the encryption, so that nobody else sees which devices belong together.

**What limits guessing and noise** (`session/pairingLimits.h`):

- A code is good for one try and two minutes. The try begins with the app's share. Whoever hangs up after that has used it up as well.
- **A device that has typed five wrong codes is locked**, each less than ten minutes after the one before: it gets none for a minute, then for two, four, eight and ten. Everybody else can
  pair meanwhile. A right code of its own, or an hour without a wrong one, and it is a minute again. Its app says how long it is.
- **After twenty wrong codes of all together codes come slowly**: one a minute, whoever asks, until an hour has passed without a wrong one. It locks nobody. It is there because
  devices are told apart by their address: a stranger has nothing else that he cannot change at will, and he can have many, IPv4 and IPv6. A right code does not end it, for it may be
  another one's.
- **After a hundred wrong codes without a right one among them there are no codes at all any more**, however long that took, until the player allows new devices again. So one who guesses has a hundred tries in
  all, one chance in 10,000, each time that the player does so, however many addresses he has, how long he waits and how often the machine is switched off and on. He needs an hour and twenty minutes for it, in which a
  code comes on the TV each minute. Any right code, also another device's, begins the count anew. (By the rules above alone he would have 1,460 tries a day, and in a year in which the machine is always on a chance of 41 %.)
- One code at a time. Who asked and did not try his code gets the next one ten seconds after that one went, then after one, two, four, eight and ten minutes; anybody else after ten seconds. The
  player at the host can turn a code away: that device is not heard for ten minutes, and anybody else for ten seconds.
- The host remembers 64 addresses. For a new one the one that goes has the least left to wait. A stranger cannot push out a lock of his before its time: each new
  address costs him a code, and there are not that many. He can have the host forget how often he was locked, with 64 other addresses; then the slow codes hold him.
- **The hundred outlive the program and the machine, when the program does its part**: it is told each new count before the device hears that its code was wrong (`PairingScreen::WrongCodes`), writes it down, and says it at its
  next start (`HostPairing::GoOnFrom`). Kyty does, in the file that says whether new devices may ask; one that is there and of no use counts as Blocked. While that cannot be written, on a full disk, the count is in memory
  alone; then no device can be paired either, with the right code or without. Everything else here, who is locked and that codes come slowly, is in memory only: a host that starts anew gives twenty quick ones again, and
  they count among the hundred.
- The app counts for itself: after five codes that were tried and wrong it is over, and the player has to pick the system again. Only once it goes on after them, when the host has locked it for a
  time. It is for somebody in between who shows the player the same code again and again.
- The host says "wrong" only after the app has shown its proof, or when its share is none at all, which has nothing to do with the code. The answers do not depend on what is on the host's list.
- The program can shut it altogether (`HostPairing::Allow`): then asking is a way that is not open, and nobody gets an answer.

**What is left:**

- **A stranger in the network can keep new devices from being paired for as long as he is there**, from a few addresses that take turns: the next code is for whoever asks first, and he can
  always be that. In a made-up day beside one with six addresses the player got one code or none. Beside one with a single address he got all, and waited five minutes at most. Those who are
  paired already do not notice. The program can end the codes by letting nobody ask (`HostPairing::Allow`). Kyty has a switch for that, "New devices"; it is on when nobody has touched it,
  because a player who first has to open something at the TV does not know why the app fails.
- Several devices behind one address, as behind a router of their own, count as one: they are locked together. So is a player whose address a stranger has taken.
- **The name beside a code is the stranger's own words.** He could write another code there, one that he knows, and be in the system's place at the app: who types that one is paired with him. So of
  a name of somebody who is not paired there are 24 characters at most, and three digits (`StrangersName`), at the host and in the app's list. It can still say "The code is ..." and numbers
  in words. Whoever draws it has to give the code a place and a look of its own.
- The name on the screen proves nothing. If a stranger asks at the same moment with the name of your device, the code on the screen is his, and your app says "Wait a
  minute". It takes no digits until the code is its own.
- A device whose network fails while its code is on the screen keeps the place until the two minutes are over.
- If the connection breaks after the host has stored the app and before the app has the host's key, the host has a device on its list that does not know it. It cannot connect. Paired again, it is
  the same entry.
- A device says its lasting key without proving that it has it. So one that had the right code can put another device's key on the list, or change the name of one that is there if it knows its
  key, which only the host and that device do. It gets in by neither, and what it lets in so it could let in with its own key as well. A proof would need another handshake (XXpsk0).

## What a host announces

So that apps find it, a host answers questions in the home network: that it is a KytyLink host, its name, its port, the version and a short mark of its lasting key. Everybody
in the network can ask. It says nothing of who the user is or what is played, but the name is what the program gives: it should not be a person's. By the mark a host can be recognised
again, also under another name.

It answers only machines in the same network, and when its doors are at some of its addresses only, in the networks of these; 50 times in a second at most and five to one address, with 512 bytes at most. The app believes none of it: an answer can only
bring up a line in the list, 32 of them at most and four from one address, and names nobody but the machine that it came from. Whether it is the system that this device is paired
with shows in the handshake. A liar with many addresses, or who floods the network, can keep an app from finding a new system, not get between them. An address that is typed needs none of this.

## When the service runs

With the service ([SERVICE.md](SERVICE.md)) a host is there all the time and not only while a title runs, and it starts programs. It is a program of the user's, without other rights than his, and he has to switch it on.

| Who | Can | Cannot |
|---|---|---|
| A stranger in the network | all that is said above of a stranger, but now whenever the machine is on | see that there is a library, a title or a picture; have anything started. He gets no byte of the messages of the library, for these come after the handshake |
| A paired device | see the list of titles with names, pictures and when each was last played, see and hear the title that runs and play it, start and close titles | start anything that is not on the list (but for [the system's own screen](#when-the-systems-own-screen-is-on-the-list)), name a file, a program or an option, or learn where the files are; see the devices, change who may what, or have a code shown for another one |
| A paired device that may not start | the same, but for starting and closing. **It can still play**: its pads reach the title and the emulator's menu, where the emulator is to do nothing for them that ends the title, starts it again, or lets in and unpairs devices | start or close over the library: the host decides that at each question, whatever the app shows. See the code of a new device, by which its owner would let in one that may: the emulator is to leave it out of the overlay that this device gets |
| Another program of the same user | attach as a title, answer in the service's place, read keys and list | - (not protected against, as above) |

- **What starts a program is an id of 32 letters at most**, which is looked for in the host's own list. What is run stands in that list, a file that only the user can write, and goes to the program as words and never through a shell. Name, text and pictures of a title are never part of a command.
- **All that comes from an app has a bound**: 8 apps and 2 of one device, 8 connections that have said nothing yet and 4 of one device, so that none keeps the others out; messages of 4,096 bytes, 16 questions for pictures that wait, pictures sent from the disk and not from memory, one start at a time and three seconds between two. An app cannot make the host keep more than that, nor have pictures made while a title needs the memory.
- **The app believes a host as little**: 1,000 titles, 8 MiB for a picture and no more than the size that it asked for, looked at again after unpacking; names become plain text, and a file that it keeps is called by an id that has passed the same test.
- **A new device needs a place where the code is seen**: the title's screen or the system's own. When there is none nobody can ask. With the service a host can be on day and night, so it is there that the hundred wrong codes count: then **New devices** is
  Blocked by itself, the system says so once, and it stays so through every new start until the player allows them. Those that are paired notice nothing. A stranger can bring that about on
  purpose; he could keep new devices out before, too.
- **A connection that is handed to the title** goes with its keys over a socket in a folder that only the user can open, once, and the service wipes its own. Until the title says that it has it, the service can end the connection, and nothing else. No key for datagrams ever goes that way.
- **The log** has the name of a device that starts or closes something, the title's id, the answer and how a title ended; refused callers as before. It has no codes, keys, messages or pictures, and no list of titles.

## When the system's own screen is on the list

An emulator may offer the whole screen of its system as one entry of the list ([SERVICE.md](SERVICE.md), "The system's own screen"), Steam's big picture for instance. **Who gets in there sits at the machine.** All that the table above says a paired device cannot do, it can do there with a controller:

- start what is not on the list, install and delete it;
- reach whatever settings that screen has, those of KytyLink among them: say who may start games, let a new device in, and read its code;
- buy, where the shop asks for no password, and write to people in the player's name;
- power the machine off;
- see and hear all that is done there meanwhile, also by somebody who sits at it: what is typed on the screen's keyboard as well, passwords included where they are shown.

What stands between a paired device and this:

- **The switch at the machine is the only barrier.** It is the emulator's, and is to be off until the player turns it on. Off counts at once, for who is in there as well. Whoever is in there can turn it on for later: it was on already.
- **A device that may not start games does not get in**, whoever has started the entry, and is sent out when that right is taken from it: else it would have it all the same. The host looks at each caller and four times a second.
- **There is no right of its own for it**, by device. Every device that may start games has all of it, and so has who finds one: such a device is to be unpaired at once.
- **It is said at the machine that somebody is connected.** An emulator that cannot say so is not to show the screen.

## A newer version

At most once a day the app looks on GitHub's page of this repository whether there is a newer version, unless **Update check** is off in its settings. Nothing is installed by itself: the settings show **Update**, and that downloads, checks, puts it in place and
starts it. None of it while a title is played or the app is connected, the look neither: one that is due waits until that is over. It is about the app alone, never about the machine with Kyty. The code is in `app/update/`, and `tests/update-tests.cpp`, `tests/update-https-tests.py` and `tests/release-tests.py` do what is claimed here.
A settings file that is there and cannot be read counts as Off.

**What is believed is the signature, not GitHub.** Each release has a text, `kytylink-release.txt`, with the version and the name, size and SHA-256 of each package, and `kytylink-release.sig`: Ed25519 by a key that is on the maintainer's own machine and nowhere else, over the words
`KytyLink release text, signed for its updater`, a line's end, and the text. By these words a signature that the key made for something else is none for a release. The app has the public half built in.

1. Text and signature are fetched, 4 KB and 64 bytes at most. The signature is checked before anything in the text is read.
2. Only a higher version than the app's own counts, number by number. Of two that it has seen the higher one stays, so nobody can take back what was found. If its package is gone from the page it is not offered any more, but nothing lower is either.
3. The package comes to a new file beside the place where it will be, no more bytes than the text says. Only when its size and its SHA-256 are right is it unpacked.
4. The new one is started once, without a window, and has to say its version: on Windows and from an AppImage with `--self-check`, in a Steam Frame as its own installer. One that this system cannot load, for a library that is missing or too old, is thrown away. Whether its window opens and a picture comes is not tried.
5. It takes the old one's place by a rename. What ends the app before that leaves the old one whole, after it the new one; what lies about is cleared at the next start. If somebody has put another file there by hand since the app was started, it is replaced only when it is known to be older than the new one.

| Who | What he can do | What he cannot do |
|---|---|---|
| Somebody in the network, or in between on the internet | see that this address asks GitHub, and by the size perhaps that it loads a package; keep the answers away, so that no newer version is ever shown. That is not said: a look that nobody asked for shows no error | change a byte of it: HTTPS, certificates that the system trusts, and no way on to plain HTTP. Whoever has a certificate that the system trusts is still only as far as the next line |
| Somebody with the GitHub account | take the releases away, so that there is nothing newer; give out a release that was signed once, higher than what an app has, though a newer one is there; **put a changed file on the page for people who download it by hand**, for these check at most `SHA256SUMS`, which lies beside it; count requests | have an app install anything that was not signed, or anything older than itself |
| Somebody with an old signed release | the same: an app that is older than it can be given it, as it would have been at that time. One that has seen a newer one keeps to that, also when that is gone from the page | bring an app back to an older version with a known fault |
| Another program of the same user | everything: change the app's files without any update, its settings, or the file that says when the last look was. (Not protected against, as above.) | by that file alone, have something installed that is not signed: the text in it is checked again with its signature at each start |
| Somebody with the signing key | give every app that looks a version of his. He also needs the page of releases, or the network and a certificate | - |

**What goes out**: a request for a file with a fixed name, with `Host`, `User-Agent: KytyLink` and, from curl, `Accept: */*`, from Windows `Connection: Keep-Alive`, from Android both and `Accept-Encoding: identity`. No version, no system, no language, no cookies. After **Update** the package's name is in it, and so the system and the version that is wanted. GitHub sees the address it comes from, and sends the app on to its servers for files.

**How the request is made**: with what each system has, so nothing of it is in this repository. Windows: WinHTTP. Linux and the Steam Frame: the system's `curl`, started without a shell, with a fixed list of words, without the user's `.curlrc` and without the variables that could make it trust another
list of certificates. Android: `HttpsURLConnection`. A proxy that is set for the system is used.

**What is not done**: an app cannot tell that it is kept from newer versions. There is no way back by itself from a new version that can be loaded and is then broken: take the package before it from the page. On Windows the packages themselves have no signature that Windows knows.

### The keys of the releases

`app/update/releaseKeys.h` has room for two public keys. As long as both places are empty there is none of this in the app: no request, and no row in the settings.

- **The first** signs the releases. Its secret half is a file on the maintainer's machine, readable by nobody else, with a copy that is not on any machine that is on. `packages/release.sh` takes it from neither the repository nor the folder of what is published.
- **The second** is for the day when the first is lost or stolen. It is made together with it, and its secret half is kept elsewhere, offline. Each signature by either of them counts, so the apps that are there already know it.

`release_key` is the program for them. It is built from the repository (`cmake --build build --target release_key`) and is in no package:

```
release_key make FILE                     a new pair into FILE, which must not be there yet; says the public half
release_key show FILE                     says the public half
release_key sign FILE TEXT SIGNATURE      what packages/release.sh does
release_key check TEXT SIGNATURE [KEY]    with the keys that are built in, or with this one
```

**The first is lost** (nobody else has it): sign the next release with the second. Every app takes it. In that release the header has the second key in the first place, and a new one, made for it, in the second. Apps that skip this release still know the second key.

**The first is stolen**: the same, at once, and with the highest version that there is, for an app keeps to the higher one. What the thief signs counts for all apps that have not taken that release yet: nothing calls a key back from outside. Say so on the page of releases.

**Both are lost**: nobody gets an update any more. Make new ones, and ask everybody to install that version by hand.

## The keys for datagrams

AES-GCM breaks when two datagrams are sealed with the same key and the same number: it gives away what they say, and lets others forge more. Each sender
counts its datagrams from 1, so **no two senders may ever have the same key**, also when a game is started again or another process does the sending.

1. The service that holds the connection makes an **offer**: the hash of the handshake, the number of this set of keys (1, 2, 3, ...), the cipher. It is no
   secret.
2. The process that will send draws 32 random bytes and makes its keys: BLAKE2b, with these bytes as its key, over the whole offer. From the result come
   one key for each direction and the session's number.
3. It gives the random bytes back, and the service tells the app the number and the bytes over the encrypted connection. The app makes the same keys.

When one process does both, it is the same three steps inside `ControlWay::TakeKeys`. It holds because each sender puts in something that it knows itself to
be new, and relies on nobody else for it:

- **The host's end** draws the random bytes in the process that sends, at that moment. An offer that is copied and used twice gives two different sets.
  Only the first answer to an offer is passed on, so the app understands one of them, and the other is only noise.
- **The app's end** mixes in the hash of the handshake, which contains the throwaway key that it made for this connection, and the number, which it takes
  only if it is higher than all before; else it ends the connection. So a host that says the same bytes again still gives it other keys.

**It does not hold for a process that is doubled after it made its keys**, by fork or because a virtual machine is set back to an earlier moment: both send
with one key and the same numbers, and nothing here notices. Whoever does that has to ask for new keys.

Within one set the key changes every 2^26 datagrams. The receiver takes each number once, and none that is more than 8,192 behind the newest.

## What a stranger can cost the host

16 callers can be at the door at once, 4 from one address, each for two seconds. When it is full, one has to go for the next: whoever has waited longest
without a right first message, but when more than half of the places are held by callers who have said one, whoever came first of these. What somebody has
said is heard before he goes. So neither silent callers nor recordings hold the door against an app, which says each message as soon as it can, and not both
together either: with recordings in all places six silent callers may come before each of its messages, and it still gets in (`Together` in the tests).

Who has to go for another, or takes too long, is cut off (TCP reset), and who is refused is hung up on. So an app does not take a crowd for a wrong key: it
tries again, and says "Busy" when that does not help. All that a stranger learns by it is whether others are calling as well.

A wrong first message costs a few hashes (by a secret) or one to two multiplications on the curve (by lasting keys): about 6 to 8 and 40 to 150 microseconds on a
desktop processor. How often somebody may call is not limited, and **a flood can keep an app out**: it keeps one thread of the host busy, and before that
the system's queue has room for 64. Measured inside one machine, with callers from ever new addresses: at 1,000 wrong messages a second the app was always in
within 10 ms; at several thousand it mostly came in, but sometimes only after a second or not at the first try.

Of those who are sent away the host is told one in a second at most, and the number of all, so that nobody can fill its log.

## Files and memory

A device's lasting key and the list of paired devices, at the app of hosts, are small text files that only the user can read: on Linux by their mode (0600; one that others could
read or change is refused), on Windows by the rights of the user's profile, in which they have to be. They are not encrypted. A key is never overwritten by
a new one, and a list with a damaged line lets nobody in. The curve would take a public key in more than one spelling; the list takes only the usual one, so
that a device is on it once, and gone when it is removed.

Keys are wiped when they are no longer needed, compared in constant time, and never written to a log. In a build with optimisation they are wiped from the stack
too, after each step of the handshake and each time that keys for datagrams are made.
Points on the curve that would give a result that anybody can foresee are refused. The specification lets an implementation go on with zeros or stop, and
advises against stopping because implementations then differ, not because it is weaker; libsodium reports such points, and here the connection ends.
