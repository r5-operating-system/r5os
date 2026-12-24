// SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
//
// The time zone's own lock is not part of the locale test.
extern "C" {
inline void __time_zone_before_fork() {}
inline void __time_zone_after_fork_parent() {}
inline void __time_zone_after_fork_child() {}
}
