/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * Programs that decode video with AMD's own driver, on the made-up card: jobs that
 * are good, that may not go, that change after they were looked at, and that hang.
 * The card makes no picture (amd_card.c says what it does with a job).
 */


#include <drm/amdgpu_drm.h>
#include <linux/delay.h>
#include <linux/kernel.h>
#include <linux/string.h>

#include "amd_card.h"
#include "r5_amdgpu.h"
#include "r5_amdgpu_video.h"
#include "r5_core.h"
#include "test.h"


#define PLACE		0x100000000ull
#define BYTES		(4 * 4096)
/* a job has so many words, and its own message and answer */
#define WORDS		32
#define MESSAGES	(4096 * 2)
#define ANSWERS		(4096 * 3)
/* as many as r5_amdgpu_video.c keeps copies of */
#define MOST		8


struct program {
	int team;
	struct r5_core_file* file;
	struct r5_core_bo* bo;
	char* memory;
};

static struct r5_core_facts sFacts;
static u32 sRing;


static void
write_word(struct program* program, u32 at, u32 value)
{
	unsigned int word = value;

	host_be_team(program->team);
	CHECK(host_word_meanwhile(program->memory + at, &word, true));
}


static u32
read_word(struct program* program, u32 at)
{
	unsigned int word = 0;

	host_be_team(program->team);
	CHECK(host_word_meanwhile(program->memory + at, &word, false));
	return word;
}


static void
begin(struct r5_core_card* card, struct program* program, int team)
{
	struct r5_core_mapping mapping = {
		.va = PLACE,
		.bytes = BYTES,
		.flags = R5_GPU_VA_READ | R5_GPU_VA_WRITE
	};
	uint32_t flags = 0;
	int32_t area = -1;

	program->team = team;
	host_be_team(team);
	CHECK(kAmdgpuCore.file_open(card, &program->file) == R5_CORE_OK);
	CHECK(kAmdgpuCore.bo_create(program->file, R5_GPU_DOMAIN_GTT, &flags, BYTES,
		&program->bo) == R5_CORE_OK);
	mapping.bo = program->bo;
	CHECK(kAmdgpuCore.va_map(program->file, &mapping) == R5_CORE_OK);
	CHECK(kAmdgpuCore.bo_map(program->bo, &area) == R5_CORE_OK);
	program->memory = host_area_address(area);
}


static void
end(struct program* program)
{
	host_be_team(program->team);
	host_area_gone(program->memory);
	kAmdgpuCore.bo_put(program->bo);
	kAmdgpuCore.file_close(program->file);
}


/* What Mesa would write: a message, and a word that says that it is done. */
static void
write_job(struct program* program, u32 slot, u32 message, u32 answer)
{
	const u64 from = PLACE + MESSAGES + slot * 4;
	const u64 to = PLACE + ANSWERS + slot * 4;
	const u32 words[] = {
		0x504, (u32)from, 0x505, (u32)(from >> 32), 0x503, 0,
		0x504, (u32)to, 0x505, (u32)(to >> 32), 0x54c, answer, 0x503, 0x800 << 1,
		0x506, 1
	};
	u32 i;

	write_word(program, MESSAGES + slot * 4, message);
	write_word(program, ANSWERS + slot * 4, 0);
	for (i = 0; i < WORDS; i++) {
		write_word(program, (slot * WORDS + i) * 4,
			i < ARRAY_SIZE(words) ? words[i] : 0x81ff);
	}
}


static int
send_words(struct program* program, u64 place, u32 words,
	struct r5_core_fence** _fence)
{
	r5_gpu_ib piece = { .gpu_va = place, .dwords = words };
	struct r5_core_job job = { .ring = sRing, .ib_count = 1, .ibs = &piece };

	host_be_team(program->team);
	return kAmdgpuCore.submit(program->file, &job, _fence);
}


