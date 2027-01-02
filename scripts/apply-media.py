#!/usr/bin/env python3
"""Copy R5OS media-stack fixes into the Haiku tree.

The files under distro/media/ keep their Haiku MIT headers. They replace the
same path in the Haiku tree. A missing source file fails the apply.
"""
from __future__ import annotations

import pathlib
import shutil
import sys

FILES = (
    "src/kits/media/TimeSource.cpp",
    "src/kits/media/MediaAddOn.cpp",
    "src/kits/media/MediaNode.cpp",
    # R5: the sender of a node message (root services audit R16)
    "src/kits/media/Controllable.cpp",
    "src/kits/media/BufferProducer.cpp",
    "src/kits/media/BufferConsumer.cpp",
    # R5: the sound goes on where it was after a sleep (#5942)
    "src/kits/media/SoundPlayNode.cpp",
    "headers/private/media/R5MediaSender.h",
    # R5: a person's own VST plug-ins in the list (issue #5157)
    "headers/private/media/R5VSTPlugins.h",
    "headers/private/media/ServerInterface.h",
    "src/kits/media/MediaRoster.cpp",
    "src/servers/media/NodeManager.cpp",
    "src/servers/media/NodeManager.h",
    "src/add-ons/media/media-add-ons/vst_host/Jamfile",
    "src/kits/media/DefaultMediaTheme.cpp",
    "src/kits/media/MediaFormats.cpp",
    "src/servers/media/NotificationManager.cpp",
    "src/servers/media/media_server.cpp",
    "src/servers/media/DefaultManager.cpp",
    "src/servers/media/DefaultManager.h",
    "src/servers/media/Equalizer.cpp",
    "src/servers/media/Equalizer.h",
    "src/servers/media/VideoDecoders.cpp",
    "src/servers/media/VideoDecoders.h",
    # R5: links libr5admin.so (root services audit R10)
    "src/servers/media/Jamfile",
    "src/servers/media_addon/Jamfile",
    # R5: the icons (docs/ICONS.md, "The servers and daemons")
    "src/servers/media/media_server.rdef",
    "src/servers/media_addon/media_addon_server.rdef",
    "src/servers/midi/midi_server.rdef",
    "src/servers/media_addon/MediaAddonServer.cpp",
    "src/servers/media_addon/MediaFilePlayer.cpp",
    "src/servers/media_addon/MediaFilePlayer.h",
    # R5: a saved file has its end (#6276)
    "headers/private/media/EncoderPlugin.h",
    "src/kits/media/EncoderPlugin.cpp",
    "src/kits/media/MediaFile.cpp",
    "src/kits/media/MediaTrack.cpp",
    "src/kits/media/PluginManager.cpp",
    "src/kits/media/experimental/AdapterIO.cpp",
    "headers/private/media/PluginManager.h",
    "headers/private/media/DecoderPicture.h",
    # R5: the end and the start of a track, and a track without a format
    # (#6295, #6296)
    "src/add-ons/media/plugins/ffmpeg/AVCodecDecoder.cpp",
    "src/add-ons/media/plugins/ffmpeg/AVCodecDecoder.h",
    # R5: video on the graphics card, off by default
    "src/add-ons/media/plugins/ffmpeg/HardwareVideo.cpp",
    "src/add-ons/media/plugins/ffmpeg/HardwareVideo.h",
    "src/add-ons/media/plugins/ffmpeg/VideoCheck.cpp",
    "src/add-ons/media/plugins/ffmpeg/VideoCheck.h",
    "src/add-ons/media/plugins/ffmpeg/VideoCheckFilms.h",
    "src/add-ons/media/plugins/ffmpeg/VideoChecksum.cpp",
    "src/add-ons/media/plugins/ffmpeg/DecodedPicture.cpp",
    "src/add-ons/media/plugins/ffmpeg/DecodedPicture.h",
    # R5: HDR films on an ordinary screen
    "src/add-ons/media/plugins/ffmpeg/AVFormatReader.cpp",
    "src/add-ons/media/plugins/http_streamer/HTTPMediaIO.cpp",
    "src/add-ons/media/plugins/ffmpeg/HDRColors.cpp",
    "src/add-ons/media/plugins/ffmpeg/HDRColors.h",
    "src/add-ons/media/plugins/ffmpeg/HDRPicture.cpp",
    "src/add-ons/media/plugins/ffmpeg/HDRPicture.h",
    "src/add-ons/media/plugins/ffmpeg/PacketColors.h",
    "src/add-ons/media/plugins/ffmpeg/Jamfile",
    # R5: builds with FFmpeg 8.1 and with FFmpeg 6 (docs/FFMPEG.md)
    "src/add-ons/media/plugins/ffmpeg/AVCodecEncoder.cpp",
    "src/add-ons/media/plugins/ffmpeg/AVCodecEncoder.h",
    "src/add-ons/media/plugins/ffmpeg/AVFormatWriter.cpp",
    "src/add-ons/media/plugins/ffmpeg/AVFormatWriter.h",
    "src/add-ons/media/plugins/ffmpeg/VideoColors.h",
    "src/add-ons/media/media-add-ons/mixer/AudioMixer.cpp",
    "src/add-ons/media/media-add-ons/mixer/Interpolate.cpp",
    "src/add-ons/media/media-add-ons/mixer/Interpolate.h",
    "src/add-ons/media/media-add-ons/mixer/MixerCore.cpp",
    "src/add-ons/media/media-add-ons/mixer/MixerCore.h",
    "src/add-ons/media/media-add-ons/mixer/MixerClock.h",
    "src/add-ons/media/media-add-ons/mixer/MixerInput.cpp",
    "src/add-ons/media/media-add-ons/mixer/MixerInput.h",
    "src/add-ons/media/media-add-ons/mixer/MixerSettings.cpp",
    "src/add-ons/media/media-add-ons/mixer/Jamfile",
    "src/add-ons/media/media-add-ons/mixer/VirtualSurround.cpp",
    "src/add-ons/media/media-add-ons/mixer/VirtualSurround.h",
    # R5: the video window node runs in the team that asks for it
    "src/add-ons/media/media-add-ons/videowindow/VideoAddOn.cpp",
    # R5: VST plug-ins load in the person's program, never as uid 0 (R16d)
    "src/add-ons/media/media-add-ons/vst_host/VSTAddOn.cpp",
    "src/add-ons/media/media-add-ons/vst_host/VSTAddOn.h",
    "src/add-ons/media/media-add-ons/multi_audio/MultiAudioAddOn.cpp",
    "src/add-ons/media/media-add-ons/multi_audio/MultiAudioAddOn.h",
    "src/add-ons/media/media-add-ons/multi_audio/Jamfile",
    "src/add-ons/media/media-add-ons/multi_audio/MultiAudioDevice.h",
    "src/add-ons/media/media-add-ons/multi_audio/MultiAudioDevice.cpp",
    "src/add-ons/media/media-add-ons/multi_audio/MultiAudioNode.cpp",
    "src/add-ons/media/media-add-ons/multi_audio/Resampler.cpp",
    # R5: the time goes on when a device starts again (#5942)
    "src/add-ons/media/media-add-ons/multi_audio/TimeComputer.cpp",
    "src/add-ons/media/media-add-ons/multi_audio/TimeComputer.h",
    "src/add-ons/kernel/drivers/audio/usb/Stream.cpp",
    "src/add-ons/kernel/drivers/audio/usb/Stream.h",
    "src/add-ons/kernel/drivers/audio/usb/UsbAudioFormat.h",
    "src/add-ons/kernel/drivers/audio/usb/usb_audio_packets.h",
    "src/add-ons/kernel/drivers/audio/usb/AudioControlInterface.cpp",
    "src/add-ons/kernel/drivers/audio/usb/AudioControlInterface.h",
    "src/add-ons/kernel/drivers/audio/usb/AudioStreamingInterface.cpp",
    "src/add-ons/kernel/drivers/audio/usb/AudioStreamingInterface.h",
    "src/add-ons/kernel/drivers/audio/usb/Device.cpp",
    "src/add-ons/kernel/drivers/audio/usb/Device.h",
    # R5: a device that comes back after a sleep (#5942)
    "src/add-ons/kernel/drivers/audio/usb/Driver.cpp",
    "src/add-ons/kernel/drivers/audio/hda/hda_codec.cpp",
    "src/add-ons/kernel/drivers/audio/hda/hda_codec_defs.h",
    "src/add-ons/kernel/drivers/audio/hda/hda_controller.cpp",
    "src/add-ons/kernel/drivers/audio/hda/hda_multi_audio.cpp",
    # R5: device addresses from the DMA layer (IOMMU round 3)
    "src/add-ons/kernel/drivers/audio/hda/driver.h",
    # R5: sleep and wake (#5942)
    "src/add-ons/kernel/drivers/audio/hda/driver.cpp",
    "src/add-ons/kernel/drivers/audio/hda/device.cpp",
    "src/add-ons/kernel/drivers/audio/hda/r5_hda_settings.h",
    "src/add-ons/kernel/drivers/audio/hda/r5_hda_commands.h",
    "src/add-ons/kernel/drivers/audio/hda/Jamfile",
    "src/add-ons/kernel/drivers/audio/hda/r5_hda_display.cpp",
    "src/add-ons/kernel/drivers/audio/hda/r5_hda_display.h",
    "src/add-ons/kernel/drivers/audio/hda/r5_hda_eld.h",
    "src/add-ons/kernel/drivers/audio/hda/r5_hda_screens.h",
    "headers/os/drivers/DisplayAudio.h",
    "src/add-ons/kernel/generic/display_audio/Jamfile",
    "src/add-ons/kernel/generic/display_audio/display_audio.cpp",
    "headers/os/drivers/AudioAmp.h",
    "src/add-ons/kernel/generic/audio_amp/Jamfile",
    "src/add-ons/kernel/generic/audio_amp/audio_amp.cpp",
    "src/add-ons/kernel/drivers/audio/cs35l41/Jamfile",
    "src/add-ons/kernel/drivers/audio/cs35l41/Amplifier.cpp",
    "src/add-ons/kernel/drivers/audio/cs35l41/Amplifier.h",
    "src/add-ons/kernel/drivers/audio/cs35l41/AmplifierDsp.cpp",
    "src/add-ons/kernel/drivers/audio/cs35l41/Firmware.cpp",
    "src/add-ons/kernel/drivers/audio/cs35l41/Firmware.h",
    "src/add-ons/kernel/drivers/audio/cs35l41/Driver.cpp",
    "src/add-ons/kernel/drivers/audio/cs35l41/OtpMap.h",
    "src/add-ons/kernel/drivers/audio/cs35l41/Registers.h",
    "headers/os/drivers/usb/USB_audio.h",
    # R5: Media, the app for audio work (#5680). Haiku's MediaWindow and
    # MediaViews are not built any more.
    "src/preferences/media/Jamfile",
    "src/preferences/media/MediaApp.cpp",
    "src/preferences/media/MediaAppWindow.cpp",
    "src/preferences/media/MediaAppWindow.h",
    "src/preferences/media/MediaPageIcons.rdef",
    "src/preferences/media/MediaPage.h",
    "src/preferences/media/AudioDevicesView.cpp",
    "src/preferences/media/AudioDevicesView.h",
    "src/preferences/media/MixerView.cpp",
    "src/preferences/media/MixerView.h",
    "src/preferences/media/ChannelEQView.cpp",
    "src/preferences/media/ChannelEQView.h",
    "src/preferences/media/DiagnosticsView.cpp",
    "src/preferences/media/DiagnosticsView.h",
    "src/preferences/media/MediaDriverSettings.cpp",
    "src/preferences/media/MediaDriverSettings.h",
    "src/preferences/media/MidiSettingsView.h",
    "src/preferences/media/ParameterWebView.cpp",
    "src/preferences/media/ParameterWebView.h",
    # R5: the Routing page, Cortex's routing view in Media (#5680 step 2)
    "src/preferences/media/RoutingStore.cpp",
    "src/preferences/media/RoutingStore.h",
    "src/preferences/media/RoutingView.cpp",
    "src/preferences/media/RoutingView.h",
    # R5: the media theme's view of one parameter group, public (#5680)
    "headers/private/media/DefaultMediaTheme.h",
    # R5: the 10-band EQ takes the sound card's own format (#5680)
    "src/add-ons/media/media-add-ons/equalizer/EqualizerAddOn.cpp",
    "src/add-ons/media/media-add-ons/equalizer/EqualizerNode.cpp",
    # R5: MediaPlayer's peak meter, for the Sound page of Settings (#5679)
    "src/preferences/media/PeakView.cpp",
    "src/preferences/media/PeakView.h",
    "src/kits/interface/MenuField.cpp",
    "src/kits/device/USBEndpoint.cpp",
    "headers/os/device/USBKit.h",
    "headers/os/midi2/Midi2Defs.h",
    "headers/os/midi2/Midi2Identity.h",
    "headers/os/midi2/Midi2Property.h",
    "headers/os/midi2/Midi2Profile.h",
    "headers/os/midi2/Midi2Stream.h",
    "headers/os/midi2/Midi2Translate.h",
    "headers/os/midi2/Midi2Usb.h",
    "headers/os/midi2/Midi2Input.h",
    "headers/os/midi2/MidiProducer.h",
    "headers/os/drivers/midi_driver.h",
    "src/kits/midi2/Jamfile",
    "src/kits/midi2/Midi2Library.cpp",
    "src/kits/midi2/Midi2Input.cpp",
    "src/kits/midi2/MidiLocalProducer.cpp",
    "src/kits/midi2/MidiLocalConsumer.cpp",
    "src/servers/midi/PortDrivers.cpp",
    # R5: midi_server checks who sends a request (issue #5150)
    "src/servers/midi/MidiServerApp.cpp",
    "src/servers/midi/MidiServerApp.h",
    "src/servers/midi/ServerDefs.h",
    "src/servers/midi/Jamfile",
    "src/kits/midi2/MidiRoster.cpp",
    "src/add-ons/kernel/drivers/midi/usb_midi/usb_midi.h",
    "src/add-ons/kernel/drivers/midi/usb_midi/devlist.cpp",
    "src/add-ons/kernel/drivers/midi/usb_midi/usb_midi.cpp",
    "src/add-ons/kernel/drivers/midi/usb_midi/usb_midi_parse.h",
    "src/add-ons/kernel/drivers/midi/usb_midi/usb_midi_velocity.h",
    "src/bin/midi2test/Jamfile",
    "src/bin/midi2test/midi2test.cpp",
    "src/bin/usb_audiotest/Jamfile",
    "src/bin/usb_audiotest/usb_audiotest.cpp",
    "src/bin/camtest/Jamfile",
    "src/bin/camtest/camtest.cpp",
    "src/add-ons/media/media-add-ons/usb_webcam/AddOn.cpp",
    "src/add-ons/media/media-add-ons/usb_webcam/AddOn.h",
    "src/add-ons/media/media-add-ons/usb_webcam/CamBufferedFilterInterface.cpp",
    "src/add-ons/media/media-add-ons/usb_webcam/CamBufferedFilterInterface.h",
    "src/add-ons/media/media-add-ons/usb_webcam/CamBufferingDeframer.cpp",
    "src/add-ons/media/media-add-ons/usb_webcam/CamBufferingDeframer.h",
    "src/add-ons/media/media-add-ons/usb_webcam/CamColorSpaceTransform.cpp",
    "src/add-ons/media/media-add-ons/usb_webcam/CamColorSpaceTransform.h",
    "src/add-ons/media/media-add-ons/usb_webcam/CamDebug.h",
    "src/add-ons/media/media-add-ons/usb_webcam/CamDeframer.cpp",
    "src/add-ons/media/media-add-ons/usb_webcam/CamDeframer.h",
    "src/add-ons/media/media-add-ons/usb_webcam/CamDevice.cpp",
    "src/add-ons/media/media-add-ons/usb_webcam/CamDevice.h",
    "src/add-ons/media/media-add-ons/usb_webcam/CamFilterInterface.cpp",
    "src/add-ons/media/media-add-ons/usb_webcam/CamFilterInterface.h",
    "src/add-ons/media/media-add-ons/usb_webcam/CamRoster.cpp",
    "src/add-ons/media/media-add-ons/usb_webcam/CamRoster.h",
    "src/add-ons/media/media-add-ons/usb_webcam/CamSensor.cpp",
    "src/add-ons/media/media-add-ons/usb_webcam/CamSensor.h",
    "src/add-ons/media/media-add-ons/usb_webcam/CamStreamingDeframer.cpp",
    "src/add-ons/media/media-add-ons/usb_webcam/CamStreamingDeframer.h",
    "src/add-ons/media/media-add-ons/usb_webcam/Jamfile",
    "src/add-ons/media/media-add-ons/usb_webcam/Producer.cpp",
    "src/add-ons/media/media-add-ons/usb_webcam/Producer.h",
    "src/add-ons/media/media-add-ons/usb_webcam/README.txt",
    "src/add-ons/media/media-add-ons/usb_webcam/addons/NW80xCamDevice.cpp",
    "src/add-ons/media/media-add-ons/usb_webcam/addons/NW80xCamDevice.h",
    "src/add-ons/media/media-add-ons/usb_webcam/addons/quickcam/QuickCamDevice.cpp",
    "src/add-ons/media/media-add-ons/usb_webcam/addons/quickcam/QuickCamDevice.h",
    "src/add-ons/media/media-add-ons/usb_webcam/addons/sonix/SonixCamDevice.cpp",
    "src/add-ons/media/media-add-ons/usb_webcam/addons/sonix/SonixCamDevice.h",
    "src/add-ons/media/media-add-ons/usb_webcam/addons/uvc/UVCCamDevice.cpp",
    "src/add-ons/media/media-add-ons/usb_webcam/addons/uvc/UVCCamDevice.h",
    "src/add-ons/media/media-add-ons/usb_webcam/cstransforms/Bayer.cpp",
    "src/add-ons/media/media-add-ons/usb_webcam/sensors/hdcs1000.cpp",
    "src/add-ons/media/media-add-ons/usb_webcam/sensors/hv7131e1.cpp",
    "src/add-ons/media/media-add-ons/usb_webcam/sensors/pas106b.cpp",
    "src/add-ons/media/media-add-ons/usb_webcam/sensors/pb0100.cpp",
    "src/add-ons/media/media-add-ons/usb_webcam/sensors/tas5110c1b.cpp",
    "src/add-ons/media/media-add-ons/usb_webcam/sensors/tas5130d1b.cpp",
)


