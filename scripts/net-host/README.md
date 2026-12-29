<!-- SPDX-FileCopyrightText: 2026 R5 Operating System Contributors -->
<!-- SPDX-License-Identifier: MIT -->
# Network code on Linux, against a made-up server

A program that reads what a server sends has to survive a broken or hostile one. This folder compiles R5's real `BHttpRequest` and `BJson` for Linux, so that such a program can be tested without a build of R5.

| File | What it is |
|---|---|
| `build.sh` | `net_host_build <program> <sources>`, sourced by a test |
| `HostParts.cpp`, `HostParts.h`, `include/` | small replacements for sockets, threads, the key store and the browser |
| `fake_mastodon.py` | the made-up server on `127.0.0.1`; the name in the header `Host` decides how it behaves |
| `online_test.cpp` | the test of `libr5online.so`, started by `scripts/test-online.sh` |

A name that ends in `.example` reaches the made-up server, `nowhere.example` does not exist and `badcert.example` has a refused certificate. There is no TLS here. A thread gets 256 KB of stack, as in R5, so a stack that is used up shows here too. No server of anybody is contacted.
