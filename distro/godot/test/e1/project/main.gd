# SPDX-License-Identifier: MIT
# SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
#
# Step E1 (docs/design/GODOT-EDITOR.md): Godot's windows as R5 windows, and
# the system calls the editor uses. Every step prints "godot-e1: <step> ok"
# or "godot-e1: <step> FAIL <what Godot saw>". "godot-e1: ask ..." lines are
# done by the host (scripts/godot-g2-drive.py with the tag godot-e1: the
# pointer, keys, screendumps) or by run-e1.sh (hey, trash, Tracker).
extends Node

const PLACE := Vector2i(100, 100)

var _failed := false
var _answers := {}


func say(text: String) -> void:
	print("godot-e1: " + text)


func check(step: String, ok: bool, seen: String) -> void:
	if ok:
		say("%s ok %s" % [step, seen])
	else:
		_failed = true
		say("%s FAIL %s" % [step, seen])


func ask(text: String) -> void:
	say("ask " + text)


# run-e1.sh writes its answers into this file, one "name value" line each.
func wait_answer(name: String, seconds: float = 20.0) -> String:
	var path := OS.get_environment("E1_ANSWERS")
	var waited := 0.0
	while waited < seconds:
		var text := FileAccess.get_file_as_string(path)
		for line in text.split("\n"):
			if line.begins_with(name + " "):
				return line.substr(name.length() + 1)
		await get_tree().create_timer(0.25).timeout
		waited += 0.25
	return ""


# OS.execute_with_pipe(): writes INPUT and a newline to the child, reads one
# line of its output (and of its error when ERROR is not empty), then
# closes its input and waits up to 10 s for exit 0.
func pipe_check(path: String, args: Array, input: String, expect_out: String, expect_err: String) -> bool:
	var info := OS.execute_with_pipe(path, PackedStringArray(args), true)
	if info.is_empty():
		say("pipe %s start failed" % path)
		return false
	var stdio: FileAccess = info["stdio"]
	var stderr: FileAccess = info["stderr"]
	var pid: int = info["pid"]
	stdio.store_string(input + "\n")
	stdio.flush()
	var out := stdio.get_line()
	var err := stderr.get_line() if not expect_err.is_empty() else ""
	stdio.close()
	var waited := 0.0
	while OS.is_process_running(pid) and waited < 10.0:
		await get_tree().create_timer(0.1).timeout
		waited += 0.1
	var running := OS.is_process_running(pid)
	var code := -1 if running else OS.get_process_exit_code(pid)
	if running:
		OS.kill(pid)
	stderr.close()
	say("pipe %s out \"%s\" err \"%s\" exit %d" % [path, out, err, code])
	return out == expect_out and err == expect_err and code == 0


# Starts a program with OS.create_process() (fork and exec) and waits up to
# 10 s for it: "exit N", "running" or "start failed".
func run_child(path: String, args: Array) -> String:
	var pid := OS.create_process(path, PackedStringArray(args))
	if pid < 0:
		return "start failed"
	var waited := 0.0
	while OS.is_process_running(pid) and waited < 10.0:
		await get_tree().create_timer(0.1).timeout
		waited += 0.1
	if OS.is_process_running(pid):
		return "running"
	return "exit %d" % OS.get_process_exit_code(pid)


func frames(count: int) -> void:
	for i in count:
		await get_tree().process_frame


func pause(seconds: float) -> void:
	await get_tree().create_timer(seconds).timeout


func _ready() -> void:
	_run.call_deferred()