def main() -> None:
    root = pathlib.Path(__file__).resolve().parents[1]
    haiku = pathlib.Path(sys.argv[1] if len(sys.argv) > 1 else root / "haiku")
    source_root = root / "distro" / "media"
    if not haiku.is_dir():
        raise SystemExit(f"haiku tree not found: {haiku}")

    for relative in FILES:
        source = source_root / relative
        if not source.is_file():
            raise SystemExit(f"missing {source}")
        destination = haiku / relative
        destination.parent.mkdir(parents=True, exist_ok=True)
        shutil.copyfile(source, destination)
        print(f"copied {relative}")

    hook_midi2test(haiku)
    hook_webcam(haiku)
    hook_mixer(haiku)
    hook_audio_amp(haiku)
    hook_demo_addons(haiku)


def hook_demo_addons(haiku: pathlib.Path) -> None:
    """The test tone and test video producers are not in the image (owner,
    9 Dec 2026, root services audit R16d): developer demos that ran in
    media_addon_server as uid 0. Their source stays in the tree."""
    regular = haiku / "build" / "jam" / "images" / "definitions" / "regular"
    text = regular.read_text(encoding="utf-8")
    if "\tvst_host.media_addon\n" not in text:
        raise SystemExit(f"{regular}: SYSTEM_ADD_ONS_MEDIA not as expected")
    for addon in ("tone_producer_demo", "video_producer_demo"):
        line = f"\t{addon}.media_addon\n"
        count = text.count(line)
        if count > 1:
            raise SystemExit(f"{regular}: {addon} more than once")
        if count == 1:
            text = text.replace(line, "", 1)
            print(f"removed {addon} from the regular image")
        else:
            print(f"already without {addon}")
    regular.write_text(text, encoding="utf-8")
    minimum = haiku / "build" / "jam" / "images" / "definitions" / "minimum"
    if "producer_demo" in minimum.read_text(encoding="utf-8"):
        raise SystemExit(f"{minimum}: has a demo producer")