static struct r5_core_fence*
send(struct program* program, u32 slot)
{
	struct r5_core_fence* fence = NULL;

	CHECK(send_words(program, PLACE + slot * WORDS * 4, WORDS, &fence)
		== R5_CORE_OK);
	return fence;
}


static int
end_of(struct r5_core_fence* fence)
{
	int state = R5_CORE_RUNS;
	int i;

	for (i = 0; i < 20000 && state == R5_CORE_RUNS; i++) {
		state = kAmdgpuCore.fence_state(fence);
		if (state == R5_CORE_RUNS)
			usleep_range(500, 1000);
	}
	kAmdgpuCore.fence_put(fence);
	return state;
}


static void
good_job(struct program* program, u32 slot, u32 answer)
{
	write_job(program, slot, 0, answer);
	CHECK(end_of(send(program, slot)) == R5_CORE_DONE);
	CHECK(read_word(program, ANSWERS + slot * 4) == answer);
}


/* #pragma mark - tests */


/* The lists alone, for the cards that the made-up one is not. */
static void
test_lists(void)
{
	static const u32 kGood[] = {
		0x10, 1, 0x11, 2, 0x0f, 0, 0x68, 3, 0x0f, 0x800 << 1, 0x26d, 1, 0x29, 0,
		0x81ff, 0x81ff
	};
	u32 words[64] = {};
	const u32 whole = 4 + 35;

	CHECK(check_registers(&kVcn25, kGood, ARRAY_SIZE(kGood))
		== ARRAY_SIZE(kGood));
	/* those of the other kind of engine */
	CHECK(check_registers(&kVcn2, kGood, ARRAY_SIZE(kGood)) == 0);

	/* one picture, as Mesa sends it to a newer card */
	words[0] = 16;
	words[1] = ENGINE_INFO;
	words[2] = ENGINE_DECODE;
	words[3] = whole * 4;
	words[4] = 35 * 4;
	words[5] = DECODE_BUFFER;
	CHECK(check_packages(words, whole) == whole);
	/* and a word that says that it is done */
	words[whole] = 16;
	words[whole + 1] = ENGINE_INFO;
	words[whole + 2] = ENGINE_COMMON;
	words[whole + 3] = (4 + 5) * 4;
	words[whole + 4] = 5 * 4;
	words[whole + 5] = WRITE_MEMORY;
	CHECK(check_packages(words, whole + 9) == whole + 9);
	/* a piece is missing, or there is more than the engine counts */
	CHECK(check_packages(words, whole + 8) != whole + 8);
	CHECK(check_packages(words, whole + 10) != whole + 10);
	/* making video, and a package that nobody knows */
	words[2] = 2;
	CHECK(check_packages(words, whole) != whole);
	words[2] = ENGINE_DECODE;
	words[5] = 0x0b;
	CHECK(check_packages(words, whole) != whole);
	words[5] = DECODE_BUFFER;
	/* sizes that are not whole words, nothing, too much */
	words[4] = 35 * 4 + 1;
	CHECK(check_packages(words, whole) != whole);
	words[4] = 0;
	CHECK(check_packages(words, whole) != whole);
	words[4] = ~3u;
	CHECK(check_packages(words, whole) != whole);
	words[4] = 35 * 4;
	words[3] = ~3u;
	CHECK(check_packages(words, whole) != whole);
	words[3] = 16;
	CHECK(check_packages(words, whole) != whole);
}


