/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 */
#ifndef ACCOUNT_PAGE_H
#define ACCOUNT_PAGE_H


#include <String.h>
#include <View.h>

class BMessage;
class InstallText;

namespace BAppearanceKit {
	class BPasswordControl;
	class BPasswordStrengthBar;
	class BTextField;
}


// What the fields send to the window; it calls the matching function here
// and then looks at its Next button.
enum {
	kMsgNameChanged		= 'r5nm',
	kMsgUsernameChanged	= 'r5un',
	kMsgPasswordChanged	= 'r5pw'
};


/*!	"Create your account": the first administrator of the new R5, checked
	with the rules of libr5admin.
*/
class AccountPage : public BView {
public:
								AccountPage();

			void				NameChanged();
			void				UsernameChanged();
			void				PasswordChanged();
			bool				IsValid() const;
			void				FocusName();

			BString				RealName() const;
			const char*			LoginName() const;
			const char*			Password() const;
			void				ClearPassword();
			void				SetAccount(const char* realName,
									const char* login, const char* password);

			void				SaveState(BMessage& state) const;
			void				RestoreState(const BMessage& state);

private:
			void				_UpdateUsernameHint();

			BAppearanceKit::BTextField* fNameField;
			BAppearanceKit::BTextField* fUsernameField;
			BAppearanceKit::BPasswordControl* fPasswordField;
			BAppearanceKit::BPasswordControl* fConfirmField;
			BAppearanceKit::BPasswordStrengthBar* fStrength;
			InstallText*		fStrengthHint;
			InstallText*		fUsernameHint;
			bool				fUsernameEdited;
};


#endif	// ACCOUNT_PAGE_H
