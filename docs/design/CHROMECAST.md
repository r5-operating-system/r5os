<!--
SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
SPDX-License-Identifier: MIT
-->

# Play on a Chromecast

Status: A is written, 30 Dec 2026. It has not run in R5 yet, and no device on any network was contacted. "A as written" says where it differs from the plan. What the owner chose: "What the owner decided".

The wish of the owner: send something from R5 to a Chromecast. R5 is the sender, never the receiver.

**Mockup:** `docs/design/chromecast-mockup/index.html`. Open it in a browser. The buttons at the top choose the case, the theme (R5, R5 Modern), light or dark, and glass or no graphics card.

## In short

- **Do A first:** a film, song or picture that the TV can play as it is, with play, pause, seek, volume and stop. About three AI sessions, and a test with a real device.
- It starts in MediaPlayer. A button next to the controls opens the window "Play on". While the TV plays, the same controls work the TV.
- One Deskbar item for AirPlay and the TV together.
- The code is our own, MIT. The message format comes from Open Screen (BSD-3-Clause).
- Google's terms leave a doubt, about the name, the icon and a sender without its SDK. See "Google's terms and names".

## How casting works

| Step | What happens | Source |
|---|---|---|
| Find | The device answers on mDNS as `_googlecast._tcp.local`. Its TXT record has `id`, `fn` (the name that people gave it), `md` (model), `ca` (what it can do; bit 0 is a picture, bit 2 is sound) and `st` (busy or not) | Open Screen, `cast/common/public/receiver_info.h` |
| Connect | TLS to the address and port of the answer. pychromecast uses port 8009 when it has no other | pychromecast, `socket_client.py` |
| Talk | Each message is a length of 4 bytes, most significant first, and a `CastMessage` in protobuf, of 65,536 bytes at most. Inside is a line of JSON | Open Screen, `message_framer.cc`, `cast_channel.proto` |
| Channels | `tp.connection` (CONNECT, CLOSE), `tp.heartbeat` (PING, PONG), `receiver` (LAUNCH, STOP, GET_STATUS, the volume of the device) and `media` (LOAD, PLAY, PAUSE, SEEK, STOP). All start with `urn:x-cast:com.google.cast.` | Open Screen, `message_util.h`; Google, "Media Playback Messages" |
| Stay connected | We have to answer PING with PONG. Many devices close the connection otherwise | Open Screen, `streaming_session_protocol.md`, "Keep Alive" |
| Start | LAUNCH of Google's Default Media Receiver. It needs no registration | Google, "Registration" |
| Play | LOAD carries an address and a MIME type. **The device then fetches the file itself, over HTTP, from R5** | Google, "Media Playback Messages"; catt, `http_server.py` |
| Know where it is | `MEDIA_STATUS`: playing, paused, loading or idle, the time, and why it stopped: finished, cancelled, or an error | Google, "Media Playback Messages" |

The number of the Default Media Receiver, `CC1AD845`, comes from pychromecast (`config.py`). I did not find it on a page of Google. Google says it is a constant, without naming it on the pages that were read.

### What it plays

From Google's page "Supported Media":

- **Files:** MP4, WebM, MP2T, MP3, OGG and WAV. Matroska (`.mkv`) and AVI are not on the list.
- **Video:** H.264 on every model with a picture that the page names. H.265 on Ultra, "with Google TV" and Google TV Streamer. VP9 on those and the Nest Hubs. VP8 up to and including Ultra. AV1 only on Google TV Streamer.
- **Sound:** AAC, MP3, Opus, Vorbis, FLAC and WAV. AC-3 and E-AC-3 only when the TV or the receiver behind it takes them.
- **Pictures:** JPEG, PNG, GIF, BMP, WebP. Shown at 1280 x 720 at most.
- **Subtitles:** WebVTT and TTML, from a server that sends CORS headers. MediaPlayer reads SRT.

The Default Media Receiver may play less than this page says: Google writes that some kinds need the Web Receiver SDK. Only a test shows which.

## What R5 has

