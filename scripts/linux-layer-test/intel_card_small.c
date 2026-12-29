/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * The small processors of the made-up card, a part of intel_card.c: the one that
 * checks firmware (GuC in i915) and the one for video (HuC). They run nothing.
 * The first one answers as if its firmware ran, and says yes to a firmware with
 * the mark of a good file in the place of its signature. The files are made up
 * here too: only the head is as in a real one.
 *
 * The numbers of registers and messages are those of i915's own headers (MIT).
 */


#define SMALL_SCRATCH		0xc180		/* 16 words, for what goes without a buffer */
#define SMALL_SIGNATURE		0xc200
#define SMALL_COPY_FROM		0xc300
#define SMALL_COPY_TO		0xc308
#define SMALL_COPY_SIZE		0xc310
#define SMALL_COPY			0xc314
#define SMALL_PLACE			0xc340
#define SMALL_PLACE_SIZE	0xc050
#define SMALL_CALL			0xc4c8
#define VIDEO_STATUS		0xd3b0
#define VIDEO_GOOD			0x80

#define COPY_START			0x001
#define COPY_CHECKER		0x010
#define COPY_VIDEO			0x200

#define SMALL_RUNS			0xf000		/* in the status */
#define SMALL_REFUSED		(0x50 << 1)
#define SMALL_BANK			2
#define SMALL_MASTER		0x20
#define SMALL_IRQ			0x80000000u
#define SMALL_DOMAIN		0x20

/* a message: who sends it, and what it is */
#define FROM_SMALL			0x80000000u
#define ANSWER_GOOD			0xf0000000u
#define ANSWER_BAD			0xe0000000u

#define HEAD_WORDS			32
#define SIGNATURE_WORDS		64
#define CODE_WORDS			2048
#define GOOD_MARK			0x600d600d

/* one direction of the buffers for messages */
struct channel {
	uint32_t state, words, size;
};

static struct {
	bool runs, copied, talks;
	struct channel in, out;
} sSmall;

static int sFiles;
static int sFilesRead;


/* the caller has the lock */
static void
small_reset(void)
{
	memset(&sSmall, 0, sizeof(sSmall));
	set(SMALL_STATUS, SMALL_IN_RESET);
	set(VIDEO_STATUS, 0);
}


static void
small_copy(uint32_t value)
{
	uint32_t from = get(SMALL_COPY_FROM);
	uint32_t* head;

	set_masked(SMALL_COPY, value);
	value = get(SMALL_COPY);
	if ((value & COPY_START) == 0)
		return;
	set(SMALL_COPY, value & ~COPY_START);
	head = (uint32_t*)own_place(NULL, from);
	if (head == NULL)
		return;
	if (get(SMALL_COPY_SIZE) != (HEAD_WORDS + CODE_WORDS) * 4
			|| own_place(NULL, from + get(SMALL_COPY_SIZE) - 4) == NULL)
		wrong("firmware of a wrong size", NULL, get(SMALL_COPY_SIZE));
	if ((get(SMALL_PLACE) & 1) == 0 || (get(SMALL_PLACE_SIZE) & 1) == 0)
		wrong("firmware before it has a place", NULL, get(SMALL_PLACE));
	if ((value & COPY_VIDEO) != 0) {
		sSmall.copied = true;
	} else if ((value & COPY_CHECKER) != 0) {
		if (get(SMALL_COPY_TO) != 0x2000)
			wrong("firmware to a wrong place", NULL, get(SMALL_COPY_TO));
		sSmall.runs = get(SMALL_SIGNATURE) == GOOD_MARK;
		set(SMALL_STATUS, sSmall.runs ? SMALL_RUNS : SMALL_REFUSED);
	}
}


static uint32_t
small_answer(const uint32_t* message)
{
	uint32_t* signature;

	switch (message[0] & 0xffff) {
		case 0x4000:
			/* "is the firmware for video good?" */
			signature = (uint32_t*)own_place(NULL, message[1]);
			if (!sSmall.copied || signature == NULL || *signature != GOOD_MARK)
				return ANSWER_BAD;
			set(VIDEO_STATUS, VIDEO_GOOD);
			return ANSWER_GOOD;
		case 0x0508:
			switch (message[1] >> 16) {
				case 0x0902:
					sSmall.in.words = message[2];
					break;
				case 0x0903:
					sSmall.in.state = message[2];
					break;
				case 0x0904:
					sSmall.in.size = message[2] / 4;
					break;
				case 0x0905:
					sSmall.out.words = message[2];
					break;
				case 0x0906:
					sSmall.out.state = message[2];
					break;
				case 0x0907:
					sSmall.out.size = message[2] / 4;
					break;
				default:
					wrong("a setting it does not know", NULL, message[1]);
					return ANSWER_GOOD;
			}
			return ANSWER_GOOD | 1;
		case 0x4509:
			sSmall.talks = message[1] != 0;
			if (sSmall.talks && (sSmall.in.size == 0 || sSmall.out.size == 0))
				wrong("messages without a buffer", NULL, 0);
			return ANSWER_GOOD;
	}
	wrong("a message it does not know", NULL, message[0]);
	return ANSWER_BAD;
}