def insert_after(path: pathlib.Path, anchor: str, line: str, tag: str) -> None:
    """Insert line after anchor once. Fails loudly if the anchor is gone."""
    text = path.read_text(encoding="utf-8")
    if line in text:
        print(f"already {tag}")
        return
    if text.count(anchor) != 1:
        raise SystemExit(f"{path}: anchor for {tag} not found once")
    path.write_text(text.replace(anchor, anchor + line, 1), encoding="utf-8")
    print(f"hooked {tag}")


def hook_audio_amp(haiku: pathlib.Path) -> None:
    """Build the speaker amplifier module, the CS35L41 driver (MIT, R5-only;
    docs/AUDIO-AMP.md) and the module between a graphics card and HD Audio
    (docs/HDMI-AUDIO.md). The package lines are in the native
    distro/desktop/build/jam/packages/Haiku."""
    generic = haiku / "src/add-ons/kernel/generic/Jamfile"
    audio = haiku / "src/add-ons/kernel/drivers/audio/Jamfile"
    package = haiku / "build/jam/packages/Haiku"
    insert_after(generic,
        "SubInclude HAIKU_TOP src add-ons kernel generic dpc ;\n",
        "SubInclude HAIKU_TOP src add-ons kernel generic audio_amp ;\n",
        "audio_amp jam")
    insert_after(generic,
        "SubInclude HAIKU_TOP src add-ons kernel generic audio_amp ;\n",
        "SubInclude HAIKU_TOP src add-ons kernel generic display_audio ;\n",
        "display_audio jam")
    insert_after(audio,
        "SubInclude HAIKU_TOP src add-ons kernel drivers audio hda ;\n",
        "SubInclude HAIKU_TOP src add-ons kernel drivers audio cs35l41 ;\n",
        "cs35l41 jam")
    for path, line in (
        (generic, "generic audio_amp ;"),
        (generic, "generic display_audio ;"),
        (audio, "audio cs35l41 ;"),
        (package, "\taudio_amp\n"),
        (package, "\tdisplay_audio\n"),
        (package, "\tcs35l41@x86_64\n"),
    ):
        if path.read_text(encoding="utf-8").count(line) != 1:
            raise SystemExit(f"{path}: {line.strip()} is not there exactly once")


