/*
 * SPDX-FileCopyrightText: 2026 R5OS Contributors
 * SPDX-License-Identifier: MIT
 */
#ifndef ODT_TRANSLATOR_H
#define ODT_TRANSLATOR_H


#include <Translator.h>
#include <TranslatorFormats.h>


#define ODT_TRANSLATOR_VERSION	B_TRANSLATION_MAKE_VERSION(1, 0, 0)


class ODTTranslator : public BTranslator {
public:
								ODTTranslator();

	virtual	const char*			TranslatorName() const;
	virtual	const char*			TranslatorInfo() const;
	virtual	int32				TranslatorVersion() const;

	virtual	const translation_format* InputFormats(int32* _count) const;
	virtual	const translation_format* OutputFormats(int32* _count) const;

	virtual	status_t			Identify(BPositionIO* source,
									const translation_format* format,
									BMessage* extension, translator_info* info,
									uint32 outType);
	virtual	status_t			Translate(BPositionIO* source,
									const translator_info* info,
									BMessage* extension, uint32 outType,
									BPositionIO* target);

protected:
	virtual						~ODTTranslator();
};


#endif	// ODT_TRANSLATOR_H
