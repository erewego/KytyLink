# Who can connect, and what others can see

The **host** is the machine on which the game runs, the **app** is on the other device. They have one TCP connection for messages and send pictures, sound
and pads as UDP datagrams. Both are always encrypted, also at home, and there is no switch to turn it off.

Nothing here is a cipher or a protocol of our own. The connection begins with the [Noise protocol](https://noiseprotocol.org/noise.html), revision 34, and
libsodium does the calculating. `transport/noise.cpp` is checked against published values, `tests/security-tests.cpp` does what is claimed below.

## Against whom

| Who | What he can do | What he cannot do |
|---|---|---|
| Somebody who listens in the network | see that the two talk, when, how much, and by which of the two ways they know each other; of each datagram its number, channel (picture, sound, pads), kind and session number | read or change anything else. He sees no name and no lasting key |
| The same with recordings, who later steals the host's key or the secret | read the first message of each connection: the list of ciphers and, by lasting keys, which device it was | read anything said after it: that needs the throwaway keys, and they are gone |
| A stranger who can reach the host's port | learn that a KytyLink host listens there and by which ways it lets in, use its time (below) | get a single byte of an answer, unless he has recorded a first message (below) |
| Somebody in between, who can change or hold back packets | cut the connection, or not let it come about | read, change, repeat or leave out a message unnoticed, make the two use a weaker cipher or another version |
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
Pairing itself, the short code on the screen, does not exist yet.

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
  that removes it (`ControlWay::Device` says who it is).

**After that**, and already in message 3, each message is: size (2 bytes, in the clear), then encrypted one byte that says what it is (0 a message, 1 the last
one, 2 keys for datagrams, 3 "I am here") and up to 4,096 bytes. It is always ChaCha20-Poly1305, with one key for each direction. The nonce counts the
messages and is not sent, so one that is repeated, swapped or missing cannot be opened, and the connection ends. After each message its key is replaced by
one that follows from it (Noise's Rekey), from which there is no way back. A connection that was cut has no last message. Greetings, which hold the device's
name, are filled up to 512 bytes, so that their size does not tell its length.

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

A device's lasting key and the list of paired devices are small text files that only the user can read: on Linux by their mode (0600; one that others could
read or change is refused), on Windows by the rights of the user's profile, in which they have to be. They are not encrypted. A key is never overwritten by
a new one, and a list with a damaged line lets nobody in. The curve would take a public key in more than one spelling; the list takes only the usual one, so
that a device is on it once, and gone when it is removed.

Keys are wiped when they are no longer needed, compared in constant time, and never written to a log. In a build with optimisation they are wiped from the stack
too, after each step of the handshake and each time that keys for datagrams are made.
Points on the curve that would give a result that anybody can foresee are refused. The specification lets an implementation go on with zeros or stop, and
advises against stopping because implementations then differ, not because it is weaker; libsodium reports such points, and here the connection ends.