def hook_mixer(haiku: pathlib.Path) -> None:
    jam = haiku / "src" / "add-ons" / "media" / "media-add-ons" / "mixer" / "Jamfile"
    text = jam.read_text(encoding="utf-8")
    if "VirtualSurround.cpp" in text:
        print("already mixer Jamfile")
        return
    anchor = "MixerCore.cpp\n"
    if anchor not in text:
        raise SystemExit("mixer Jamfile has no MixerCore.cpp line")
    jam.write_text(
        text.replace(anchor, "MixerCore.cpp\n\t\t\tVirtualSurround.cpp\n", 1),
        encoding="utf-8",
    )
    print("patched mixer Jamfile")


def hook_midi2test(haiku: pathlib.Path) -> None:
    jam = haiku / "src" / "bin" / "Jamfile"
    text = jam.read_text(encoding="utf-8")
    line = "SubInclude HAIKU_TOP src bin midi2test ;\n"
    anchor = "SubInclude HAIKU_TOP src bin writembr ;\n"
    if line not in text:
        if anchor not in text:
            raise SystemExit("midi2test anchor missing in src/bin/Jamfile")
        jam.write_text(text.replace(anchor, anchor + line, 1), encoding="utf-8")
        print("patched src/bin/Jamfile")
    else:
        print("already src/bin/Jamfile")

    regular = haiku / "build" / "jam" / "images" / "definitions" / "regular"
    text = regular.read_text(encoding="utf-8")
    line = "SYSTEM_BIN += midi2test ;\n"
    anchor = "SYSTEM_BIN += userguide quicktour welcome ;\n"
    if line not in text:
        if anchor not in text:
            raise SystemExit("midi2test anchor missing in regular image")
        regular.write_text(text.replace(anchor, anchor + line, 1), encoding="utf-8")
        print("patched regular image")
    else:
        print("already regular image")

    line = "SubInclude HAIKU_TOP src bin usb_audiotest ;\n"
    if line not in jam.read_text(encoding="utf-8"):
        text = jam.read_text(encoding="utf-8")
        anchor = "SubInclude HAIKU_TOP src bin midi2test ;\n"
        if anchor not in text:
            anchor = "SubInclude HAIKU_TOP src bin writembr ;\n"
        if anchor not in text:
            raise SystemExit("usb_audiotest anchor missing in src/bin/Jamfile")
        jam.write_text(text.replace(anchor, anchor + line, 1), encoding="utf-8")
        print("patched usb_audiotest Jamfile")
    else:
        print("already usb_audiotest Jamfile")

    text = regular.read_text(encoding="utf-8")
    line = "SYSTEM_BIN += usb_audiotest ;\n"
    if line not in text:
        anchor = "SYSTEM_BIN += midi2test ;\n"
        if anchor not in text:
            raise SystemExit("usb_audiotest anchor missing in regular image")
        regular.write_text(text.replace(anchor, anchor + line, 1), encoding="utf-8")
        print("patched usb_audiotest image")
    else:
        print("already usb_audiotest image")


