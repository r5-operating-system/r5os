/*
 * SPDX-FileCopyrightText: 2002-2016 Seiko Epson Corporation
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: GPL-2.0-or-later
 *
 * The job set-up and the per-page calls of src/filter.c of
 * epson-inkjet-printer-escpr 1.8.10 ("Epson Inkjet Printer Driver (ESC/P-R)
 * for Linux, Copyright (C) Seiko Epson Corporation 2002-2016", GNU General
 * Public License version 2 or later), rewritten on 9 Dec 2026 for the R5
 * Operating System printer driver add-on: the raster comes from
 * GraphicsDriver instead of stdin, the data goes to escpr_r5_write()
 * instead of stdout, and the media names come from the R5 job settings
 * instead of the CUPS command line.
 *
 * This program is free software; you can redistribute it and/or modify it
 * under the terms of the GNU General Public License as published by the
 * Free Software Foundation; either version 2 of the License, or (at your
 * option) any later version. It is distributed WITHOUT ANY WARRANTY; see
 * the GNU General Public License (COPYING) for more details.
 */

#include "EscprJob.h"

#include <pthread.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>

#include "epson-protocol.h"
#include "epson-escpr-api.h"
#include "epson-escpr-mem.h"
#include "epson-escpr-media.h"
#include "epson-escpr-pvt.h"
#include "epson-escpr-services.h"

#ifndef ESCPR_HEADER_LENGTH
#define ESCPR_HEADER_LENGTH		10	/* ESC + CLASS + ParamLen + CmdName */
#endif
#ifndef ESCPR_SEND_DATA_LENGTH
#define ESCPR_SEND_DATA_LENGTH	7
#endif

/* The library's state, as src/filter.c uses it. */
extern EPS_INT32		libStatus;
extern EPS_PRINT_JOB	printJob;
extern EPS_UINT32		sendDataBufSize;
extern EPS_UINT8*		sendDataBuf;
extern EPS_UINT32		tmpLineBufSize;
extern EPS_UINT8*		tmpLineBuf;
extern EPS_CMN_FUNC		epsCmnFnc;
extern EPS_JOB_FUNCS	jobFnc;

extern EPS_ERR_CODE SetupJobAttrib(const EPS_JOB_ATTRIB*);
extern EPS_ERR_CODE SendStartJob(EPS_BOOL);
extern EPS_ERR_CODE PrintBand(const EPS_UINT8*, EPS_UINT32, EPS_UINT32*);

/* The library keeps one job in globals: one job at a time. */
static pthread_mutex_t sJobLock = PTHREAD_MUTEX_INITIALIZER;
static int sJobActive = 0;
static int sPageActive = 0;
static EPS_PRINTER_INN sPrinter;
static escpr_r5_writer sWriter = NULL;
static void* sCookie = NULL;


/* Where SendCommand() puts the data (lib/epson-escpr-api.c, R5_ESCPR). */
EPS_INT32
escpr_r5_write(const EPS_UINT8* data, EPS_UINT32 length)
{
	if (sWriter == NULL)
		return -1;
	return sWriter(sCookie, data, length) == 0 ? 0 : -1;
}


/* The platform functions (src/linux_cmn.c). */
static void*
r5_mem_alloc(size_t size)
{
	return malloc(size);
}


static void
r5_mem_free(void* block)
{
	free(block);
}


static EPS_INT32
r5_sleep(EPS_UINT32 microseconds)
{
	usleep(microseconds);
	return 0;
}


static EPS_UINT32
r5_get_time(void)
{
	struct timespec now;
	if (clock_gettime(CLOCK_MONOTONIC, &now) != 0)
		return 0;
	return (EPS_UINT32)(now.tv_sec * 1000 + now.tv_nsec / 1000000);
}


static EPS_UINT32
r5_get_local_time(EPS_LOCAL_TIME* epsTime)
{
	time_t now = time(NULL);
	struct tm local;
	if (epsTime == NULL || localtime_r(&now, &local) == NULL)
		return 0;
	epsTime->year = (EPS_UINT16)(local.tm_year + 1900);
	epsTime->mon = (EPS_UINT8)(local.tm_mon + 1);
	epsTime->day = (EPS_UINT8)local.tm_mday;
	epsTime->hour = (EPS_UINT8)local.tm_hour;
	epsTime->min = (EPS_UINT8)local.tm_min;
	epsTime->sec = (EPS_UINT8)local.tm_sec;
	return 0;
}