/* What a program could try. The card must not hear of any of it. */
static void
test_refused(struct program* program)
{
	static const struct {
		u32 word, value;
	} kTries[] = {
		{ 0, 0x4 },					/* another register */
		{ 0, 0xc504 },				/* the same number, further on */
		{ 0, 1 << 16 | 0x504 },		/* two registers */
		{ 0, 3u << 30 | 0x504 },	/* another kind of packet */
		{ 0, 0x80000000 },
		{ 5, 0x80000000 | 4 << 1 },	/* the kernel writes a register */
		{ 5, 0x80000000 },			/* the kernel's fence */
		{ 5, 1 << 1 | 1 },
		{ 5, 6 << 1 },				/* the kernel waits for a register */
		{ 5, 0xa << 1 },
		{ 13, 0x801 << 1 },
		{ 15, 2 },
		{ WORDS - 1, 1 },
	};
	struct r5_core_fence* fence;
	const int before = amd_card_films();
	u32 i;

	for (i = 0; i < ARRAY_SIZE(kTries); i++) {
		write_job(program, 1, 0, 77);
		write_word(program, (WORDS + kTries[i].word) * 4, kTries[i].value);
		CHECK(send_words(program, PLACE + WORDS * 4, WORDS, &fence)
			== R5_CORE_BAD_VALUE);
	}
	write_job(program, 1, 0, 77);
	/* no words, half a write, more than fits, no buffer, over its end */
	CHECK(send_words(program, PLACE + WORDS * 4, 0, &fence) != R5_CORE_OK);
	CHECK(send_words(program, PLACE + WORDS * 4, 15, &fence)
		== R5_CORE_BAD_VALUE);
	CHECK(send_words(program, PLACE, 4096, &fence) == R5_CORE_BAD_VALUE);
	CHECK(send_words(program, PLACE + BYTES, WORDS, &fence)
		== R5_CORE_BAD_VALUE);
	CHECK(send_words(program, PLACE + BYTES - 256, 128, &fence)
		== R5_CORE_BAD_VALUE);
	/* and where the copies are */
	for (i = 0; i < MOST; i++) {
		CHECK(send_words(program, sFacts.info.va_max + i * (16 << 10), WORDS,
			&fence) == R5_CORE_BAD_VALUE);
	}
	msleep(20);
	CHECK(amd_card_films() == before);
	CHECK(read_word(program, ANSWERS + 4) == 0);
	good_job(program, 1, 78);
}


/*	The program changes its commands after they were looked at and before the card
	runs them. */
static void
test_changed(struct program* program)
{
	struct r5_core_fence* first;
	struct r5_core_fence* second;

	write_job(program, 0, AMD_CARD_WAITS, 5);
	write_job(program, 1, 0, 6);
	first = send(program, 0);
	second = send(program, 1);
	write_word(program, WORDS * 4, 0x4);
	write_word(program, (WORDS + 5) * 4, 0x80000000 | 4 << 1);
	write_word(program, (WORDS + 11) * 4, 666);
	CHECK(kAmdgpuCore.fence_state(second) == R5_CORE_RUNS);
	write_word(program, MESSAGES, 0);
	CHECK(end_of(first) == R5_CORE_DONE);
	CHECK(end_of(second) == R5_CORE_DONE);
	CHECK(read_word(program, ANSWERS) == 5);
	CHECK(read_word(program, ANSWERS + 4) == 6);
}


/* More jobs than there is room for: "ask again later", and nothing is lost. */
static void
test_full(struct program* program)
{
	struct r5_core_fence* fences[MOST];
	struct r5_core_fence* more;
	u32 i;

	for (i = 0; i <= MOST; i++)
		write_job(program, i, i == 0 ? AMD_CARD_WAITS : 0, 100 + i);
	for (i = 0; i < MOST; i++)
		fences[i] = send(program, i);
	CHECK(send_words(program, PLACE + MOST * WORDS * 4, WORDS, &more)
		== R5_CORE_BUSY);
	write_word(program, MESSAGES, 0);
	for (i = 0; i < MOST; i++)
		CHECK(end_of(fences[i]) == R5_CORE_DONE);
	CHECK(end_of(send(program, MOST)) == R5_CORE_DONE);
	for (i = 0; i <= MOST; i++)
		CHECK(read_word(program, ANSWERS + i * 4) == 100 + i);
}


