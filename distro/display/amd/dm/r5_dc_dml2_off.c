/*
 * SPDX-License-Identifier: MIT
 * Copyright 2026 R5OS Contributors
 *
 * libr5display_amd: DML2, Display Core's newer bandwidth model, is for DCN
 * 3.2 and later; DCN 2.1 uses DML1, which R5 builds. Display Core's state
 * code still frees and copies the (absent) DML2 context of every state, so
 * these accept "none" and stop the engine for anything else.
 */
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>

struct dml2_context;


static void
r5_dml2_missing(const char *name)
{
	fprintf(stderr, "r5 display: %s needs DML2, which DCN 2.1 does not use\n",
		name);
	abort();
}


void
dml2_destroy(struct dml2_context *dml2)
{
	if (dml2 != NULL)
		r5_dml2_missing("dml2_destroy");
}


void
dml2_copy(struct dml2_context *dst, struct dml2_context *src)
{
	if (dst != NULL || src != NULL)
		r5_dml2_missing("dml2_copy");
}


bool
dml2_create_copy(struct dml2_context **dst, struct dml2_context *src)
{
	if (src != NULL)
		r5_dml2_missing("dml2_create_copy");
	*dst = NULL;
	return true;
}