func _run() -> void:
	var root := get_window()
	root.position = DisplayServer.screen_get_position() + PLACE
	await pause(2.0)
	var screen := DisplayServer.screen_get_size()
	say("start pid %d screen %s renderer %s" % [OS.get_process_id(), screen,
		RenderingServer.get_current_rendering_driver_name()])

	var native := DisplayServer.has_feature(DisplayServer.FEATURE_SUBWINDOWS) and not root.gui_embed_subwindows
	check("subwindows", native, "feature %s embed %s" % [
		DisplayServer.has_feature(DisplayServer.FEATURE_SUBWINDOWS), root.gui_embed_subwindows])

	# 1. A transient window (a floating dock) and an exclusive one (a dialog).
	var tool := Window.new()
	tool.title = "E1 tool"
	tool.transient = true
	tool.size = Vector2i(300, 200)
	tool.position = root.position + Vector2i(500, 50)
	add_child(tool)
	tool.show()
	await pause(1.5)
	# Haiku shows a floating window only while a normal window of its subset
	# is the front one (Desktop::_UpdateFloating()): the tool is seen here,
	# and hides while the modal dialog below is open.
	ask("shot e1-tool")
	await pause(1.0)
	# Where app_server put the tool window (BWindow::Frame() through hey),
	# against where Godot asked for it.
	ask("frame E1 tool")
	var frame: String = await wait_answer("frame")
	var frame_parts := frame.split(" ")
	var haiku_place := Vector2i(int(frame_parts[0]), int(frame_parts[1])) if frame_parts.size() == 2 else Vector2i(-1, -1)
	check("window place", Vector2(haiku_place).distance_to(Vector2(tool.position)) <= 2,
		"haiku %s godot %s" % [frame, tool.position])
	var dialog := AcceptDialog.new()
	dialog.title = "E1 dialog"
	dialog.dialog_text = "E1"
	add_child(dialog)
	dialog.popup(Rect2i(root.position + Vector2i(150, 300), Vector2i(260, 120)))
	await pause(1.5)
	var ids := DisplayServer.get_window_list()
	check("windows", ids.size() == 3 and tool.get_window_id() > 0 and dialog.get_window_id() > 0,
		"list %s tool %d dialog %d" % [ids, tool.get_window_id(), dialog.get_window_id()])
	ask("count-windows")
	var counted_text: String = await wait_answer("windows")
	var counted := int(counted_text)
	check("haiku windows", counted >= 3, "hey counts %d" % counted)
	ask("shot e1-windows")
	await pause(1.0)
	dialog.hide()
	tool.hide()
	await frames(5)

	# 2. A popup menu: its own borderless window that never takes the focus.
	var menu := PopupMenu.new()
	menu.add_item("First", 1)
	menu.add_item("Second", 2)
	add_child(menu)
	menu.popup(Rect2i(root.position + Vector2i(40, 40), Vector2i(160, 0)))
	await pause(1.0)
	check("popup window", menu.get_window_id() > 0 and DisplayServer.window_get_active_popup() == menu.get_window_id(),
		"id %d active popup %d" % [menu.get_window_id(), DisplayServer.window_get_active_popup()])
	check("popup no focus", root.has_focus() or DisplayServer.window_is_focused(DisplayServer.MAIN_WINDOW_ID),
		"main focused %s" % DisplayServer.window_is_focused(DisplayServer.MAIN_WINDOW_ID))
	ask("shot e1-popup")
	# Keys reach the popup although the main window has the focus.
	var picked := [-1]
	menu.id_pressed.connect(func(id): picked[0] = id)
	ask("key down")
	await pause(0.5)
	ask("key down")
	await pause(0.5)
	ask("key ret")
	await pause(1.0)
	check("popup keys", picked[0] == 2 and not menu.visible, "picked %d visible %s" % [picked[0], menu.visible])

	# A click outside the popup closes it.
	menu.popup(Rect2i(root.position + Vector2i(40, 40), Vector2i(160, 0)))
	await pause(1.0)
	check("popup again", menu.visible, "visible %s" % menu.visible)
	var outside := root.position + Vector2i(600, 500)
	ask("move %d %d %d %d" % [outside.x, outside.y, screen.x, screen.y])
	await pause(0.5)
	ask("button left")
	await pause(1.0)
	check("popup click outside", not menu.visible, "visible %s" % menu.visible)

	tool.queue_free()
	dialog.queue_free()
	menu.queue_free()
	await frames(10)
	ids = DisplayServer.get_window_list()
	check("windows closed", ids.size() == 1, "list %s" % [ids])

	# 3. Light or dark, the accent colour.
	# Information only: nothing outside Godot reads these colours back.
	var base := DisplayServer.get_base_color()
	say("theme dark %s base %s accent %s" % [DisplayServer.is_dark_mode(), base.to_html(false), DisplayServer.get_accent_color().to_html(false)])

	# 4. System fonts.
	var fonts := OS.get_system_fonts()
	var sans := OS.get_system_font_path("sans-serif")
	var bold := OS.get_system_font_path("Noto Sans", 700)
	check("fonts", fonts.size() > 0 and FileAccess.file_exists(sans) and bold != sans and FileAccess.file_exists(bold),
		"%d families, sans %s bold %s" % [fonts.size(), sans, bold])

	# 5. Child processes. On R5 every one starts with load_image(), not
	# fork() (step E2): OS.execute() from a script always reads the output,
	# so /bin/sh redirects it and becomes the program; OS.create_process()
	# starts it directly, as move_to_trash() and shell_open() do inside Godot
	# (OS_Unix::execute() without output) and as the editor's Play button
	# does. The step names still say popen and fork.
	say("PATH %s" % OS.get_environment("PATH"))
	var output := []
	var code := OS.execute("/bin/echo", ["e1-child"], output)
	check("execute popen", code == 0 and output.size() > 0 and String(output[0]).strip_edges() == "e1-child",
		"exit %d output %s" % [code, output])
	var child: String = await run_child("/bin/true", [])
	check("process fork", child == "exit 0", "/bin/true " + child)
	child = await run_child("true", [])
	check("process fork path", child == "exit 0", "true (through PATH) " + child)
	# The arguments reach the program as they are: no shell expands them.
	output = []
	code = OS.execute("/bin/echo", ["$HOME *"], output)
	check("execute no expansion", code == 0 and output.size() > 0 and String(output[0]).strip_edges() == "$HOME *",
		"exit %d output %s" % [code, output])
	# A program that does not exist: the shell that redirects the output
	# exits with 127.
	output = []
	code = OS.execute("e1-no-such-program", [], output)
	check("execute missing", code == 127, "exit %d" % code)
	# execute_with_pipe(): the child's input, output and error.
	check("pipe cat", await pipe_check("cat", [], "e1-pipe", "e1-pipe", ""), "cat")
	check("pipe sh", await pipe_check("sh", ["-c", "read line; echo \"out:$line\"; echo err-$line >&2"], "e1", "out:e1", "err-e1"), "sh")
	for name in ["trash", "/bin/trash"]:
		var victim := OS.get_user_data_dir().path_join("e1-fork-%s.txt" % name.get_file())
		var victim_file := FileAccess.open(victim, FileAccess.WRITE)
		victim_file.store_string("E1")
		victim_file.close()
		child = await run_child(name, [victim])
		say("probe fork %s %s exists %s" % [name, child, FileAccess.file_exists(victim)])
	# The two commands by hand, with their own words (stderr too).
	var probe := OS.get_user_data_dir().path_join("e1-probe.txt")
	var probe_file := FileAccess.open(probe, FileAccess.WRITE)
	probe_file.store_string("E1")
	probe_file.close()
	output = []
	code = OS.execute("trash", [probe], output, true)
	say("probe trash exit %d exists %s output %s" % [code, FileAccess.file_exists(probe), output])
	output = []
	code = OS.execute("open", [OS.get_user_data_dir()], output, true)
	say("probe open exit %d output %s" % [code, output])
	# The window probe open left must be gone, or step 7 could pass on it.
	ask("close-tracker " + OS.get_user_data_dir().get_file())
	var closed: String = await wait_answer("closed")
	check("tracker closed", closed == "yes", closed)

	# 6. The Trash: run-e1.sh checks that `trash --list` shows the file.
	var junk := OS.get_user_data_dir().path_join("e1-trash-me.txt")
	var file := FileAccess.open(junk, FileAccess.WRITE)
	file.store_string("E1")
	file.close()
	var err := OS.move_to_trash(junk)
	check("trash", err == OK and not FileAccess.file_exists(junk), "error %d" % err)
	ask("trash-has e1-trash-me.txt")
	var in_trash: String = await wait_answer("trash")
	check("trash list", in_trash == "yes", in_trash)

	# 7. shell_open on a folder: Tracker opens a window on it.
	var folder := OS.get_user_data_dir()
	# As OS.shell_show_in_file_manager() does it: file:// and the path as it is.
	err = OS.shell_open("file://" + folder)
	check("shell open", err == OK, "error %d" % err)
	ask("tracker-has " + folder.get_file())
	var in_tracker: String = await wait_answer("tracker")
	check("tracker window", in_tracker == "yes", "%s %s" % [in_tracker, folder])

	say("done %s" % ("failed" if _failed else "ok"))
	get_tree().quit(1 if _failed else 0)