static void
small_send(uint32_t number, uint32_t answer)
{
	uint32_t* state = (uint32_t*)own_place(NULL, sSmall.out.state);
	const unsigned int bank = BANKS + SMALL_BANK * 0x10;
	uint32_t tail;

	if (state == NULL)
		return;
	tail = state[1];
	store(NULL, sSmall.out.words + tail * 4, true, number << 16 | 1);
	tail = (tail + 1) % sSmall.out.size;
	store(NULL, sSmall.out.words + tail * 4, true, answer);
	tail = (tail + 1) % sSmall.out.size;
	__atomic_store_n(&state[1], tail, __ATOMIC_RELEASE);
	if ((get(bank + 4) & SMALL_IRQ) == 0) {
		set(bank + 8, get(bank + 8) | SMALL_IRQ);
		pthread_cond_broadcast(&sChanged);
	}
}


/* the driver says that there is something to read */
static void
small_called(void)
{
	uint32_t* state;
	uint32_t message[16];
	uint32_t i;

	if (!sSmall.runs) {
		wrong("a message, and nobody listens", NULL, get(SMALL_SCRATCH));
		return;
	}
	if ((get(SMALL_SCRATCH) & FROM_SMALL) == 0 && get(SMALL_SCRATCH) != 0) {
		for (i = 0; i < 16; i++)
			message[i] = get(SMALL_SCRATCH + i * 4);
		set(SMALL_SCRATCH, small_answer(message));
		return;
	}
	if (!sSmall.talks)
		return;
	state = (uint32_t*)own_place(NULL, sSmall.in.state);
	if (state == NULL)
		return;
	while (state[0] != __atomic_load_n(&state[1], __ATOMIC_ACQUIRE)) {
		uint32_t head = state[0];
		uint32_t first = load(NULL, sSmall.in.words + head * 4, true);
		uint32_t count = first & 0xff;

		memset(message, 0, sizeof(message));
		for (i = 0; i < count; i++) {
			head = (head + 1) % sSmall.in.size;
			if (i < 16)
				message[i] = load(NULL, sSmall.in.words + head * 4, true);
		}
		__atomic_store_n(&state[0], (head + 1) % sSmall.in.size,
			__ATOMIC_RELEASE);
		small_send(first >> 16, small_answer(message));
	}
}


/* False: not a register of these two. */
static bool
small_written(unsigned int offset, uint32_t value)
{
	switch (offset) {
		case SMALL_COPY:
			small_copy(value);
			return true;
		case SMALL_CALL:
			small_called();
			return true;
		case SMALL_PLACE:
		case SMALL_PLACE_SIZE:
			/* once, until the computer starts again */
			if ((get(offset) & 1) == 0)
				set(offset, value | 1);
			return true;
		case VIDEO_STATUS:
			return true;
	}
	return false;
}


/* #pragma mark - the files */


void
intel_card_files(int files)
{
	sFiles = files;
	sFilesRead = 0;
}


int
intel_card_files_read(void)
{
	return __atomic_load_n(&sFilesRead, __ATOMIC_SEQ_CST);
}


/* The files are made here, so they cannot be on R5's list. This is the answer that
 * it would give; host_user.c tests the list itself. */
int
r5_firmware_is_known(const char* name, const void* data, unsigned long size)
{
	return data == NULL || ((const uint32_t*)data)[HEAD_WORDS] == 0;
}


/* The name says what is asked for: ".../kbl_guc_70.1.1.bin". */
int
intel_card_read_file(const char* path, void** data, unsigned long* size)
{
	const char* name = strrchr(path, '/') + 1;
	const char* video = strstr(name, "_huc_");
	const char* version = video != NULL ? video : strstr(name, "_guc_");
	unsigned int major, minor, patch;
	bool good;
	uint32_t* word;

	if (strstr(path, "/non-packaged/") != NULL || version == NULL
			|| sFiles == INTEL_FILES_NONE
			|| sscanf(version + 5, "%u.%u.%u.bin", &major, &minor, &patch) != 3)
		return -ENOENT;
	__atomic_add_fetch(&sFilesRead, 1, __ATOMIC_SEQ_CST);
	good = sFiles != (video != NULL ? INTEL_FILES_VIDEO_BAD
		: INTEL_FILES_CHECKER_BAD);
	*size = (HEAD_WORDS + CODE_WORDS + SIGNATURE_WORDS) * 4;
	word = lx_haiku_malloc(*size, 1);
	if (word == NULL)
		return -ENOMEM;
	memset(word, 0, *size);
	word[0] = 6;
	word[1] = HEAD_WORDS + SIGNATURE_WORDS;
	word[6] = HEAD_WORDS + CODE_WORDS + SIGNATURE_WORDS;
	word[7] = SIGNATURE_WORDS;
	word[16] = major << 16 | minor << 8 | patch;
	word[30] = 4096;
	word[HEAD_WORDS + CODE_WORDS] = good ? GOOD_MARK : 0xbad;
	if (sFiles == INTEL_FILES_ALL_DAMAGED
			|| (sFiles == INTEL_FILES_VIDEO_DAMAGED && video != NULL))
		word[HEAD_WORDS] ^= 1 << 7;
	*data = word;
	return 0;
}