| Piece | In R5 today | Missing |
|---|---|---|
| Find devices | `r5_mdns_browse()` and `r5_mdns_txt_value()` (`distro/zeroconf/r5_mdns.h`). Printers, AirPlay and Settings › Discovery use them | Nothing for A. It finds IPv4 addresses only, and it waits for its whole time: call it from a thread |
| TLS | `BSecureSocket` (Network Kit), with `CertificateVerificationFailed()` to accept a certificate that the device made itself. The printers do this (`IppTls.cpp`) | Nothing |
| JSON | `BJson::Parse()` and `BJsonTextWriter` (private, `headers/private/shared`) | Nothing |
| Protobuf | None: `distro`, `scripts` and `docs` do not name it. The message has seven fields that we need | About 150 lines of our own: write and read `CastMessage`, with a limit on every length |
| HTTP server for one file | None that fits. `distro/online/SignInRequest.cpp` has a very small one, for the sign-in of the browser, on this computer only. `distro/airplay/AirPlayRequest.cpp` reads a request with limits on size and time, and has a test | A server for one file with byte ranges. Take the limits of `AirPlayRequest`; see "Safety" |
| Who plays and controls | AirPlay: `airplay_server`, one for each person, started by Login | `cast_server`: the connection and the file server. It starts when someone plays on a TV and quits when that ends |
| A call for programs | None | `BCastKit::BCastRequest` in `libr5media.so`, in the shape of `BSignInRequest` and `BAdminRequest`: give it files, `Go()` shows "Play on" |
| Player controls | `ControllerView` and `TransportControlGroup` in MediaPlayer (seek, play, stop, skip, mute, volume) | One more button. While the TV plays, `Controller` sends what is pressed to `cast_server` |
| List of devices | `BListView`. Settings › Discovery has a row with a name and a detail (`DeviceItem`), private to that page | The same row in `libr5ui`, used by both |
| Main button, notes | `BAccentButton`, `BNote` with `B_NOTE_ERROR` | `BNote` holds text only; the two buttons stand beside it |
| Glass | `set_window_glass()`, `BChromeView`, `BChromeMenuBar` | MediaPlayer does not use them yet |
| Keep awake | `BPowerKit::BPowerHold` with `B_HOLD_SYSTEM_AWAKE`: the screen may go off, the computer stays awake | Nothing |
| Symbol | `R5_GLYPH_AIRPLAY`, for the button and the Deskbar item (owner, 30 Dec 2026) | A plain screen on a foot, for a TV in the list. New number at the end of `enum r5_glyph` |
| The pebble on the TV | `r5_pebble_bitmap()` (`R5Pebble.h`) and the PNG translator | Nothing |
| Pictures | ShowImage | A menu item "Play on…" |
| Which kinds a file has | `BMediaFile`, `BMediaTrack::GetCodecInfo()` | A table with what each model plays. The profile and level of H.264 are not looked up yet; when R5 does not know, it tries, and shows the answer of the TV |

### AirPlay and this

They are not the same thing. AirPlay sends **the sound of the whole computer** to a speaker (`AirPlaySender` records the mixer). Casting sends **one file**, and the TV plays it.

What a person looks for is the same: "play it over there". So:

- **The Deskbar gets one item for both.** It takes the place of the AirPlay item. At the top is what the TV plays, with Pause and Stop. Below it are the AirPlay speakers for the sound of the computer.
- **The window "Play on"** shows what can play this file: this computer and the Cast devices. No AirPlay speakers, because they would get every sound of the computer and not the file.
- **Settings › Discovery** gets one more kind of device in its list.

Today the AirPlay item searches for 0.9 seconds in `MouseDown()`, before its menu opens (`AirPlayDeskbar.cpp`), and that is in the Deskbar itself. With two kinds of devices that would double. The new item searches in a thread and keeps what it found.

## Plan

| | What | Work | Needs |
|---|---|---|---|
| **A** | A film, song or picture that the TV can play as it is | About 3 sessions: the engine with host tests; MediaPlayer, "Play on" and the Deskbar; ShowImage and what the test with a device shows | A real device |
| **B1** | A file whose video is fine, in the wrong wrapper: `.mkv` with H.264, or with AC-3 sound | About 2 sessions. The video is copied, not converted. Sound becomes AAC, which R5 can already make | A works |
| **B2** | A film whose video the TV does not know | 2 to 3 sessions | An encoder for H.264 or VP8 |
| **C** | The whole desktop on the TV | 5 to 8 sessions, the least certain number here | An encoder, Cast Streaming, and a picture of the desktop many times a second |

The numbers are sessions of work, not days. Waiting for a build and for a test comes on top.

**B1 covers more than it seems.** The two gaps in the list above, Matroska and AC-3, are about the wrapper and the sound, not the video. How many of the owner's own files that is, was not looked up.

