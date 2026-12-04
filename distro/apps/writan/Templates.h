/*
 * SPDX-FileCopyrightText: 2026 R5OS Contributors
 * SPDX-License-Identifier: MIT
 */
#ifndef WRITAN_TEMPLATES_H
#define WRITAN_TEMPLATES_H


#include <Entry.h>
#include <Messenger.h>
#include <Window.h>

#include <vector>


namespace BDocumentKit {
	class BDocument;
}
namespace BAppearanceKit {
	class BCardStrip;
}

class BButton;


namespace Writan {


// The templates Writan brings along, in the order of the chooser.
enum {
	kTemplateBlank = 0,
	kTemplateLetter,
	kTemplateCV,
	kTemplateReport,
	kTemplateCount
};

// A new document from one of the templates above; NULL when out of memory.
BDocumentKit::BDocument* make_template(int32 kind);

// The folder of the person's own templates (settings/Writan/Templates), made
// when `create` is true.
status_t templates_directory(entry_ref* ref, bool create);


// File > New from template: the templates as cards, Blank first, then the
// person's own. "Create" sends MSG_TEMPLATE_CHOSEN to the target, with int32
// "template" or ref "refs".
class TemplateWindow : public BWindow {
public:
								TemplateWindow(BMessenger target);

	virtual	void				MessageReceived(BMessage* message);

private:
			void				_Choose();

			BMessenger			fTarget;
			BAppearanceKit::BCardStrip* fStrip;
			BButton*			fCreate;
			std::vector<entry_ref> fRefs;
};


}	// namespace Writan


#endif	// WRITAN_TEMPLATES_H
