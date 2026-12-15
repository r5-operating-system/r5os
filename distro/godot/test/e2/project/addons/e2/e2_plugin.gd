# SPDX-License-Identifier: MIT
# SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
#
# Step E2 (docs/design/GODOT-EDITOR.md) from inside the editor: Play runs the
# project as a second program, the debugger stops it at a breakpoint and the
# editor shows the stack, the remote scene tree and the output log fill, Stop
# ends it; twice in a row. Every step prints "godot-e2: <step> ok" or
# "godot-e2: <step> FAIL <what the editor saw>". "godot-e2: ask ..." lines
# are done by run-e2.sh (is the game gone) or by the host
# (scripts/godot-g2-drive.py --prefix godot-e2: screendumps).
@tool
extends EditorPlugin

const BREAK_MARK := "# E2 BREAK HERE"


class E2Debugger:
	extends EditorDebuggerPlugin

	var session_id := -1
	var hello := []
	var started := false
	var stopped := false
	var breaked := false
	var can_debug := false

	func reset() -> void:
		session_id = -1
		hello = []
		started = false
		stopped = false
		breaked = false
		can_debug = false

	func _has_capture(prefix: String) -> bool:
		return prefix == "e2"

	func _capture(message: String, data: Array, _session: int) -> bool:
		if message == "e2:hello":
			hello = data
			return true
		return false

	func _setup_session(id: int) -> void:
		var session := get_session(id)
		session.started.connect(_on_started.bind(id))
		session.stopped.connect(_on_stopped)
		session.breaked.connect(_on_breaked)

	func _on_started(id: int) -> void:
		session_id = id
		started = true

	func _on_stopped() -> void:
		stopped = true

	func _on_breaked(debuggable: bool) -> void:
		breaked = true
		can_debug = debuggable


var _debugger := E2Debugger.new()
var _failed := false


func _enter_tree() -> void:
	add_debugger_plugin(_debugger)
	_run.call_deferred()


func _exit_tree() -> void:
	remove_debugger_plugin(_debugger)


func say(text: String) -> void:
	print("godot-e2: " + text)


func check(step: String, ok: bool, seen: String) -> void:
	if ok:
		say("%s ok %s" % [step, seen])
	else:
		_failed = true
		say("%s FAIL %s" % [step, seen])


func ask(text: String) -> void:
	say("ask " + text)


func wait(seconds: float) -> void:
	await get_tree().create_timer(seconds).timeout


# Waits until the property of the debugger plug-in is true, at most SECONDS.
func wait_for(property: String, seconds: float) -> bool:
	var waited := 0.0
	while not _debugger.get(property) and waited < seconds:
		await wait(0.25)
		waited += 0.25
	return bool(_debugger.get(property))


# run-e2.sh writes its answers into this file, one "name value" line each;
# a later answer with the same name wins.
func wait_answer(name: String, seconds: float = 20.0) -> String:
	var path := OS.get_environment("E2_ANSWERS")
	var waited := 0.0
	while waited < seconds:
		var found := ""
		for line in FileAccess.get_file_as_string(path).split("\n"):
			if line.begins_with(name + " "):
				found = line.substr(name.length() + 1)
		if not found.is_empty():
			return found
		await wait(0.25)
		waited += 0.25
	return ""


# The editor's own controls are not owned by a scene: search them all.
func editor_nodes(type: String) -> Array[Node]:
	return get_tree().root.find_children("*", type, true, false)


# The first line of TEXT found in any item of any Tree of class CLASS_NAME.
func tree_line(class_name_: String, text: String) -> String:
	for tree in editor_nodes("Tree"):
		if not class_name_.is_empty() and tree.get_class() != class_name_:
			continue
		var items: Array = [(tree as Tree).get_root()]
		while not items.is_empty():
			var item: TreeItem = items.pop_back()
			if item == null:
				continue
			if item.get_text(0).contains(text):
				return item.get_text(0)
			items.append_array(item.get_children())
	return ""


func output_log_has(text: String) -> bool:
	for dock in editor_nodes("EditorLog"):
		for label in dock.find_children("*", "RichTextLabel", true, false):
			if (label as RichTextLabel).get_parsed_text().contains(text):
				return true
	return false


# What Godot itself has in device memory (on Lavapipe that is the
# program's own heap): textures, buffers, and all of it, in MiB.
func say_video_memory(who: String) -> void:
	var mib := 1024.0 * 1024.0
	say("memory %s video %s %s, textures %.0f MiB, buffers %.0f MiB, all %.0f MiB" % [
			who, RenderingServer.get_video_adapter_name(), RenderingServer.get_video_adapter_type(),
			RenderingServer.get_rendering_info(RenderingServer.RENDERING_INFO_TEXTURE_MEM_USED) / mib,
			RenderingServer.get_rendering_info(RenderingServer.RENDERING_INFO_BUFFER_MEM_USED) / mib,
			RenderingServer.get_rendering_info(RenderingServer.RENDERING_INFO_VIDEO_MEM_USED) / mib])


