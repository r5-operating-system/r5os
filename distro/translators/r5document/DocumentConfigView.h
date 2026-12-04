/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 */
#ifndef DOCUMENT_CONFIG_VIEW_H
#define DOCUMENT_CONFIG_VIEW_H


#include <View.h>


// The view a document translator shows in DataTranslations: its name, its
// version and the code it is built on, as Haiku's RTF and STXT
// translators do. The translators have nothing to set.
class DocumentConfigView : public BView {
public:
								DocumentConfigView(const char* title,
									int32 version, const char* credits);
	virtual						~DocumentConfigView();
};


#endif	// DOCUMENT_CONFIG_VIEW_H
