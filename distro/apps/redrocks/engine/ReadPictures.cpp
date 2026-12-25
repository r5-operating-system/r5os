/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * The picture files: planes of one bit for a pixel, to pixels of one byte.
 */


#include "GameData.h"

#include "Unpack.h"


namespace {


const int kColourPlanes = 4;
const int kSpritePlanes = 5;
const uint32_t kMaxPlane = 256 * 1024;
const int kEntriesPerSprite = 4;
const uint16_t kBothPacked = 3;


struct Head {
	uint32_t	latchPlane;
	uint32_t	spritePlane;
	uint32_t	pictureList;
	uint32_t	spriteList;
	uint32_t	characterPlace;
	uint32_t	tilePlace;
	uint32_t	picturePlace;
	uint32_t	spritePlace;
};


bool
read_head(const Bytes& file, Head& head)
{
	ByteReader in(file);
	head.latchPlane = in.U32();
	head.spritePlane = in.U32();
	head.pictureList = in.U32();
	head.spriteList = in.U32();
	const uint16_t characters = in.U16();
	head.characterPlace = in.U32();
	in.Skip(2 * (2 + 4));
		// two sets the game does not use
	const uint16_t tiles = in.U16();
	head.tilePlace = in.U32();
	const uint16_t pictures = in.U16();
	head.picturePlace = in.U32();
	const uint16_t sprites = in.U16();
	head.spritePlace = in.U32();
	const uint16_t packing = in.U16();
	return in.IsGood() && characters == 256 && tiles == kTileCount
		&& pictures == kPictureCount && sprites == kSpriteCount
		&& packing == kBothPacked && head.latchPlane <= kMaxPlane
		&& head.spritePlane <= kMaxPlane;
}


// A picture of `width` bytes by `height` rows that begins at `place` in
// each plane. A fifth plane is the mask: a set bit is a clear pixel.
bool
read_planes(const Bytes& data, uint32_t planeSize, int planes,
	uint64_t place, int width, int height, Picture& picture)
{
	const uint64_t size = (uint64_t)width * height;
	if (width <= 0 || height <= 0 || width > kViewWidth / 8
		|| height > kViewHeight || place + size > planeSize)
		return false;
	picture.width = width * 8;
	picture.height = height;
	picture.pixels.assign(size * 8, 0);
	for (int plane = 0; plane < planes; plane++) {
		const uint8_t* from = data.data() + (size_t)plane * planeSize + place;
		for (size_t i = 0; i < picture.pixels.size(); i++) {
			if ((from[i / 8] >> (7 - i % 8) & 1) == 0)
				continue;
			if (plane < kColourPlanes)
				picture.pixels[i] |= 1 << plane;
			else
				picture.pixels[i] = kClear;
		}
	}
	return true;
}


}	// namespace


bool
read_pictures(const Bytes& headFile, const Bytes& latchFile,
	const Bytes& spriteFile, GameData& data)
{
	Head head;
	Bytes latch;
	Bytes sprites;
	if (!read_head(headFile, head) || !unpack_lzw(latchFile, latch)
		|| latch.size() != (size_t)head.latchPlane * kColourPlanes
		|| !unpack_lzw(spriteFile, sprites)
		|| sprites.size() != (size_t)head.spritePlane * kSpritePlanes)
		return false;

	data.characters.assign(256, Picture());
	for (size_t i = 0; i < data.characters.size(); i++) {
		if (!read_planes(latch, head.latchPlane, kColourPlanes,
				(uint64_t)head.characterPlace + i * 8, 1, 8,
				data.characters[i]))
			return false;
	}
	data.tiles.assign(kTileCount, Picture());
	for (size_t i = 0; i < data.tiles.size(); i++) {
		if (!read_planes(latch, head.latchPlane, kColourPlanes,
				(uint64_t)head.tilePlace + i * 32, 2, 16, data.tiles[i]))
			return false;
	}

	data.pictures.assign(kPictureCount, Picture());
	ByteReader pictureList(headFile, head.pictureList);
	for (size_t i = 0; i < data.pictures.size(); i++) {
		const int width = pictureList.U16();
		const int height = pictureList.U16();
		const uint32_t place = pictureList.U32();
		pictureList.Skip(8);
		if (!pictureList.IsGood()
			|| !read_planes(latch, head.latchPlane, kColourPlanes,
				(uint64_t)head.picturePlace + place, width, height,
				data.pictures[i]))
			return false;
	}

	data.sprites.assign(kSpriteCount, Sprite());
	ByteReader spriteList(headFile, head.spriteList);
	for (size_t i = 0; i < data.sprites.size(); i++) {
		Sprite& sprite = data.sprites[i];
		const int width = spriteList.U16();
		const int height = spriteList.U16();
		const uint16_t extra = spriteList.U16();
		const uint32_t place = spriteList.U16() * 16u + extra;
		sprite.box.left = spriteList.S16();
		sprite.box.top = spriteList.S16();
		sprite.box.right = spriteList.S16();
		sprite.box.bottom = spriteList.S16();
		spriteList.Skip(16);
		// The copies the game makes for places between two bytes.
		spriteList.Skip((kEntriesPerSprite - 1) * 32);
		if (!spriteList.IsGood() || sprite.box.right < sprite.box.left
			|| sprite.box.bottom < sprite.box.top
			|| !read_planes(sprites, head.spritePlane, kSpritePlanes,
				(uint64_t)head.spritePlace + place, width, height,
				sprite.picture))
			return false;
	}
	return true;
}


bool
read_full_picture(const Bytes& packed, Picture& picture)
{
	const uint32_t kPlane = 8192;
	Bytes planes;
	return unpack_runs(packed, planes)
		&& planes.size() == kPlane * kColourPlanes
		&& read_planes(planes, kPlane, kColourPlanes, 0, kViewWidth / 8,
			kViewHeight, picture);
}