func break_line() -> int:
	var lines := FileAccess.get_file_as_string("res://main.gd").split("\n")
	for i in lines.size():
		if lines[i].contains(BREAK_MARK) and not lines[i].begins_with("#"):
			return i + 1
	return -1


func _run() -> void:
	# The editor first scans and imports the project.
	await wait(10.0)
	var fs := EditorInterface.get_resource_filesystem()
	while fs.is_scanning():
		await wait(0.5)
	await wait(5.0)
	say("ready")

	# The Game view: Haiku cannot put another program's window inside the
	# editor (owner's choice 2), so it says embedding is not supported.
	var embed_text := ""
	for label in editor_nodes("Label"):
		if (label as Label).text.contains("embedding not available"):
			embed_text = (label as Label).text
			break
	check("game view", embed_text.contains("not available on your OS"), embed_text)

	EditorInterface.get_editor_settings().set_setting(
			"debugger/auto_switch_to_remote_scene_tree", true)
	# What the editor holds before Play (step E2, round 1: R5's
	# out-of-memory handler closed a 2 GB editor when Play forked it).
	say_video_memory("editor")
	ask("memory editor %d" % OS.get_process_id())
	await wait_answer("memoryeditor", 60.0)

	var line := break_line()
	check("break line", line > 0, str(line))

	for run in [1, 2]:
		var step := "run %d" % run
		_debugger.reset()
		if run == 1:
			EditorInterface.play_main_scene()
		else:
			# As a person does it: F5 from the keyboard, to the editor in
			# front.
			DisplayServer.window_move_to_foreground()
			await wait(1.0)
			ask("key f5")
		var got_hello := false
		var waited := 0.0
		while _debugger.hello.is_empty() and waited < 60.0:
			await wait(0.25)
			waited += 0.25
		got_hello = not _debugger.hello.is_empty()
		check(step + " started", got_hello and _debugger.started and EditorInterface.is_playing_scene(),
				"hello %s session %d after %.1f s" % [str(_debugger.hello), _debugger.session_id, waited])
		if not got_hello:
			EditorInterface.stop_playing_scene()
			await wait(3.0)
			continue
		var pid: int = _debugger.hello[0]
		check(step + " own program", pid > 0 and pid != OS.get_process_id() and not _debugger.hello[1],
				"game %d editor %d embedded %s display %s" % [pid, OS.get_process_id(), _debugger.hello[1], _debugger.hello[2]])
		if run == 1:
			ask("memory game %d" % pid)
			await wait_answer("memorygame", 60.0)
			say_video_memory("editor-playing")
			ask("memory editor-playing %d" % OS.get_process_id())
			await wait_answer("memoryeditor-playing", 60.0)
		ask("teams %d" % run)
		var teams: String = await wait_answer("teams%d" % run)
		check(step + " teams", teams == "2", "programs with the editor's name: " + teams)

		# The remote scene tree asks the game every second; the output
		# log has the game's print.
		await wait(3.0)
		var remote := tree_line("EditorDebuggerTree", "E2Main")
		check(step + " remote tree", not remote.is_empty(), remote)
		var hello_line := "godot-e2-game: hello pid %d" % pid
		check(step + " output log", output_log_has(hello_line), hello_line)

		var session: EditorDebuggerSession = null
		if _debugger.session_id >= 0:
			session = _debugger.get_session(_debugger.session_id)
		if run == 1:
			# A breakpoint set from the editor, sent to the running game.
			if session:
				session.set_breakpoint("res://main.gd", line, true)
			var stopped_at: bool = await wait_for("breaked", 20.0)
			check(step + " break", stopped_at and _debugger.can_debug and session != null and session.is_breaked(),
					"breaked %s debuggable %s" % [_debugger.breaked, _debugger.can_debug])
			await wait(2.0)
			var frame := tree_line("", "res://main.gd:%d - at function: tick" % line)
			check(step + " stack", not frame.is_empty(), frame)
			# At the breakpoint the debugger brings the editor to the front.
			ask("shot e2-break")
			await wait(3.0)
			if session:
				session.set_breakpoint("res://main.gd", line, false)
		else:
			await wait(3.0)
			check(step + " no break", not _debugger.breaked, "breaked %s" % _debugger.breaked)
			ask("shot e2-run2")
			await wait(3.0)

		# Stop: the editor kills the game (OS::kill(), SIGKILL) and waits
		# for it.
		EditorInterface.stop_playing_scene()
		var ended: bool = await wait_for("stopped", 10.0)
		check(step + " stop", ended and not EditorInterface.is_playing_scene(),
				"stopped %s playing %s" % [_debugger.stopped, EditorInterface.is_playing_scene()])
		ask("gone %d %d" % [run, pid])
		var gone: String = await wait_answer("gone%d" % run)
		check(step + " gone", gone.begins_with("yes 1"), gone)
		await wait(2.0)

	# run-e2.sh then quits the editor; the host stops at its "ask done".
	say("done " + ("failed" if _failed else "ok"))
	say("finished")
