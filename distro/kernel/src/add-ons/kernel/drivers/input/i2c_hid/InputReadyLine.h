/*
 * Copyright 2026, Haiku, Inc. All rights reserved.
 * Distributed under the terms of the MIT license.
 * SPDX-License-Identifier: MIT
 */
#ifndef I2C_HID_INPUT_READY_LINE_H
#define I2C_HID_INPUT_READY_LINE_H


#include <ACPI.h>
#include <OS.h>


// The interrupt line of an I2C HID device, read as a level. The device
// asserts the line while an input report is ready. Some devices return
// their last report again when the host reads the input register while
// no report is ready.
class InputReadyLine {
public:
								InputReadyLine();
								~InputReadyLine();

			status_t			Init(acpi_module_info* acpi,
									acpi_handle device);

			bool				IsAsserted() const;

			// SPDX-SnippetBegin
			// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
			// SPDX-License-Identifier: MIT
			void				Suspend();
			void				Resume();
			// SPDX-SnippetEnd

private:
			// SPDX-SnippetBegin
			// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
			// SPDX-License-Identifier: MIT
			status_t			_InitGroupedPad(acpi_module_info* acpi,
									const char* controller, uint16 gpio,
									bool activeLow, uint32 index);
			// SPDX-SnippetEnd

			area_id				fArea;
			volatile uint32*	fPadConfig;
			uint32				fStateMask;
			bool				fActiveLow;
			// SPDX-SnippetBegin
			// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
			// SPDX-License-Identifier: MIT
			uint32				fSavedCount;
			uint32				fSaved[2];
				// the configuration of an Intel pad while the computer sleeps
			// SPDX-SnippetEnd
};


#endif // I2C_HID_INPUT_READY_LINE_H