/* Both have their buffers at the same addresses. */
static void
test_two(struct program* one, struct program* two)
{
	struct r5_core_fence* fences[2][4];
	u32 round, i;

	for (round = 0; round < 25; round++) {
		for (i = 0; i < 4; i++) {
			write_job(one, i, 0, round * 10 + i + 1);
			write_job(two, i, 0, round * 10 + i + 5001);
			fences[0][i] = send(one, i);
			fences[1][i] = send(two, i);
		}
		for (i = 0; i < 4; i++) {
			CHECK(end_of(fences[0][i]) == R5_CORE_DONE);
			CHECK(end_of(fences[1][i]) == R5_CORE_DONE);
			CHECK(read_word(one, ANSWERS + i * 4) == round * 10 + i + 1);
			CHECK(read_word(two, ANSWERS + i * 4) == round * 10 + i + 5001);
		}
	}
}


/* One hangs. It hears that, and the other only waits longer. */
static void
test_hang(struct program* one, struct program* two)
{
	struct r5_core_fence* bad;
	struct r5_core_fence* good;

	write_job(one, 0, AMD_CARD_WAITS, 1);
	write_job(two, 0, 0, 2);
	bad = send(one, 0);
	good = send(two, 0);
	CHECK(end_of(bad) == R5_CORE_GUILTY);
	CHECK(end_of(good) == R5_CORE_DONE);
	CHECK(read_word(one, ANSWERS) == 0);
	CHECK(read_word(two, ANSWERS) == 2);
	good_job(two, 1, 3);
	host_be_team(one->team);
	CHECK(kAmdgpuCore.file_renew(one->file) == R5_CORE_OK);
	good_job(one, 1, 4);
}


void
test_video(struct r5_core_card* card)
{
	const r5_gpu_amd_info* block;
	struct program one, two;
	u32 i;

	test_lists();
	kAmdgpuCore.facts(card, &sFacts);
	block = sFacts.vendor_block;
	for (i = 0; i < sFacts.engines.ring_count; i++) {
		if (sFacts.engines.ring[i].engine == R5_GPU_ENGINE_VIDEO_DEC)
			sRing = i;
	}
	printk("amdgpu: ring %u for video, %u formats, engine %#x, firmware %#x, "
		"addresses to %#llx\n", sRing, sFacts.engines.format_count,
		block->hw_ip[AMDGPU_HW_IP_VCN_DEC].ip_discovery_version,
		block->firmware[AMDGPU_INFO_FW_VCN].ver,
		(unsigned long long)sFacts.info.va_max);
	if (amd_card_video() == AMD_CARD_NO_ENGINE) {
		/* the card draws, and nothing says that it could do more */
		CHECK(sFacts.engines.ring_count == 1 && sRing == 0);
		CHECK(sFacts.engines.format_count == 0);
		CHECK(block->hw_ip[AMDGPU_HW_IP_VCN_DEC].available_rings == 0);
		begin(card, &one, 20);
		end(&one);
		host_be_team(0);
		return;
	}
	CHECK(sRing != 0 && sFacts.engines.format_count != 0);
	CHECK(block->hw_ip[AMDGPU_HW_IP_VCN_DEC].available_rings == 1);
	CHECK(block->firmware[AMDGPU_INFO_FW_VCN].ver != 0);

	begin(card, &one, 20);
	begin(card, &two, 21);
	good_job(&one, 0, 42);
	test_refused(&one);
	test_changed(&one);
	test_full(&one);
	test_two(&one, &two);
	test_hang(&one, &two);
	/* a program that ends while the card has a job of it */
	write_job(&two, 0, AMD_CARD_WAITS, 1);
	kAmdgpuCore.fence_put(send(&two, 0));
	kAmdgpuCore.fence_put(send(&two, 1));
	end(&two);
	good_job(&one, 2, 43);
	end(&one);
	host_be_team(0);
	printk("amdgpu: %d jobs for video\n", amd_card_films());
}
