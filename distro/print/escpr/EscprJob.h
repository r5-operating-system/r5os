/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 */
#ifndef ESCPR_JOB_H
#define ESCPR_JOB_H

/*!	The few calls the Epson Inkjet driver makes into Epson's ESC/P-R library
	(EscprJob.c, README.R5.md). One job at a time: escpr_r5_job_start()
	waits until an earlier job has ended.
*/

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef int32_t (*escpr_r5_writer)(void* cookie, const uint8_t* data,
	uint32_t length);
	// 0 when all of \a data went to the printer

typedef struct escpr_r5_job {
	const char*	paper;
		// the page size name of Epson's PPD files: "A4", "Letter",
		// "4X6FULL", "ENV10", ... (EscprJob.c); unknown names print on A4
	const char*	mediaType;
		// the media name of Epson's PPD files: "PLAIN", "LCPP", "PMPHOTO",
		// "PSGLOS", "PMMATT", "PLATINA", "SFINE", "ENV"
	const char*	quality;
		// "STANDARD" or "HIGH", as the PPD files name them per paper
	int			grayscale;
		// black ink only
	int			brightness;
	int			contrast;
	int			saturation;
		// -50 to 50; 0 changes nothing
	escpr_r5_writer	writer;
	void*		cookie;
} escpr_r5_job;

/*!	Starts a job at 360 dpi with 3 mm borders. \a width and \a height get
	the printable area in pixels: every page is that many lines of that
	many RGB pixels. 0 on success, else the library's (negative) error.
*/
int32_t	escpr_r5_job_start(const escpr_r5_job* job, uint32_t* width,
			uint32_t* height);
int32_t	escpr_r5_page_start(void);
	// \a rgb is one line of width * 3 bytes
int32_t	escpr_r5_page_line(const uint8_t* rgb, uint32_t width);
int32_t	escpr_r5_page_end(void);
	// Always call it after a successful escpr_r5_job_start().
int32_t	escpr_r5_job_end(int aborted);

#ifdef __cplusplus
}
#endif

#endif
