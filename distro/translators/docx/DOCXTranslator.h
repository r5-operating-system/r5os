/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 */
#ifndef DOCX_TRANSLATOR_H
#define DOCX_TRANSLATOR_H


#include <Translator.h>
#include <TranslatorFormats.h>


#define DOCX_TRANSLATOR_VERSION	B_TRANSLATION_MAKE_VERSION(1, 0, 0)


class DOCXTranslator : public BTranslator {
public:
								DOCXTranslator();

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
	virtual						~DOCXTranslator();
};


#endif	// DOCX_TRANSLATOR_H
