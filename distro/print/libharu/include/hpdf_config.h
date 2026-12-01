/*
 * R5: the configuration CMake would write from hpdf_config.h.cmake.
 * libharu is built into the PDF Writer printer driver (distro/print).
 */
#ifndef _HPDF_CONFIG_H
#define _HPDF_CONFIG_H

/* zlib compresses the page streams. */
#define LIBHPDF_HAVE_ZLIB 1

/* libpng: PDF Writer hands pictures over as PNG files. */
#define LIBHPDF_HAVE_LIBPNG 1

#endif /* _HPDF_CONFIG_H */
