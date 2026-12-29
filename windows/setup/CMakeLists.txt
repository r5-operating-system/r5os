# SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
# SPDX-License-Identifier: MIT
#
# R5 Setup for Windows (docs/design/WINDOWS-SETUP.md). Built only on GitHub
# Actions (.github/workflows/windows-setup.yml) with MinGW-w64 GCC from
# MSYS2: Haiku's fs_shell and BFS are POSIX C++ that the Haiku build also
# compiles with GCC, and they build here without changing one of those files.
#
# r5-bfs-copy: R5's BFS add-on in fs_shell on Windows, two volumes
# mounted at once, copied with attributes, compared and checked; the
# target is a file or the window of a disk that is the R5 partition.

cmake_minimum_required(VERSION 3.20)
project(r5_windows_setup C CXX)

set(HAIKU ${CMAKE_CURRENT_SOURCE_DIR}/../../haiku)
set(COMPAT ${CMAKE_CURRENT_SOURCE_DIR}/bfs)

# BFS and fs_shell as R5 builds them: Haiku's files with R5's own (in
# distro/kernel) over them, laid out in the build folder as
# scripts/apply-overlay.sh lays them over the Haiku tree. In one folder,
# because the files include each other by name.
set(R5_KERNEL ${CMAKE_CURRENT_SOURCE_DIR}/../../distro/kernel)
set(TREE ${CMAKE_CURRENT_BINARY_DIR}/tree)
foreach(folder
		src/tools/fs_shell
		src/add-ons/kernel/file_systems/bfs
		src/add-ons/kernel/file_systems/shared
		headers/private/fs_shell
		headers/private/file_systems)
	file(GLOB theirs RELATIVE ${HAIKU}/${folder} CONFIGURE_DEPENDS
		${HAIKU}/${folder}/*.cpp ${HAIKU}/${folder}/*.h)
	file(GLOB ours RELATIVE ${R5_KERNEL}/${folder} CONFIGURE_DEPENDS
		${R5_KERNEL}/${folder}/*.cpp ${R5_KERNEL}/${folder}/*.h)
	if(NOT theirs OR NOT ours)
		message(FATAL_ERROR "${folder} is missing in haiku/ or distro/kernel/")
	endif()
	foreach(name ${theirs})
		if(NOT name IN_LIST ours)
			configure_file(${HAIKU}/${folder}/${name}
				${TREE}/${folder}/${name} COPYONLY)
		endif()
	endforeach()
	foreach(name ${ours})
		configure_file(${R5_KERNEL}/${folder}/${name}
			${TREE}/${folder}/${name} COPYONLY)
		message(STATUS "R5's own ${folder}/${name}")
	endforeach()
endforeach()
set(FSSH ${TREE}/src/tools/fs_shell)
set(BFS ${TREE}/src/add-ons/kernel/file_systems/bfs)
set(FS_SHARED ${TREE}/src/add-ons/kernel/file_systems/shared)

# Two files are copies with a change for Windows (below). When R5's file
# changes, this stops the build: carry the change into the copy, then put
# the new sum here (sha256sum of the file with LF line ends).
function(r5_copy_is_of copy source sum)
	file(READ ${source} text)
	string(REPLACE "\r\n" "\n" text "${text}")
	string(SHA256 now "${text}")
	if(NOT now STREQUAL sum)
		message(FATAL_ERROR "${source} changed (${now}); bfs/${copy} is a "
			"copy of an older one")
	endif()
endfunction()
r5_copy_is_of(fssh_block_cache.cpp ${FSSH}/block_cache.cpp
	d8a301d420ea197a3bb6eb35b7effe36c65dfbdecf04edf752eb78fd32ccd0ad)
r5_copy_is_of(fssh_hash.cpp ${FSSH}/hash.cpp
	1ad9cdcb245c5bc645a160aa3bd12791d24354f6391123186872a7f48fffbba7)

# fs_shell's kernel emulation (its Jamfile, kernelEmulationSources).
set(FSSH_SOURCES
	${FSSH}/atomic.cpp
	# block_cache.cpp keeps a block's address in a long cookie; on Windows
	# (LLP64) that loses the upper half. bfs/fssh_block_cache.cpp is a copy
	# of R5's file that keeps a position there.
	${COMPAT}/fssh_block_cache.cpp
	${FSSH}/command_cp.cpp
	${FSSH}/convertutf.cpp
	${FSSH}/disk_device_manager.cpp
	${FSSH}/driver_settings.cpp
	${FSSH}/errno.cpp
	${FSSH}/fcntl.cpp
	${FSSH}/fd.cpp
	${FSSH}/file_cache.cpp
	${HAIKU}/src/system/kernel/cache/file_map.cpp
	${FSSH}/kernel_export.cpp
	${FSSH}/KPath.cpp
	# hash.cpp casts pointers to long; on Windows (LLP64) that loses the
	# upper half. bfs/fssh_hash.cpp is a copy of R5's file with that fixed.
	${COMPAT}/fssh_hash.cpp
	${FSSH}/list.cpp
	${FSSH}/lock.cpp
	${FSSH}/module.cpp
	${FSSH}/node_monitor.cpp
	${FSSH}/partition_support.cpp
	${FSSH}/path_util.cpp
	${HAIKU}/src/system/kernel/fs/rootfs.cpp
	${FSSH}/sem.cpp
	${FSSH}/stat.cpp
	${FSSH}/stat_util.cpp
	${FSSH}/stdio.cpp
	${FSSH}/string.cpp
	${FSSH}/thread.cpp
	${FSSH}/time.cpp
	${FSSH}/uio.cpp
	${FSSH}/unistd.cpp
	${FSSH}/vfs.cpp
)

# The BFS add-on (bfs_shell's Jamfile).
set(BFS_SOURCES
	${BFS}/bfs_disk_system.cpp
	${BFS}/BlockAllocator.cpp
	${BFS}/BPlusTree.cpp
	${BFS}/Attribute.cpp
	${BFS}/CheckVisitor.cpp
	${BFS}/Debug.cpp
	${FS_SHARED}/DeviceOpener.cpp
	${BFS}/FileSystemVisitor.cpp
	${BFS}/Index.cpp
	${BFS}/Inode.cpp
	${BFS}/Journal.cpp
	${BFS}/Query.cpp
	${FS_SHARED}/QueryParserUtils.cpp
	${BFS}/ResizeVisitor.cpp
	${BFS}/Volume.cpp
	${BFS}/kernel_interface.cpp
)

# The single-threaded fakes of libroot_build that fs_shell relies on.
set(LIBROOT_SOURCES
	${HAIKU}/src/build/libroot/sem.cpp
	${HAIKU}/src/build/libroot/thread.cpp
	${HAIKU}/src/build/libroot/atomic.cpp
	# Maps host errno values to Haiku's error codes and back.
	${HAIKU}/src/build/libroot/errors.cpp
)

# Our shims and fs_shell's own headers come first. Haiku's header folders
# come after the system's (-idirafter): Windows does not tell String.h from
# string.h, so with -I Haiku's BString header would stand in for the C
# library's string.h.
set(HAIKU_INCLUDES
	${COMPAT}/include
	${COMPAT}
	${FSSH}
	${TREE}/headers/private/fs_shell
)

set(HAIKU_AFTER_INCLUDES
	-idirafter${HAIKU}/headers/private/shared
	-idirafter${TREE}/headers/private/file_systems
	-idirafter${HAIKU}/headers/build
	-idirafter${HAIKU}/headers/build/os
	-idirafter${HAIKU}/headers/build/os/kernel
	-idirafter${HAIKU}/headers/build/os/storage
	-idirafter${HAIKU}/headers/build/os/support
	# <file_systems/...>: R5's first.
	-idirafter${TREE}/headers/private
	-idirafter${HAIKU}/headers/private
)

set(HAIKU_DEFINES
	FS_SHELL=1
	HAIKU_BUILD_COMPATIBILITY_H
	_HAIKU_BUILD_DONT_REMAP_FD_FUNCTIONS
	HAIKU_HOST_PLATFORM_64_BIT
	_FILE_OFFSET_BITS=64
)

set(HAIKU_OPTIONS
	${HAIKU_AFTER_INCLUDES}
	-include ${COMPAT}/win_compat.h
	-std=gnu++11
	-Wno-multichar
	-Wno-deprecated-declarations
)

add_library(fs_shell_bfs STATIC ${FSSH_SOURCES} ${BFS_SOURCES}
	${LIBROOT_SOURCES})
target_include_directories(fs_shell_bfs PRIVATE ${HAIKU_INCLUDES})
target_compile_definitions(fs_shell_bfs PRIVATE ${HAIKU_DEFINES})
target_compile_options(fs_shell_bfs PRIVATE ${HAIKU_OPTIONS})
set_source_files_properties(${BFS_SOURCES} PROPERTIES COMPILE_OPTIONS
	-fno-rtti)
# The Haiku build gives every host file BeOSBuildCompatibility.h; fs_shell
# reads it through compatibility.h, errors.cpp needs it given.
set_source_files_properties(${HAIKU}/src/build/libroot/errors.cpp
	PROPERTIES COMPILE_DEFINITIONS BUILDING_HAIKU_ERROR_MAPPER=1
	COMPILE_OPTIONS "-include;${HAIKU}/headers/build/BeOSBuildCompatibility.h")

# Windows' DLLs from System32 only (system/SystemLibrary.h).
add_library(r5_system STATIC system/SystemLibrary.cpp)
target_include_directories(r5_system PUBLIC system)
target_compile_options(r5_system PRIVATE -Wall)

# The host layer: Windows API, without the forced include.
add_library(r5_win_host STATIC bfs/win_host.cpp bfs/win_disk.cpp)
target_include_directories(r5_win_host PRIVATE ${COMPAT}/include ${COMPAT}
	${TREE}/headers/private/fs_shell)
target_compile_definitions(r5_win_host PRIVATE _FILE_OFFSET_BITS=64)
target_link_libraries(r5_win_host PUBLIC r5_system)

# The installer's rules, shared with R5 (distro/installcore), and the
# Monocypher R5 already ships for the password hash.
set(INSTALLCORE ${CMAKE_CURRENT_SOURCE_DIR}/../../distro/installcore)
set(MONOCYPHER ${CMAKE_CURRENT_SOURCE_DIR}/../../distro/security/monocypher)
add_library(r5_installcore STATIC ${INSTALLCORE}/R5CopyRules.cpp
	${INSTALLCORE}/R5InstallAccount.cpp ${INSTALLCORE}/R5InstallHash.cpp
	${INSTALLCORE}/R5EfiBoot.cpp ${INSTALLCORE}/R5SetupChoices.cpp
	${MONOCYPHER}/monocypher.c)
target_compile_options(r5_installcore PRIVATE -Wall)

add_executable(r5-bfs-copy bfs/r5_bfs_copy.cpp bfs/bfs_check.cpp)
target_include_directories(r5-bfs-copy PRIVATE ${HAIKU_INCLUDES})
# After the Haiku headers, like them: no name of a system header there.
target_compile_options(r5-bfs-copy PRIVATE -idirafter ${INSTALLCORE})
# bfs_check.cpp reads BFS's own headers (bfs.h, bfs_control.h).
set_source_files_properties(bfs/bfs_check.cpp PROPERTIES
	INCLUDE_DIRECTORIES ${BFS})
target_compile_definitions(r5-bfs-copy PRIVATE ${HAIKU_DEFINES})
target_compile_options(r5-bfs-copy PRIVATE ${HAIKU_OPTIONS})
# fs_shell_bfs and the host layer call each other.
target_link_libraries(r5-bfs-copy PRIVATE r5_installcore
	-Wl,--start-group fs_shell_bfs r5_win_host -Wl,--end-group r5_system
	-static)

# A test of fs_shell's hash table, which BFS's node and block tables use.
add_executable(r5-hash-test bfs/hash_test.cpp)
target_include_directories(r5-hash-test PRIVATE ${HAIKU_INCLUDES})
target_compile_definitions(r5-hash-test PRIVATE ${HAIKU_DEFINES})
target_compile_options(r5-hash-test PRIVATE ${HAIKU_OPTIONS})
target_link_libraries(r5-hash-test PRIVATE
	-Wl,--start-group fs_shell_bfs r5_win_host -Wl,--end-group r5_system
	-static)

# r5-room: Windows shrinks its own volume and makes R5's partition and the
# recovery partition through the Storage Management API (WMI), with the
# installer's layout from distro/installcore; and takes it back.
add_executable(r5-room storage/r5_room.cpp storage/StorageSession.cpp
	storage/RoomSpace.cpp)
target_include_directories(r5-room PRIVATE storage ${INSTALLCORE})
target_compile_options(r5-room PRIVATE -Wall)
target_link_libraries(r5-room PRIVATE r5_installcore ole32 oleaut32 wbemuuid
	-static)

# A test of the sizes: what the window offers can be made.
add_executable(r5-room-test storage/room_test.cpp storage/StorageSession.cpp
	storage/RoomSpace.cpp)
target_include_directories(r5-room-test PRIVATE storage ${INSTALLCORE})
target_compile_options(r5-room-test PRIVATE -Wall)
target_link_libraries(r5-room-test PRIVATE r5_installcore ole32 oleaut32
	wbemuuid -static)

# r5-start: R5's loader on the EFI system partition and the firmware's
# start entry, with the installer's bytes (distro/installcore/R5EfiBoot.h).
add_executable(r5-start boot/r5_start.cpp boot/Firmware.cpp
	storage/StorageSession.cpp storage/RoomSpace.cpp)
target_include_directories(r5-start PRIVATE storage ${INSTALLCORE})
target_compile_options(r5-start PRIVATE -Wall)
target_link_libraries(r5-start PRIVATE r5_installcore ole32 oleaut32 wbemuuid
	advapi32 -static)

# r5-locale: Windows' time zone (as an IANA zone, through Windows' ICU),
# keyboard layout (as an R5 keymap) and display language, for R5.
add_executable(r5-locale locale/r5_locale.cpp)
target_include_directories(r5-locale PRIVATE ${INSTALLCORE})
target_compile_options(r5-locale PRIVATE -Wall)
target_link_libraries(r5-locale PRIVATE r5_installcore -static)

# r5-check: the checks before anything is written (UEFI, the disk, BitLocker,
# Secure Boot, Fast Startup, health, room, power, a pending update); only
# reads.
add_executable(r5-check check/r5_check.cpp boot/Firmware.cpp
	storage/StorageSession.cpp storage/RoomSpace.cpp)
target_include_directories(r5-check PRIVATE storage boot ${INSTALLCORE})
target_compile_options(r5-check PRIVATE -Wall)
target_link_libraries(r5-check PRIVATE r5_installcore ole32 oleaut32 wbemuuid
	advapi32 -static)

# r5-state: the journal in %ProgramData%\R5 Setup and the RunOnce entry that
# starts R5 Setup again after a power cut (design section 5).
add_executable(r5-state state/r5_state.cpp state/SetupState.cpp
	state/UninstallEntry.cpp state/ProgramCopy.cpp)
target_compile_options(r5-state PRIVATE -Wall)
target_link_libraries(r5-state PRIVATE advapi32 shell32 ole32 -static)

# R5Setup.exe: the program (design sections 8 and 9). Its window is Win32
# with Direct2D and DirectWrite; the pebble is the generator's PNGs,
# embedded as they are, and the icon is packed from them unchanged.
set(BRAND_KIT ${CMAKE_CURRENT_SOURCE_DIR}/../../distro/artwork/brand-kit)
find_package(Python3 REQUIRED COMPONENTS Interpreter)
set(ICON_PNGS ${BRAND_KIT}/r5-symbol-16.png ${BRAND_KIT}/r5-symbol-32.png
	${BRAND_KIT}/r5-symbol-64.png ${BRAND_KIT}/r5-symbol-128.png
	${BRAND_KIT}/r5-symbol-256.png)
add_custom_command(OUTPUT ${CMAKE_CURRENT_BINARY_DIR}/R5Setup.ico
	COMMAND ${Python3_EXECUTABLE}
		${CMAKE_CURRENT_SOURCE_DIR}/tools/make_icon.py
		${CMAKE_CURRENT_BINARY_DIR}/R5Setup.ico ${ICON_PNGS}
	DEPENDS ${CMAKE_CURRENT_SOURCE_DIR}/tools/make_icon.py ${ICON_PNGS})
set_source_files_properties(app/R5Setup.rc PROPERTIES OBJECT_DEPENDS
	"${CMAKE_CURRENT_BINARY_DIR}/R5Setup.ico;${CMAKE_CURRENT_SOURCE_DIR}/app/R5Setup.manifest")

# The tools again, each with its main() renamed, for R5Setup.exe --tool
# (app/Tools.cpp). Each tool keeps its types file-local, so they do not
# meet in the one program.
add_library(tool_bfs_copy OBJECT bfs/r5_bfs_copy.cpp bfs/bfs_check.cpp)
target_include_directories(tool_bfs_copy PRIVATE ${HAIKU_INCLUDES})
target_compile_options(tool_bfs_copy PRIVATE -idirafter ${INSTALLCORE})
target_compile_definitions(tool_bfs_copy PRIVATE ${HAIKU_DEFINES}
	main=r5_bfs_copy_main)
target_compile_options(tool_bfs_copy PRIVATE ${HAIKU_OPTIONS})

set(TOOL_INCLUDES storage boot ${INSTALLCORE})
foreach(tool room start locale check state)
	if(tool STREQUAL "room")
		set(source storage/r5_room.cpp)
	elseif(tool STREQUAL "start")
		set(source boot/r5_start.cpp)
	elseif(tool STREQUAL "locale")
		set(source locale/r5_locale.cpp)
	elseif(tool STREQUAL "check")
		set(source check/r5_check.cpp)
	else()
		set(source state/r5_state.cpp)
	endif()
	add_library(tool_${tool} OBJECT ${source})
	target_include_directories(tool_${tool} PRIVATE ${TOOL_INCLUDES})
	target_compile_definitions(tool_${tool} PRIVATE main=r5_${tool}_main)
	target_compile_options(tool_${tool} PRIVATE -Wall)
endforeach()

# XZ Embedded (0BSD, the xz project's small decoder) unpacks the release's
# .iso.xz (design section 4). Not copied into the repository: the build
# takes it from the project at a fixed commit, tag v2024-12-30.
include(FetchContent)
FetchContent_Declare(xz_embedded
	GIT_REPOSITORY https://github.com/tukaani-project/xz-embedded.git
	GIT_TAG ae63ae3a36ed01724674e8f3d750dc47bf125410)
FetchContent_MakeAvailable(xz_embedded)
set(XZ ${xz_embedded_SOURCE_DIR})
add_library(xz_embedded STATIC ${XZ}/linux/lib/xz/xz_crc32.c
	${XZ}/linux/lib/xz/xz_crc64.c ${XZ}/linux/lib/xz/xz_dec_lzma2.c
	${XZ}/linux/lib/xz/xz_dec_stream.c)
target_include_directories(xz_embedded PUBLIC ${XZ}/linux/include/linux
	PRIVATE ${XZ}/userspace)
target_compile_definitions(xz_embedded PUBLIC XZ_USE_CRC64 XZ_DEC_ANY_CHECK)

add_library(tool_download OBJECT download/r5_download.cpp)
target_include_directories(tool_download PRIVATE download system)
target_compile_definitions(tool_download PRIVATE main=r5_download_main)
target_compile_options(tool_download PRIVATE -Wall)

add_executable(R5Setup WIN32 app/main.cpp app/Entry.cpp app/SetupWindow.cpp
	app/SetupFlow.cpp app/Painter.cpp app/Tools.cpp app/R5Setup.rc
	storage/StorageSession.cpp storage/RoomSpace.cpp boot/Firmware.cpp
	state/SetupState.cpp state/UninstallEntry.cpp state/ProgramCopy.cpp
	$<TARGET_OBJECTS:tool_bfs_copy> $<TARGET_OBJECTS:tool_room>
	$<TARGET_OBJECTS:tool_start> $<TARGET_OBJECTS:tool_locale>
	$<TARGET_OBJECTS:tool_check> $<TARGET_OBJECTS:tool_state>
	$<TARGET_OBJECTS:tool_download> download/Download.cpp
	${MONOCYPHER}/monocypher-ed25519.c)
# windres finds the icon, the manifest and the PNGs through these folders.
target_include_directories(R5Setup PRIVATE app storage boot state download
	${INSTALLCORE} ${MONOCYPHER} ${CMAKE_CURRENT_BINARY_DIR} ${BRAND_KIT}
	${CMAKE_CURRENT_SOURCE_DIR}/../../distro/release)
target_compile_definitions(R5Setup PRIVATE _WIN32_WINNT=0x0A00
	WINVER=0x0A00)
target_compile_options(R5Setup PRIVATE -Wall -municode)
target_link_options(R5Setup PRIVATE -municode -Wl,--entry,r5_setup_entry)
# Only DLLs that Windows always takes from System32 (its KnownDLLs), as the
# build checks: the others go through R5_SYSTEM_CALL(). windowscodecs is here
# for its GUIDs.
target_link_libraries(R5Setup PRIVATE r5_installcore xz_embedded comdlg32
	-Wl,--start-group fs_shell_bfs r5_win_host -Wl,--end-group r5_system
	windowscodecs wbemuuid ole32 oleaut32 uuid shell32 advapi32 user32 gdi32
	-static)
