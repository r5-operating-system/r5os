/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 */
#ifndef WRITAN_FILE_FILTERS_H
#define WRITAN_FILE_FILTERS_H


#include <FilePanel.h>


namespace Writan {


// The file panels show folders and the files Writan can use: documents a
// translator turns into an R5 document, or pictures. The filters are not
// owned by the panel; these live as long as Writan.
BRefFilter* document_ref_filter();
BRefFilter* image_ref_filter();


}	// namespace Writan


#endif	// WRITAN_FILE_FILTERS_H
