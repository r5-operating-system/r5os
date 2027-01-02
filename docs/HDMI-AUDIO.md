# HDMI and DisplayPort audio

Issues: [#4665](https://github.com/r5-operating-system/r5os/issues/4665) and, for Intel, [#6461](https://github.com/r5-operating-system/r5os/issues/6461). Nobody has heard this on a real screen yet. The card with what has to be heard is at the end.

## What a person sees

A screen that takes sound is an output of its own in Media, with the name that the screen gives itself. It is there while the cable is in. "HD Audio", the speakers and the headphones, stays the default. Somebody who chooses the screen gets it back when it is plugged in again, and gets "HD Audio" while it is away. Both can play at the same time.

It is stereo, at 44.1 or 48 kHz, with 16, 20 or 24 bits, whatever the screen takes.

## Three parts

| Part | What it knows |
|---|---|
| Graphics driver | Which screen is plugged in, whether it has a picture, what sound it takes (its ELD), and the power of the card's sound part. For Intel: `i915`, `linux-layer/i915_screen/r5_i915_sound.c` and `gpu-driver/IntelSound.cpp` |
| Module `generic/display_audio/v1` | Nothing. It lets the other two find each other, in any order. `DisplayAudio.h` |
| HD Audio driver | The codec, the streams and the devices. `hda/r5_hda_display.cpp` |

The module knows no maker. AMD's driver can register the same way; its codec then needs a part in `r5_hda_display.cpp`, next to Intel's.

## The contract (`DisplayAudio.h`)

For a graphics driver:

- `register_card()` when its screens work, `unregister_card()` before they stop. Outputs are numbered from 0 and keep their number.
- `output_changed()` after each change: a cable in or out, a picture on or off. Locks of its own may be held. It waits for nothing.
- `card_sleeps()` before the card loses its power, `card_wakes()` after. When `card_sleeps()` returns, no sound driver uses the card and all power was given back.
- Its hooks may sleep. `get_output()` and `put_power()` can come at any time, the others only while the card is awake.
- `changes` in `display_audio_output` goes up each time the sound of an output goes on or off. That shows a picture that was away for a moment, when nobody looked in between.

For a sound driver:

- `register_sound()`, then `get_next_card()` from -1. `changed` comes for a card that is new, too.
- `changed` must not wait: it only wakes a thread. That thread asks for everything again with `get_output()`.
- Power is counted. Hold it only while something plays.
- In `card_sleeps` the sound driver stops and gives back its power.

An interface that shipped does not change: a new call goes at the end, and each structure starts with its size.

## In the HD Audio driver

- Intel's codec for screens (maker `8086`) is not read as an ordinary codec. When it is alone on its controller and no graphics driver tells about its screens, it is used as before: one output called "HDMI".
- A thread compares what the card says with what was there (`r5_hda_screens.h`) and publishes or takes away `audio/hmulti/hda/screen/<n>`. A number is not used twice, because Media keeps the device of a screen that is gone open.
- A screen without a picture, for example while the resolution changes, keeps its device. What plays stops, and goes on when the picture is back. A program that waits for a buffer does not hang: it gets `B_DEV_NOT_READY` and asks again.
- The codec loses its settings without power, so each start sends all of them: power, all pins shown (command 781h), connection, format, two channels, stream, infoframe, channel order, digital converter on, pin on. Then the card hears the rate, and the stream runs. The sequence is that of Intel's manual for the Broadwell graphics, volume 11, and of the HD Audio specification. Linux's HD Audio code is GPL and was not opened.
- The controller is set up by the first device that is opened, and stopped by the last. The speakers use stream 1, the microphone 2, screens 3 and up.
- Before the computer sleeps, what plays on a screen stops. It does not matter which of the two drivers sleeps or wakes first.
- An update of the driver is for the next start of the computer (`r5_driver_stays`).

## What the log says

`grep "hda: screens"` in the syslog:

- Once for each codec: each converter and pin with its node and capabilities, and the command 781h: to which node, and the value before and after.
- Each time a screen starts to play: for each pin what the codec sees there, and then the output of the card with the pin, converter, stream, rate and format it got.
- A screen that came or went.

Which pin belongs to which output is known only for a codec with the pins 5, 6 and 7 of Intel's manual: they are the ports B, C and D. On any other codec, and when the two do not agree, the pin is one where the codec sees a screen. With one screen that is always right. With two on a newer card it goes by their order, which is a guess, and the log says "is a guess". A pin without a screen is not used while another has one.

A screen that does not start is tried ten times in half a minute, and again when something about it changes.

## Limits

- Stereo only. Surround sound is a part of #4665.
- No sound for a screen behind a dock or a hub of DisplayPort, or on its fastest link ([#6796](https://github.com/r5-operating-system/r5os/issues/6796)). The log has a line for it.
- AMD's cards do not register with the module yet.
- With two screens with sound on Intel graphics from Tiger Lake on, the sound can come from the other screen, until the order of their pins is known.
- Haswell and Broadwell are off in R5. Their separate sound controller also needs the clock of the card (`get_cdclk_freq`), which nothing asks for yet.

## Names and formats of ordinary codecs

An HDMI pin with no device type was labeled `HDMI <NULL>`. The output is named `HDMI`, a digital-other input `HDMI in`, and any other pin without a known type `Output`.

Analog converters choose the sample format. An HDMI converter is added to that stream only when it supports the same format. A codec with only a digital converter uses that converter's own format. The digital converter is enabled with DigEn; the PCM format stays on the converter-format register.

## Test

`scripts/test-hda-screens.sh` runs on a PC: the ELD, the channel order, the infoframe, screens that come and go while they play, the choice of pin and converter, and the real module with a card that sleeps while another thread plays. `CORE=i915_screen scripts/test-linux-i915.sh` asks i915's sound part on a made-up card. VirtualBox and QEMU have no codec for screens.

On a computer with Intel graphics and a screen with speakers:

1. **Name.** Start without the cable. Plug the screen in. Media, Audio output, shows it by its own name, and "HD Audio" is still chosen.
2. **Sound.** Choose the screen and play music. It comes from the screen, left and right on the right side, without clicks, for two minutes.
3. **Unplug.** Pull the cable while it plays. The music goes on from the speakers. Plug it in again: it comes back to the screen.
4. **Resolution.** Change the resolution of the screen while it plays. The sound stops for a moment and comes back.
5. **Sleep.** Let the computer sleep while it plays, and wake it. The sound comes back.
6. Keep the syslog, also when nothing was heard.