static EPS_INT32
r5_lock_sync(void)
{
	/* sJobLock already keeps one job at a time. */
	return 0;
}


static EPS_INT32
r5_unlock_sync(void)
{
	return 0;
}


/* src/filter.c: epsInitLib() */
static void
init_lib(void)
{
	EPS_CMN_FUNC functions;
	memset(&functions, 0, sizeof(functions));
	functions.version = EPS_CMNFUNC_VER_CUR;
	functions.findCallback = NULL;
	functions.memAlloc = &r5_mem_alloc;
	functions.memFree = &r5_mem_free;
	functions.sleep = &r5_sleep;
	functions.getTime = &r5_get_time;
	functions.getLocalTime = &r5_get_local_time;
	functions.lockSync = &r5_lock_sync;
	functions.unlockSync = &r5_unlock_sync;
	functions.stateCallback = NULL;
	memcpy(&epsCmnFnc, &functions, sizeof(EPS_CMN_FUNC));
}


/* src/filter.c: epsInitJob(), with one printer kept here instead of a
   malloc() that was never freed. */
static void
init_job(void)
{
	memset(&printJob, 0, sizeof(EPS_PRINT_JOB));
	memset(&sPrinter, 0, sizeof(sPrinter));
	printJob.printer = &sPrinter;

	printJob.jobStatus = EPS_STATUS_NOT_INITIALIZED;
	printJob.pageStatus = EPS_STATUS_NOT_INITIALIZED;
	printJob.findStatus = EPS_STATUS_NOT_INITIALIZED;
	printJob.bComm = TRUE;
	printJob.platform = 0x04;
		/* what src/filter.c sends ("linux") */

	libStatus = EPS_STATUS_NOT_INITIALIZED;
	sendDataBufSize = 0;
	sendDataBuf = NULL;
	tmpLineBufSize = 0;
	tmpLineBuf = NULL;

	printJob.contData.sendData = NULL;
	printJob.contData.sendDataSize = 0;

	obsClear();
	memInspectEndian();

	libStatus = EPS_STATUS_INITIALIZED;
	sPrinter.language = EPS_LANG_ESCPR;
}


/* src/filter.c: epsInitVariable() */
static EPS_ERR_CODE
init_buffers(void)
{
	sendDataBufSize = (EPS_UINT32)(ESCPR_HEADER_LENGTH + ESCPR_SEND_DATA_LENGTH
		+ (printJob.printableAreaWidth * printJob.bpp));
	sendDataBuf = (EPS_UINT8*)EPS_ALLOC(sendDataBufSize);
	if (sendDataBuf == NULL) {
		sendDataBufSize = 0;
		return EPS_ERR_MEMORY_ALLOCATION;
	}
	memset(sendDataBuf, 0xFF, sendDataBufSize);

	tmpLineBufSize = (EPS_UINT32)(printJob.printableAreaWidth * printJob.bpp)
		+ 256;
	tmpLineBuf = (EPS_UINT8*)EPS_ALLOC(tmpLineBufSize);
	if (tmpLineBuf == NULL) {
		tmpLineBufSize = 0;
		return EPS_ERR_MEMORY_ALLOCATION;
	}
	memset(tmpLineBuf, 0xFF, tmpLineBufSize);
	return EPS_ERR_NONE;
}


/* The page sizes of Epson's XP-2200 series PPD
   (ppd/Epson-XP-2200_Series-epson-escpr-en.ppd, "*PageSize") and the size
   IDs src/optBase.h and src/pipsDef.h give them. */
