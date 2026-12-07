/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * R5's one addition to miniz (README.R5.md), in miniz.c because it needs
 * miniz's own state.
 */
#ifndef MINIZ_R5_H
#define MINIZ_R5_H


#include "miniz.h"


#ifdef __cplusplus
extern "C" {
#endif

/* Sets "version made by" and the external attributes (the Unix mode in the
   high 16 bits) of the entry added last to a zip being written. */
mz_bool r5_zip_set_last_attributes(mz_zip_archive *pZip, mz_uint16 made_by,
	mz_uint32 attributes);

#ifdef __cplusplus
}
#endif


#endif	/* MINIZ_R5_H */
