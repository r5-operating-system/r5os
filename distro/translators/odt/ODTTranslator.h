/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 */
#ifndef ODT_TRANSLATOR_H
#define ODT_TRANSLATOR_H


#include "BaseTranslator.h"


#define ODT_TRANSLATOR_VERSION	B_TRANSLATION_MAKE_VERSION(1, 1, 0)


// On BaseTranslator, as Haiku's STXT translator: the settings file and the
// view in DataTranslations come from there.
class ODTTranslator : public BaseTranslator {
public:
								ODTTranslator();

	virtual	status_t			DerivedIdentify(BPositionIO* source,
									const translation_format* format,
									BMessage* extension, translator_info* info,
									uint32 outType);
	virtual	status_t			DerivedTranslate(BPositionIO* source,
									const translator_info* info,
									BMessage* extension, uint32 outType,
									BPositionIO* target, int32 baseType);
	virtual	BView*				NewConfigView(TranslatorSettings* settings);

protected:
	virtual						~ODTTranslator();
};


#endif	// ODT_TRANSLATOR_H