static const struct {
	const char*	name;
	EPS_INT32	id;
} kSizes[] = {
	{ "A4", EPS_MSID_A4 },
	{ "Letter", EPS_MSID_LETTER },
	{ "Legal", EPS_MSID_LEGAL },
	{ "A5", EPS_MSID_A5 },
	{ "A6", EPS_MSID_A6 },
	{ "B5", EPS_MSID_B5 },
	{ "B6", EPS_MSID_B6 },
	{ "16K", EPS_MSID_16K },
	{ "4X6FULL", EPS_MSID_4X6 },
	{ "2L", EPS_MSID_2L },
	{ "L", EPS_MSID_L },
	{ "INDEX5", EPS_MSID_5X8 },
	{ "8x10", EPS_MSID_8X10 },
	{ "4X7", EPS_MSID_HIVISION },
	{ "Postcard", EPS_MSID_POSTCARD },
	{ "ENV10", EPS_MSID_ENV_10_P },
	{ "EnvDL", EPS_MSID_ENV_DL_P },
	{ "ENVC6", EPS_MSID_ENV_C6_P }
};


static EPS_INT32
paper_id(const char* paper)
{
	size_t i;
	for (i = 0; paper != NULL && i < sizeof(kSizes) / sizeof(kSizes[0]); i++) {
		if (strcmp(paper, kSizes[i].name) == 0)
			return kSizes[i].id;
	}
	return EPS_MSID_A4;
}


/* The media names and qualities of Epson's PPD files (for example
   ppd/Epson-XP-2200_Series-epson-escpr-en.ppd, "*MediaType") and the
   media IDs of src/optBase.h. On plain paper and envelopes "Standard" is
   NORMAL; on the glossy photo papers the PPD calls DRAFT "Standard" and
   NORMAL "High". */
static const struct {
	const char*	name;
	EPS_INT32	id;
	EPS_UINT32	standard;
	EPS_UINT32	high;
} kMedia[] = {
	{ "PLAIN", EPS_MTID_PLAIN, EPS_MQID_NORMAL, EPS_MQID_HIGH },
	{ "SFINE", EPS_MTID_PHOTOINKJET2, EPS_MQID_NORMAL, EPS_MQID_HIGH },
	{ "PMMATT", EPS_MTID_MATTE, EPS_MQID_NORMAL, EPS_MQID_HIGH },
	{ "PLATINA", EPS_MTID_PLATINA, EPS_MQID_NORMAL, EPS_MQID_HIGH },
	{ "PMPHOTO", EPS_MTID_PGPHOTO, EPS_MQID_DRAFT, EPS_MQID_NORMAL },
	{ "PSGLOS", EPS_MTID_PSPHOTO, EPS_MQID_DRAFT, EPS_MQID_NORMAL },
	{ "LCPP", EPS_MTID_LCPP, EPS_MQID_DRAFT, EPS_MQID_NORMAL },
	{ "ENV", EPS_MTID_ENVELOPE, EPS_MQID_NORMAL, EPS_MQID_HIGH }
};


/* SPDX-SnippetBegin
 * SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT */
/* The library refuses a job with a value outside this range. */
static EPS_INT8
adjustment(int value)
{
	if (value < -50)
		return -50;
	return value > 50 ? 50 : (EPS_INT8)value;
}
/* SPDX-SnippetEnd */


