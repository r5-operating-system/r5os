/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 */


#include "FileFilters.h"

#include <set>
#include <string>
#include <string.h>

#include <Autolock.h>
#include <Locker.h>
#include <Node.h>
#include <String.h>
#include <TranslatorRoster.h>

#include <document/DocumentDefs.h>


namespace Writan {


static bool
is_folder(const BNode* node)
{
	// A link is shown too: it may point at a folder or a document.
	return node != NULL && (node->IsDirectory() || node->IsSymLink());
}


static bool
is_untyped(const char* mimeType)
{
	return mimeType == NULL || mimeType[0] == '\0'
		|| strcmp(mimeType, "application/octet-stream") == 0;
}


class DocumentRefFilter : public BRefFilter {
public:
								DocumentRefFilter();

	virtual	bool				Filter(const entry_ref* ref, BNode* node,
									struct stat_beos* stat,
									const char* mimeType);

private:
			void				_CollectTypes();

			BLocker				fLock;
			bool				fCollected;
			std::set<std::string> fTypes;
};


DocumentRefFilter::DocumentRefFilter()
	:
	fLock("writan document filter"),
	fCollected(false)
{
}


/*!	The MIME types of every input of a translator that writes the R5
	document format, asked once from the Translation Kit.
*/
void
DocumentRefFilter::_CollectTypes()
{
	fTypes.insert(R5_DOCUMENT_MIME_TYPE);
	BTranslatorRoster* roster = BTranslatorRoster::Default();
	translator_id* translators = NULL;
	int32 count = 0;
	if (roster->GetAllTranslators(&translators, &count) != B_OK)
		return;
	for (int32 i = 0; i < count; i++) {
		const translation_format* outputs = NULL;
		int32 outputCount = 0;
		if (roster->GetOutputFormats(translators[i], &outputs, &outputCount)
				!= B_OK)
			continue;
		bool writesDocument = false;
		for (int32 o = 0; o < outputCount; o++) {
			if (outputs[o].type == BDocumentKit::R5_DOCUMENT_FORMAT)
				writesDocument = true;
		}
		if (!writesDocument)
			continue;
		const translation_format* inputs = NULL;
		int32 inputCount = 0;
		if (roster->GetInputFormats(translators[i], &inputs, &inputCount)
				!= B_OK)
			continue;
		for (int32 n = 0; n < inputCount; n++) {
			if (inputs[n].MIME[0] != '\0')
				fTypes.insert(inputs[n].MIME);
		}
	}
	delete[] translators;
}


bool
DocumentRefFilter::Filter(const entry_ref* ref, BNode* node,
	struct stat_beos* stat, const char* mimeType)
{
	(void)ref;
	(void)stat;
	if (is_folder(node))
		return true;
	if (is_untyped(mimeType))
		return true;
	BAutolock locker(fLock);
	if (!fCollected) {
		_CollectTypes();
		fCollected = true;
	}
	return fTypes.find(mimeType) != fTypes.end();
}


class ImageRefFilter : public BRefFilter {
public:
	virtual	bool				Filter(const entry_ref* ref, BNode* node,
									struct stat_beos* stat,
									const char* mimeType);
};


bool
ImageRefFilter::Filter(const entry_ref* ref, BNode* node,
	struct stat_beos* stat, const char* mimeType)
{
	(void)ref;
	(void)stat;
	if (is_folder(node) || is_untyped(mimeType))
		return true;
	return strncmp(mimeType, "image/", 6) == 0;
}


BRefFilter*
document_ref_filter()
{
	static DocumentRefFilter sFilter;
	return &sFilter;
}


BRefFilter*
image_ref_filter()
{
	static ImageRefFilter sFilter;
	return &sFilter;
}


}	// namespace Writan
