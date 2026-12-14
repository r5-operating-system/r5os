# SPDX-License-Identifier: MIT
# SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
#
# Step G0 (docs/design/GODOT.md): files, threads, the platform name and a
# socket to localhost, without a window. Each check prints one line
# "godot-g0: <check> ok" or "godot-g0: <check> FAIL ...". The last line is
# "godot-g0: done ok" (exit 0) or "godot-g0: done FAIL" (exit 1).
#
# With "-- --crash" after the arguments it stops on purpose, to show that a
# crash ends in the system's crash report.
extends SceneTree

const PORT := 47805

var _failures := 0


func _check(name: String, ok: bool, detail: String = "") -> void:
	if ok:
		print("godot-g0: %s ok %s" % [name, detail])
	else:
		_failures += 1
		print("godot-g0: %s FAIL %s" % [name, detail])


func _initialize() -> void:
	print("godot-g0: start %s" % Engine.get_version_info().string)

	if "--crash" in OS.get_cmdline_user_args():
		print("godot-g0: crash on purpose")
		OS.crash("R5 G0 crash test")
		return

	_test_platform()
	_test_files()
	_test_threads()
	_test_socket()

	if _failures == 0:
		print("godot-g0: done ok")
		quit(0)
	else:
		print("godot-g0: done FAIL %d" % _failures)
		quit(1)


func _test_platform() -> void:
	_check("name", OS.get_name() == "R5", OS.get_name())
	_check("distribution", OS.get_distribution_name() == "R5 Operating System", OS.get_distribution_name())
	_check("feature", OS.has_feature("r5") and OS.has_feature("pc"))
	_check("executable", FileAccess.file_exists(OS.get_executable_path()), OS.get_executable_path())
	var memory := OS.get_memory_info()
	_check("memory", int(memory.get("physical", -1)) > 0, str(memory.get("physical", -1)))
	_check("data-dir", not OS.get_data_dir().is_empty(), OS.get_data_dir())
	var crypto := Crypto.new()
	_check("entropy", crypto.generate_random_bytes(32).size() == 32)


func _test_files() -> void:
	var path := "user://g0-file.txt"
	var text := "R5 G0 éè %d" % Time.get_ticks_usec()
	var f := FileAccess.open(path, FileAccess.WRITE)
	if f == null:
		_check("file-write", false, error_string(FileAccess.get_open_error()))
		return
	f.store_string(text)
	f.close()
	var back := FileAccess.get_file_as_string(path)
	_check("file-read", back == text, ProjectSettings.globalize_path(path))
	var dir := DirAccess.open("user://")
	_check("dir-list", dir != null and "g0-file.txt" in dir.get_files())
	_check("file-remove", DirAccess.remove_absolute(ProjectSettings.globalize_path(path)) == OK)


var _sum_mutex := Mutex.new()
var _sum := 0


func _add_range(from: int) -> void:
	var local := 0
	for i in range(from, from + 1000):
		local += i
	_sum_mutex.lock()
	_sum += local
	_sum_mutex.unlock()


func _test_threads() -> void:
	var threads: Array[Thread] = []
	for n in 4:
		var t := Thread.new()
		t.start(_add_range.bind(n * 1000))
		threads.append(t)
	for t in threads:
		t.wait_to_finish()
	# 0 + 1 + ... + 3999
	_check("threads", _sum == 7998000, str(_sum))
	_check("cpu-count", OS.get_processor_count() > 0, str(OS.get_processor_count()))


func _test_socket() -> void:
	var server := TCPServer.new()
	var err := server.listen(PORT, "127.0.0.1")
	if err != OK:
		_check("socket-listen", false, error_string(err))
		return
	var client := StreamPeerTCP.new()
	err = client.connect_to_host("127.0.0.1", PORT)
	if err != OK:
		_check("socket-connect", false, error_string(err))
		return
	var peer: StreamPeerTCP = null
	var deadline := Time.get_ticks_msec() + 5000
	while Time.get_ticks_msec() < deadline:
		client.poll()
		if peer == null and server.is_connection_available():
			peer = server.take_connection()
		if peer != null and client.get_status() == StreamPeerTCP.STATUS_CONNECTED:
			break
		OS.delay_msec(10)
	if peer == null or client.get_status() != StreamPeerTCP.STATUS_CONNECTED:
		_check("socket-connect", false, "status %d" % client.get_status())
		return
	client.put_utf8_string("hello R5")
	var got := ""
	deadline = Time.get_ticks_msec() + 5000
	while Time.get_ticks_msec() < deadline:
		peer.poll()
		if peer.get_available_bytes() > 0:
			got = peer.get_utf8_string()
			break
		OS.delay_msec(10)
	_check("socket", got == "hello R5", got)
	client.disconnect_from_host()
	server.stop()