**B2 and C need an encoder that R5 does not have.** The FFmpeg add-on saves MPEG-4, MPEG-1, MPEG-2, Theora, DV and MJPEG (`docs/FFMPEG.md`), and none of those is on Google's list. Mesa is built without video encoders (`docs/design/VIDEO-DECODE.md`). libvpx (BSD) can make VP8 and was left out of our FFmpeg on purpose. An encoder is a decision of its own, with a licence report.

**C is another protocol:** RTP over UDP, with its own encryption, after an OFFER and an ANSWER. It is open, in Open Screen. The device says which kinds it takes; the library knows H.264, VP8, HEVC, VP9 and AV1, with AAC or Opus.

**Recommendation: A, then B1.** Decide about B2 and C after that, together, because they need the same encoder.

### A as written

| Part | Where |
|---|---|
| The messages, the file server, the connection, the service | `distro/cast` (`CastMessage`, `CastFileServer`, `CastSession`, `CastServer`) |
| The Cast Kit and the window "Play on" | `distro/media/lib` (`CastKit`, `CastRequest`), `docs/LIBR5.md`, "Cast Kit" |
| MediaPlayer | The button, "Playing on" and the red note: `interface/PlayOn`. `Controller` works the TV, so the buttons, keys, menus and scripts all do |
| The Deskbar item for AirPlay and the TV | `distro/airplay/AirPlayDeskbar.cpp` |
| ShowImage | "Play on…" in the File menu |
| Settings › Discovery | One more kind of device in the list |
| The made-up TV for the test in QEMU | `scripts/cast-test-receiver.py` |

Where it differs from the plan:

- The list of devices is a `BSummaryListView` with a new row of one line. Settings › Discovery keeps its own row.
- The Deskbar item searches for AirPlay speakers in a thread and adds them to the open menu. It does not search for TVs: it shows what plays, and "Play on" in a program chooses.
- A device that the network does not show can be written in `~/config/settings/r5_cast_devices`, for the test and for a network that keeps mDNS out.
- A picture that a phone or the remote stops, or another program that takes the TV, brings no alert in ShowImage.
- When another window plays something else on the TV, MediaPlayer says "Something else plays on %device% now".

### What A leaves out

Playlists on the TV, subtitles, speaker groups, "Play on…" in Tracker's menu, joining something that a phone started, and Internet addresses such as YouTube or Netflix. Those services have receivers of their own, and R5 cannot start them with a file. The issues: files in another wrapper [#6547](https://github.com/r5-operating-system/r5os/issues/6547), other video and the desktop [#6548](https://github.com/r5-operating-system/r5os/issues/6548), Tracker [#6549](https://github.com/r5-operating-system/r5os/issues/6549).

## How A works

1. The person presses the button in MediaPlayer. "Play on" opens and searches while it is open. The list fills as answers come.
2. They choose a device and press Play. MediaPlayer pauses, and gives `cast_server` the file and the place in it.
3. `cast_server` opens the file as the person, starts the file server, connects and sends LAUNCH. It shows the pebble first (below), then sends LOAD with the film and that place.
4. MediaPlayer shows "Playing on Living room TV" where the film was. Its controls send PLAY, PAUSE, SEEK and STOP. The volume slider is the volume of the device.
5. "This computer" in "Play on" brings the film back, at the same place.
6. Stop, the end of the film, or Log out ends it: STOP to the device, file server closed, `cast_server` quits.

**First the pebble (owner, 30 Dec 2026).** Before the first film, the TV shows the R5 pebble, without text, on a dark background. It is an ordinary picture: a PNG of 1280 x 720 that R5 makes with `r5_pebble_bitmap()`, sent with a LOAD of its own. About two seconds later the LOAD of the film follows.

- Once for each connection. Not between songs or pictures, and not after seek.
- The film starts about two seconds later because of it. If the picture does not come up, R5 goes on with the film.
- The receiver of Google decides how one picture changes into the next, and may show its own loading screen first and in between. R5 cannot make it fade. What the TCL and the Metz show has to come from the test.
- The file server then hands out two things: this picture and the film, each with a random part of its own.
- The other way is a receiver of our own at Google ("Styled Media Receiver"), with our logo while it starts and waits. It needs an account at Google (5 dollars, once), a style sheet on r5os.org, and a yes to the SDK terms. Those forbid casting without the SDK (3.4.2), which is what R5 does. So: not now.

**The TV goes away.** No answer for some seconds, or the connection closes. MediaPlayer keeps the last known time, and offers Try again and Play here. The number of seconds has to come from the test.

**Someone else takes the TV.** The device says so in its status. R5 stops without a fight, and says that something else is playing.

