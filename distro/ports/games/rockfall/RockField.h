/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * The field of Rockfall: lines of light.
 */
#ifndef ROCK_FIELD_H
#define ROCK_FIELD_H


#include <ActionField.h>

#include "RockWorld.h"


class RockField : public ActionField {
public:
	struct Score {
		int				points;
		int				wave;
		int				ships;
	};

								RockField();
	virtual						~RockField();

			void				Start(uint32 seed);
			Score				GetScore();
			// What a game controller holds down; added to the keys.
			void				SetController(const RockWorld::Input& input);
			// All keys are up again.
			void				ForgetKeys();

	virtual	void				KeyUp(const char* bytes, int32 numBytes);

protected:
	virtual	void				LayoutField();
	virtual	bool				DrawField(bigtime_t now, float alpha,
									Atlas& atlas, std::vector<Quad>& quads,
									SceneState& state);
	virtual	bool				FieldKey(char key);

private:
	enum {
		kKeyLeft = 1,
		kKeyRight = 2,
		kKeyPush = 4,
		kKeyFire = 8
	};
	struct Spark {
		RockWorld::Vector place;
		RockWorld::Vector speed;
		float			age;
		rgb_color		color;
	};

	static	uint32				_KeyBit(char key);
			BPoint				_At(float x, float y) const;
			void				_AddSparks(RockWorld::Vector place, int count,
									rgb_color color);
			void				_AddLight(std::vector<Quad>& quads, BPoint a,
									BPoint b, rgb_color color, float width,
									float alpha) const;
			void				_AddShip(std::vector<Quad>& quads,
									bigtime_t now, float alpha) const;

			RockWorld			fWorld;
			uint32				fKeys;
			RockWorld::Input	fController;
			RockWorld::Input	fInput;
			std::vector<Spark>	fSparks;
			std::mt19937		fRandom;
			float				fScale;
				// from the world to the window
};


#endif	// ROCK_FIELD_H
