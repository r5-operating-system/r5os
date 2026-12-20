/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * Media's Mixer page (issue #5680): one channel strip per input of the
 * system mixer (fader, meter, mute) with the master output first, and
 * Mixer Setup under them. Everything is the mixer's own parameter web; the
 * meters read its hidden level parameters.
 */
#ifndef MIXER_VIEW_H
#define MIXER_VIEW_H


#include <MediaNode.h>
#include <ObjectList.h>
#include <String.h>

#include "MediaPage.h"


class BBox;
class BCheckBox;
class BContinuousParameter;
class BDiscreteParameter;
class BGroupView;
class BMessageRunner;
class BParameterGroup;
class BParameterWeb;
class BSlider;
class BStringView;
class PeakView;


class MixerView : public MediaPage {
public:
								MixerView();
	virtual						~MixerView();

	virtual	void				AttachedToWindow();
	virtual	void				DetachedFromWindow();
	virtual	void				MessageReceived(BMessage* message);

	virtual	void				Shown();
	virtual	void				Hidden();
	virtual	void				MediaServicesChanged(bool running);
	virtual	bool				CanRevert() const { return true; }
	virtual	void				Revert();
	virtual	bool				HasDefaults() const { return true; }
	virtual	void				Defaults();

			struct Strip {
				BString					name;
				BContinuousParameter*	gain;
				BDiscreteParameter*		mute;
				BContinuousParameter*	level;
				BSlider*				fader;
				BStringView*			value;
				BCheckBox*				muteBox;
				PeakView*				meter;
			};

			struct Saved {
				BString					name;
				float					gain;
				int32					mute;
			};

private:
			status_t			_Connect();
			void				_Disconnect();
			void				_Build();
			void				_Clear();
			void				_AddStrip(BParameterGroup* group,
									bool master);
			void				_BuildSetup();
			void				_ReadValues();
			void				_SetGain(int32 index, float dB);
			void				_SetMute(int32 index, bool mute);
			void				_PollLevels();
			void				_StartPolling();
			void				_StopPolling();
			void				_OpenChannelMapping();
			void				_SaveOpenValues();

			media_node			fMixer;
			bool				fConnected;
			BParameterWeb*		fWeb;
			BObjectList<Strip, true> fStrips;
			BObjectList<Saved, true> fOpenValues;
			bool				fHaveOpenValues;
			BGroupView*			fStripHolder;
			BGroupView*			fSetupHolder;
			BStringView*		fStatus;
			BMessageRunner*		fPollRunner;
			bool				fShown;
};


#endif	// MIXER_VIEW_H