def hook_webcam(haiku: pathlib.Path) -> None:
    for relative in (
        "src/add-ons/media/media-add-ons/usb_webcam/addons/uvc/USB_video.h",
        "src/add-ons/media/media-add-ons/usb_webcam/addons/uvc/UVCDeframer.cpp",
        "src/add-ons/media/media-add-ons/usb_webcam/addons/uvc/UVCDeframer.h",
    ):
        leftover = haiku / relative
        if leftover.is_file():
            leftover.unlink()
            print(f"removed {relative}")

    jam = haiku / "src" / "bin" / "Jamfile"
    text = jam.read_text(encoding="utf-8")
    line = "SubInclude HAIKU_TOP src bin camtest ;\n"
    if line not in text:
        anchor = "SubInclude HAIKU_TOP src bin usb_audiotest ;\n"
        if anchor not in text:
            raise SystemExit("camtest anchor missing in src/bin/Jamfile")
        jam.write_text(text.replace(anchor, anchor + line, 1), encoding="utf-8")
        print("patched camtest Jamfile")

    regular = haiku / "build" / "jam" / "images" / "definitions" / "regular"
    text = regular.read_text(encoding="utf-8")
    line = "SYSTEM_BIN += camtest ;\n"
    if line not in text:
        anchor = "SYSTEM_BIN += usb_audiotest ;\n"
        if anchor not in text:
            raise SystemExit("camtest anchor missing in regular image")
        regular.write_text(text.replace(anchor, anchor + line, 1), encoding="utf-8")
        print("patched camtest image")

    minimum = haiku / "build" / "jam" / "images" / "definitions" / "minimum"
    text = minimum.read_text(encoding="utf-8")
    if "\n\tcamtest\n" not in text:
        anchor = "\n\tbfsinfo\n"
        if anchor not in text:
            raise SystemExit("camtest anchor missing in minimum image")
        minimum.write_text(text.replace(anchor, anchor + "\tcamtest\n", 1),
            encoding="utf-8")
        print("patched minimum camtest")
    text = minimum.read_text(encoding="utf-8")
    addon = "SYSTEM_ADD_ONS_MEDIA = \n\tusb_webcam.media_addon\n;\n"
    empty = "SYSTEM_ADD_ONS_MEDIA = ;\n"
    if "usb_webcam.media_addon" not in text:
        if empty not in text:
            raise SystemExit("webcam anchor missing in minimum image")
        minimum.write_text(text.replace(empty, addon, 1), encoding="utf-8")
        print("patched minimum webcam")


if __name__ == "__main__":
    main()
