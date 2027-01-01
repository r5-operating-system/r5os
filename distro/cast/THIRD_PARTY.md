# Third-party code in cast_server

## Open Screen (BSD-3-Clause)

The numbers of the fields of a message (`kField…` in `CastMessage.cpp`) come
from `cast/common/channel/proto/cast_channel.proto` of Open Screen, commit
`7113726c`. No other code of it is used.

- https://chromium.googlesource.com/openscreen/
- Copyright 2019 The Chromium Authors. The licence text is
  `LICENSES/BSD-3-Clause.txt`.

## Read, not copied

- pychromecast (MIT), for the order of the messages:
  https://github.com/home-assistant-libs/pychromecast
- catt (BSD-2-Clause), for what a device asks of the file server:
  https://github.com/skorokithakis/catt

Google's Cast SDK is not used.

Chromecast and Google Cast are trademarks of Google LLC.