int32_t
escpr_r5_job_start(const escpr_r5_job* job, uint32_t* width, uint32_t* height)
{
	EPS_JOB_ATTRIB attr;
	EPS_ERR_CODE err;
	size_t i;
	size_t media = 0;
	int high;

	if (job == NULL || job->writer == NULL || width == NULL || height == NULL)
		return EPS_ERR_INV_ARG_JOB_ATTRIB;

	pthread_mutex_lock(&sJobLock);
	sWriter = job->writer;
	sCookie = job->cookie;
	sJobActive = 1;
	sPageActive = 0;

	for (i = 0; i < sizeof(kMedia) / sizeof(kMedia[0]); i++) {
		if (job->mediaType != NULL && strcmp(job->mediaType, kMedia[i].name) == 0)
			media = i;
	}
	high = job->quality != NULL && strcmp(job->quality, "HIGH") == 0;

	/* src/filter.c: main() and set_pips_parameter() */
	memset(&attr, 0, sizeof(attr));
	attr.version = EPS_JOB_ATTRIB_VER_4;
	attr.colorPlane = EPS_CP_FULLCOLOR;
	attr.mediaSizeIdx = paper_id(job->paper);
	attr.mediaTypeIdx = kMedia[media].id;
	attr.printLayout = EPS_MLID_BORDERS;
	attr.printQuality = high ? kMedia[media].high : kMedia[media].standard;
	attr.colorMode = job->grayscale ? EPS_CM_MONOCHROME : EPS_CM_COLOR;
	attr.inputResolution = EPS_IR_360X360;
	attr.duplex = EPS_DUPLEX_NONE;
	attr.paperSource = EPS_MPID_AUTO;
	/* SPDX-SnippetBegin
	 * SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	 * SPDX-License-Identifier: MIT */
	attr.brightness = adjustment(job->brightness);
	attr.contrast = adjustment(job->contrast);
	attr.saturation = adjustment(job->saturation);
	/* SPDX-SnippetEnd */
	attr.quietmode = 0;
	attr.apfAutoCorrect = EPS_APF_ACT_STANDARD;
	attr.sharpness = 0;
	attr.paletteSize = 0;
	attr.paletteData = NULL;
	attr.copies = 1;
	attr.feedDirection = EPS_FEEDDIR_PORTRAIT;
	attr.printDirection = 0;
	attr.pageNum = 2;
		/* The page count is not known ahead (GraphicsDriver streams the
		   pages); 2 is what epson-escpr-wrapper sends while more pages may
		   follow. */

	init_lib();
	init_job();

	err = SetupJobAttrib(&attr);
	if (err == EPS_ERR_NONE)
		err = init_buffers();
	if (err == EPS_ERR_NONE) {
		sPrinter.language = EPS_LANG_ESCPR;
		sPrinter.protocol = EPS_PROTOCOL_LPR;
		printJob.printer = &sPrinter;
		err = prtSetupJobFunctions(printJob.printer, &jobFnc);
	}
	if (err == EPS_ERR_NONE)
		err = SendStartJob(FALSE);
	if (err != EPS_ERR_NONE) {
		EPS_SAFE_RELEASE(sendDataBuf);
		EPS_SAFE_RELEASE(tmpLineBuf);
		sendDataBufSize = 0;
		tmpLineBufSize = 0;
		printJob.jobStatus = EPS_STATUS_NOT_INITIALIZED;
		sJobActive = 0;
		sWriter = NULL;
		sCookie = NULL;
		pthread_mutex_unlock(&sJobLock);
		return err;
	}

	printJob.jobStatus = EPS_STATUS_ESTABLISHED;
	*width = printJob.printableAreaWidth;
	*height = printJob.printableAreaHeight;
	return 0;
}


int32_t
escpr_r5_page_start(void)
{
	EPS_ERR_CODE err;
	if (!sJobActive || sPageActive)
		return EPS_ERR_JOB_NOT_INITIALIZED;
	/* src/filter.c sends 2 for a page that more pages may follow */
	err = epsStartPage(NULL, 2);
	if (err != EPS_ERR_NONE)
		return err;
	printJob.verticalOffset = 0;
	sPageActive = 1;
	return 0;
}


int32_t
escpr_r5_page_line(const uint8_t* rgb, uint32_t width)
{
	EPS_UINT32 lines = 1;
	if (!sPageActive)
		return EPS_ERR_PAGE_NOT_INITIALIZED;
	/* src/filter.c: PrintBand(bandBmp.bits, bandBmp.widthBytes, ...) with
	   one line of RGB pixels */
	return PrintBand(rgb, width, &lines);
}


int32_t
escpr_r5_page_end(void)
{
	EPS_ERR_CODE err;
	if (!sPageActive)
		return EPS_ERR_PAGE_NOT_INITIALIZED;
	sPageActive = 0;
	err = epsEndPage(FALSE);
	return err;
}


int32_t
escpr_r5_job_end(int aborted)
{
	EPS_ERR_CODE err;
	if (!sJobActive)
		return 0;
	if (sPageActive) {
		/* src/filter.c ends the page of a cancelled job first */
		epsEndPage(FALSE);
		sPageActive = 0;
	}
	(void)aborted;
	err = epsEndJob();
	/* epsEndJob() frees sendDataBuf and tmpLineBuf */
	sJobActive = 0;
	sWriter = NULL;
	sCookie = NULL;
	pthread_mutex_unlock(&sJobLock);
	return err;
}
