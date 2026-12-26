<!-- SPDX-FileCopyrightText: 2026 R5 Operating System Contributors -->
<!-- SPDX-License-Identifier: MIT -->
# PhotoGrabber for R5

PhotoGrabber by Jan-Rixt Van Hoye, enhanced for R5 Operating System. The program is written again, the part that talks to the camera too: no code or picture of PhotoGrabber 2.3.4 is in it. The name and the idea come from PhotoGrabber.

| File | What it is |
|---|---|
| `photograbber.ref` | where PhotoGrabber is, and the HaikuPorts recipe that the package takes the place of |
| `src/Ptp.cpp` | the Picture Transfer Protocol; plain C++ |
| `src/Photo.cpp` | names of files, days, and the small picture in a JPEG file; plain C++ |
| `src/Camera.cpp` | a memory card, and a camera on USB (USB Kit), which the system does not allow yet |
| `src/CameraRoster.cpp` | which cameras and cards there are |
| `src/CameraWorker.cpp` | the thread that reads, copies and deletes |
| `src/PhotoGrid.cpp`, `src/GrabberWindow.cpp` | the window |
| `tests/run.sh` | tests `Ptp.cpp` and `Photo.cpp` on the build computer |
| `locales/` | the translations |
| `build-photograbber.sh` | builds the package, in WSL, after a Haiku build |

## Where the photos come from

A memory card or another disk with photos: every volume with a `DCIM` folder.

A camera or phone on USB does not work yet. The code for it is here (PTP: an interface of class 6, subclass 1, protocol 1), but `usb_raw` lets only root transfer data (`docs/MULTIUSER.md`, `bus/usb/*`). Until the system has an exception for this class of interface, the window says "This camera cannot be read". That exception is [r5os#6037](https://github.com/r5-operating-system/r5os/issues/6037).

## Copying

Photos go to `Pictures/<year>-<month>-<day>` in the person's home. While a photo is copied, its file is hidden and ends in `.part`. It gets its own name after all of it has been written to the disk and the size is right. An existing file is not replaced: the new one is called `IMG_1 2.JPG`.

`PhotoGrabber copied photos` in the settings folder has a line for each photo that was copied: size, time and name. Such a photo is lighter in the window and is not selected.

The name of a file comes from the camera. `safe_file_name()` takes out everything that could make it another folder or a hidden file.

Stop waits for the photo that is being copied. Closing the window does not; the hidden file is then removed, and a camera on USB may have to be connected again.