**The TV cannot play the file.** R5 looks before it sends when it can know. Otherwise the device answers `LOAD_FAILED`, and R5 shows the same sentence.

## Safety

The TV fetches the file from R5, so R5 opens a port on the home network while it plays. This is what bounds it:

| Question | Answer |
|---|---|
| As whom does it run | The signed-in person, never root. It starts from their session |
| What it hands out | One file that is already open, and the picture with the pebble. There is no path in the address, so no other file can be asked for |
| Who can fetch it | Only the address of the chosen device. Others are closed before anything is read. The address also has a random part of 128 bits, new for each film |
| Where it listens | On the one network address that reaches the TV, not on all. The system chooses the port |
| What it accepts | GET and HEAD, with a byte range. No writing, no list of files |
| Limits | At most 8 connections and 10 seconds for a request, as in the AirPlay receiver, and 8 KB for a request |
| How long | From Play until Stop, the end, Log out, or the TV has been gone for a while |

What stays open, and has to be known:

- **The film goes over the network without encryption.** Someone on the same network who can listen in can see it, and could pretend to be the address of the TV. The random part does not help against listening in. On your own network that is what other senders do as well (catt, `http_server.py`).
- **R5 cannot prove that a device is a real Chromecast.** Its certificate is its own. Open Screen has a check with Google's root certificate (`cast_auth_util.cc`); pychromecast does no check (`CERT_NONE`). For A the proposal is no check: the person chose the device by name. A fake device would get the file that the person sent to it, and nothing else.
- **Everything that comes from the network is untrusted:** the mDNS answers, the protobuf, the JSON and the HTTP request. Each has a limit, and the host tests feed it broken data. A name from the network is shown as text and never used as a path.
- **The firewall of the roadmap ([#4510](https://github.com/r5-operating-system/r5os/issues/4510))** will close incoming connections. Casting then needs an exception while it plays.
- **R5 keeps no list** of what was played where.

## Licences and sources

| Project | SPDX | Copyright | What we take |
|---|---|---|---|
| [Open Screen](https://chromium.googlesource.com/openscreen/), commit `7113726c` | BSD-3-Clause (`LICENSE` read) | 2018 and 2019 The Chromium Authors | `cast_channel.proto`: the seven fields and their numbers. No other code |
| [pychromecast](https://github.com/home-assistant-libs/pychromecast), commit `2bd3b8d8` | MIT (`LICENSE` read) | 2013 Paulus Schoutsen | Read to learn the order of the messages. No code |
| [catt](https://github.com/skorokithakis/catt), commit `73529dde` | BSD-2-Clause (`LICENSE` read) | 2016 Stavros Korokithakis | Read to learn what a device asks from the file server. No code |
| [Google's Cast pages](https://developers.google.com/cast/docs/media/messages) | A public web page | Google LLC | The names in the JSON messages |

Our own code is MIT. We write the reader and writer of `CastMessage` ourselves, so R5 needs no protobuf library. Open Screen has its entry in `THIRD_PARTY_NOTICES.md` and `docs/LICENSING.md`, with the commit trailers `Ported-from:` and `Ported-from-license:`. Google's SDK is not used: it exists for Android, iOS and the web.

Using all of Open Screen was looked at. It is the right base for C. For A it brings a build system and libraries for one small message.

## Google's terms and names

This is what the pages say on 30 Dec 2026, and what is not clear. It is not legal advice, and the choice is the owner's.

**A sender without the SDK.** The [Cast SDK terms](https://developers.google.com/cast/docs/terms) bind who uses the SDK. They forbid, with the SDK, to "build functionality equivalent to the APIs" (3.2) and to make a way to cast "without incorporating the Google Cast SDK" (3.4.2).

- R5 does not use the SDK. The terms do not say what holds for a program that never had it.
- **Doubt 1:** the page with the media messages points to the same terms. Whether reading it binds us is not clear.
- **Doubt 2:** Open Screen calls the documentation of playing a file ("flinging") closed source. The messages themselves are on Google's public page.
- For comparison: pychromecast and catt are public, and do the same without the SDK. That shows that it is done. It does not show that Google allows it.

**The names.** "Chromecast" is on Google's [trademark list](https://about.google/brand-resource-center/trademark-list/). Its [guidance](https://about.google/brand-resource-center/guidance/) allows a product name in plain text to inform people. It forbids a Google name in a product name, and anything that suggests that Google supports it. "Google Cast-enabled" and the badge are for programs that follow the SDK terms, so R5 does not use them.

**The icon.** The Cast button is not for R5 as it is built here. The terms describe it as the button of a program with the SDK (5.1.1), and Google keeps every right to its brand features that it does not give away in them (5.3). No page was found that gives the icon to a program without the SDK. Asking Google is possible, and is up to the owner.

**The owner chose the symbol of the AirPlay item (30 Dec 2026).** Doubt 3: that symbol, a screen with a triangle, looks like Apple's icon for AirPlay video. [Apple's guidelines](https://developer.apple.com/design/human-interface-guidelines/airplay) say not to use the AirPlay icon in custom buttons, and to use it only where nothing can be pressed. That already touches the Deskbar item of today. The guidelines are written for people who make apps for Apple's systems; what they mean for R5 was not looked up. A symbol of our own would take the doubt away in both places.

**Proposal:** the function is called "Play on". "Chromecast" is only used where it is the model of a device, and once in What's new and the help: "works with Chromecast". `THIRD_PARTY_NOTICES.md` gets the line "Chromecast and Google Cast are trademarks of Google LLC."

## The look

- Size: the player in the mockup is 720 x 560 and "Play on" is 380 x 316, both with the tab, at font size 12. All sizes come from the font.
- **With glass** (a graphics card, and glass turned on): "Play on", the menu bar and the controls of MediaPlayer, the menu and the Deskbar let the background through. The list, the film and the red note do not.
- **Without a graphics card:** the plain panel of the theme, no blur. In Safe mode there is no shadow either. Everything stays in the same place.
- **Corners:** square under R5, round under R5 Modern. The picture on the mockup's Deskbar is only there to show the menu.
- MediaPlayer has no glass today. That is part of the work on its window.

Texts, also for the translators: "Play on", "Choose where to play this film.", "Searching…", "No devices found", "Turn on the TV, and connect it to the same network as this computer.", "Playing on %device%", "%device% can't be reached", "The film stopped at %time%.", "Try again", "Play here", "%device% can't play this file", "Choose another device", "Sound only".

## Test plan

**On a PC, no device** (`scripts/quality/host-tests.py`):

- `CastMessage`: write and read back, and compare with bytes that Open Screen's own definition gives.
- Broken input: too long, cut off, wrong types, deep JSON, text that is not UTF-8. A fuzz run of 60 seconds.
- The file server: whole file, a range, the last byte, past the end, two ranges, another address, a wrong random part, a slow client, too many clients.
- A made-up receiver on the PC: it answers LAUNCH and LOAD, fetches the file, plays "time", refuses a file, and disappears in the middle.

**In QEMU:** the windows in both themes, light and dark, with and without glass, against the made-up receiver. QEMU's own network cannot find a device: it has no multicast.

**With a real device** (the owner, on R5, after a yes), on the TCL and on the Metz:

1. Every TV is in the list within a few seconds, with its own name, and the film goes to the one that was chosen. First the pebble, then the film: how long, and what the TV shows in between.
2. An MP4 with H.264, one with H.265, an MP3 and a JPEG.
3. Pause, seek forward and back, volume, stop.
4. Play on the TV from the middle, and bring it back.
5. Unplug the device while it plays.
6. Start something from a phone while R5 plays.
7. An `.mkv`: R5 says that the TV can't play it.
8. Lock the screen, and log out.

## Not looked up yet

- What the owner's TVs play: Google TVs of TCL and Metz (owner, 30 Dec 2026). Google's page lists its own devices and no TVs of other makers, so H.265, VP9 and AV1 have to be tried on both. The models are not known yet.
- What a device asks from the file server exactly: ranges, HEAD, how many connections. Google has no page about it; catt answers ranges.
- Whether a speaker group fetches from one address. If not, the rule "only the chosen device" is too narrow for groups.
- How long a device keeps a paused film.
- Networks that keep devices apart (guest Wi-Fi). R5 then finds nothing. The text in the window has to help there.

## What the owner decided

30 Dec 2026:

1. **Where it starts:** a button in MediaPlayer that opens the window "Play on", and one Deskbar item "Play on" for AirPlay and the TV together. No program of its own in the Applications menu.
2. **When the screen is locked:** the film on the TV plays on, until Stop or Log out.
3. **The name:** "Play on", with "Chromecast" only as the model of a device. The symbol is the one of the AirPlay item.
4. **The devices:** Google TVs of TCL and Metz. R5 contacts them only after a yes.
5. **On the TV:** first the pebble, without text, then the film.
6. **Build A:** yes, without Google's SDK. The doubts under "Google's terms and names" are known.
