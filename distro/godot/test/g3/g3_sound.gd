# SPDX-License-Identifier: MIT
# SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
#
# Step G3, sound. Prints the driver, its mix rate, latency and devices, then
# plays a 440 Hz tone for TONE_SECONDS with an AudioStreamGenerator (QEMU's
# wav audiodev writes it to a file the host checks: scripts/godot-g3-check-wav.py),
# then records MIC_SECONDS from the microphone through an AudioEffectCapture.
# Lines "godot-g3: <step> ok|FAIL ...", last "godot-g3: done ok|FAIL", exit 0.
extends SceneTree

const TONE_HZ := 440.0
const TONE_SECONDS := 3.0
const MIC_SECONDS := 2.0

var _failures := 0


func _result(step: String, ok: bool, saw := "") -> void:
	if not ok:
		_failures += 1
	print("godot-g3: %s %s %s" % [step, "ok" if ok else "FAIL", saw])


func _initialize() -> void:
	_run()


func _wait(seconds: float) -> void:
	await create_timer(seconds).timeout


func _run() -> void:
	await _wait(0.5)
	var driver := AudioServer.get_driver_name()
	_result("driver", driver == "MediaKit", driver)
	print("godot-g3: mix rate %d Hz, latency %.1f ms, speaker mode %d" % [
		AudioServer.get_mix_rate(), AudioServer.get_output_latency() * 1000.0, AudioServer.get_speaker_mode()])
	_result("output devices", AudioServer.get_output_device_list() == PackedStringArray(["Default"]), str(AudioServer.get_output_device_list()))
	_result("latency", AudioServer.get_output_latency() > 0.0 and AudioServer.get_output_latency() < 0.5, "%.1f ms" % (AudioServer.get_output_latency() * 1000.0))

	# The tone.
	var player := AudioStreamPlayer.new()
	var generator := AudioStreamGenerator.new()
	generator.mix_rate = AudioServer.get_mix_rate()
	generator.buffer_length = 0.5
	player.stream = generator
	root.add_child(player)
	player.play()
	var playback := player.get_stream_playback() as AudioStreamGeneratorPlayback
	var phase := 0.0
	var step := TONE_HZ / generator.mix_rate
	var pushed := 0
	var end := Time.get_ticks_msec() + int(TONE_SECONDS * 1000)
	print("godot-g3: tone start %.0f Hz" % TONE_HZ)
	while Time.get_ticks_msec() < end:
		var room := playback.get_frames_available()
		for i in room:
			var v := sin(phase * TAU) * 0.5
			playback.push_frame(Vector2(v, v))
			phase = fmod(phase + step, 1.0)
		pushed += room
		await process_frame
	print("godot-g3: tone end")
	player.stop()
	# The mixer took the frames: about TONE_SECONDS of them, not a few
	# buffers (a stuck output would stop asking). More is right: the
	# generator's own buffer is filled at the start, and the output takes
	# frames ahead by its latency.
	var expected := int(TONE_SECONDS * generator.mix_rate)
	var most := expected + int((generator.buffer_length + AudioServer.get_output_latency() + 0.25) * generator.mix_rate)
	_result("tone played", pushed > expected * 0.8 and pushed <= most, "%d frames for %d (at most %d)" % [pushed, expected, most])
	print("godot-g3: skips %d" % playback.get_skips())

	# The microphone: a bus with a capture effect, fed by AudioStreamMicrophone.
	var bus := AudioServer.bus_count
	AudioServer.add_bus(bus)
	AudioServer.set_bus_name(bus, "Record")
	AudioServer.set_bus_mute(bus, true)
	var capture := AudioEffectCapture.new()
	AudioServer.add_bus_effect(bus, capture)
	var mic := AudioStreamPlayer.new()
	mic.stream = AudioStreamMicrophone.new()
	mic.bus = "Record"
	root.add_child(mic)
	mic.play()
	# The capture effect keeps only buffer_length (0.1 s); take what came
	# every frame, as a game does, and count it all.
	var frames := 0
	var peak := 0.0
	end = Time.get_ticks_msec() + int(MIC_SECONDS * 1000)
	while Time.get_ticks_msec() < end:
		var available := capture.get_frames_available()
		for frame in capture.get_buffer(available):
			peak = max(peak, max(abs(frame.x), abs(frame.y)))
		frames += available
		await process_frame
	mic.stop()
	print("godot-g3: input mix rate %d Hz" % AudioServer.get_input_mix_rate())
	# QEMU's wav audiodev records silence: frames must keep coming for the
	# whole time (at the mix rate: AudioStreamMicrophone resamples), sound
	# need not.
	var wanted := int(MIC_SECONDS * AudioServer.get_mix_rate())
	_result("microphone", frames > wanted * 0.8, "%d frames for %d, peak %.3f" % [frames, wanted, peak])

	print("godot-g3: done %s" % ("ok" if _failures == 0 else "FAIL %d" % _failures))
	quit(0)
