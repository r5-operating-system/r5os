/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * Media's Channel EQ page (issue #5680): Haiku's 10-band equalizer node on
 * the output the system mixer plays to. On puts the node between the mixer
 * and that output, Off takes it out again. Presets: Flat and the person's
 * own, kept in ~/config/settings/Media/Channel EQ.
 */
#ifndef CHANNEL_EQ_VIEW_H
#define CHANNEL_EQ_VIEW_H


#include <MediaNode.h>
#include <Message.h>
#include <String.h>

#include "MediaPage.h"


class BButton;
class BCheckBox;
class BMenuField;
class BMessageRunner;
class BPopUpMenu;
class BSlider;
class BStringView;


static const int32 kEQBandCount = 10;


class ChannelEQView : public MediaPage {
public:
								ChannelEQView();
	virtual						~ChannelEQView();

	virtual	void				AttachedToWindow();
	virtual	void				MessageReceived(BMessage* message);

	virtual	void				Shown();
	virtual	void				MediaServicesChanged(bool running);
	virtual	bool				CanRevert() const { return true; }
	virtual	void				Revert();
	virtual	bool				HasDefaults() const { return true; }
	virtual	void				Defaults();

private:
			struct Values {
				float			gain;
				float			bands[kEQBandCount];
				bool			bypass;
				BString			preset;
			};

			bool				_FindChain(media_node* eq);
			void				_ReleaseLiveNode();
			void				_ReadState();
			void				_FindLiveNode();
			bool				_Store();
			void				_ShowError(status_t status);
			void				_CheckConnected();
			void				_ApplyParameter(int32 id, const void* value,
									size_t size);
			void				_ShowValues();
			void				_SetOn(bool on);
			void				_LoadSettings();
			void				_SaveSettings();
			void				_MatchPreset();
			bool				_MatchesPreset(
									const BMessage& preset) const;
			void				_BuildPresetMenu();
			void				_ChoosePreset(const char* name);
			void				_SavePreset(const char* name);
			void				_DeletePreset();
			void				_UpdateControls();
			void				_ShowNumbers();

			Values				fValues;
			Values				fOpenValues;
			bool				fOpenOn;
			bool				fOn;
			bool				fHaveLiveNode;
			media_node			fLiveNode;
			BMessageRunner*		fCheckRunner;
			BMessage			fPresets;

			BStringView*		fOutputName;
			BCheckBox*			fOnBox;
			BCheckBox*			fBypassBox;
			BPopUpMenu*			fPresetMenu;
			BMenuField*			fPresetField;
			BButton*			fSaveButton;
			BButton*			fDeleteButton;
			BSlider*			fGainSlider;
			BSlider*			fBandSliders[kEQBandCount];
			BStringView*		fGainValue;
			BStringView*		fBandValues[kEQBandCount];
};


#endif	// CHANNEL_EQ_VIEW_H
