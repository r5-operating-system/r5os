/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * The made-up card of xe_card.c for i915, a part of that file: an Alder Lake or a
 * Meteor Lake, with the calls of intel_card.h. R5's driver of the screen has its
 * interrupt, its place on the bus and a part of its table, so i915 may touch none
 * of these.
 *
 * Here its small processor also decides who has an engine, as the driver told it: a
 * context has its turn, and one that does not leave in time is ended with a reset
 * of the engine. The numbers of registers, letters and words are those of i915's
 * own headers (MIT).
 */


/* registers of an engine, from its base */
#define ENGINE_MODE		0x9c
#define ENGINE_ERRORS	0xb0
#define ENGINE_RESET	0xd0
#define ENGINE_LIST		0x29c

#define MODE_STOP		0x100
#define MODE_IDLE		0x200
#define RESET_ASKED		0x1
#define RESET_READY		0x2

/* and of the card */
#define RESET_ALL		0x1
#define RESET_SMALL		0x8
#define FORGET_FIRST	0xced8			/* "forget the addresses" */
#define FORGET_LAST		0xcf04
#define FUSES_SLICES	0x9138
#define HEARD_DRAW		0x190030		/* which interrupts come at all */
#define HEARD_VIDEO		0x190034
#define HEARD_SECRET	0x190044
#define HEARD_COMPUTE	0x190048

/* words of a context: version 12.0 and 12.70 */
#define CONTEXT_CONTROL	3
#define CONTEXT_BATCH_HIGH	13
#define CONTEXT_BATCH	15
#define CONTEXT_NUMBERS	(sModel->hasTwoHalves ? 0x85 : 0x75)

#define LETTER_NO_RESET	0x1009

/* what a policy is about */
#define POLICY_QUANTUM	0x2001
#define POLICY_PATIENCE	0x2002
#define POLICY_PRIORITY	0x2003

/* microseconds as the clock of the engines counts them */
#define TICKS(us)		((us) * 96ull / 5)

struct engine_state {
	int current;						/* -1: nobody */
	uint32_t head;						/* in its ring */
	uint64_t since;						/* when it came */
	uint64_t asked;						/* when it was told to go, or 0 */
};

static const struct engine kAlderLakeEngines[] = {
	{ "render", 0, 0, 0, 0x002000, 0, 0, IDENTITY_OF(0, 0) },
	{ "copy", 0, 3, 0, 0x022000, 0, 15, IDENTITY_OF(3, 0) },
	{ "video", 0, 1, 0, 0x1c0000, 1, 0, IDENTITY_OF(1, 0) },
	{ "video 2", 0, 1, 1, 0x1d0000, 1, 2, IDENTITY_OF(1, 2) },
	{ "enhance", 0, 2, 0, 0x1c8000, 1, 31, IDENTITY_OF(2, 0) },
};
static const struct engine kMeteorLakeEngines[] = {
	{ "render", 0, 0, 0, 0x002000, 0, 0, IDENTITY_OF(0, 0) },
	{ "copy", 0, 3, 0, 0x022000, 0, 15, IDENTITY_OF(3, 0) },
	{ "compute", 0, 4, 0, 0x01a000, 0, 4, IDENTITY_OF(5, 0) },
	{ "video", 1, 1, 0, 0x1c0000, 1, 0, IDENTITY_OF(1, 0) },
	{ "video 2", 1, 1, 1, 0x1d0000, 1, 2, IDENTITY_OF(1, 2) },
	{ "enhance", 1, 2, 0, 0x1c8000, 1, 31, IDENTITY_OF(2, 0) },
	{ "secret", 1, 5, 0, 0x11a000, 0, 31, IDENTITY_OF(4, 6) },
};
#define MOST_ENGINES	8
#define SET_APART		0x800000		/* in the window, behind the table */

static const struct model kAlderLake = { 0x4621, 0x46a6, kAlderLakeEngines,
	COUNT_OF(kAlderLakeEngines), 39, false, false, 0x130044, 0, 0 };
static const struct model kMeteorLake = { 0x7d01, 0x7d55, kMeteorLakeEngines,
	COUNT_OF(kMeteorLakeEngines), 39, false, true, 0xdfc,
	12u << 22 | 70 << 14 | 4, 13u << 22 | 4 };

static struct engine_state sState[MOST_ENGINES];
static struct intel_card_counts sTheirCounts;
static unsigned long sScreen, sScreenEnd;
static void (*sOwner)(unsigned int master);
static bool sMasterOn, sIgnoreResets, sOwnerRuns;
static int sMapped;
static int sFilesRead;


/* #pragma mark - the table and the registers */


static bool
is_screen(uint64_t place)
{
	if (place < sScreen || place >= sScreenEnd)
		return false;
	wrong("the driver changes where the screen is", place);
	return true;
}


/* an engine writes the table, because the driver may not on a Meteor Lake */
static void
table_written(uint64_t entry, uint64_t value)
{
	if (entry >= TABLE_SIZE / 8) {
		wrong("written behind the table", entry);
		return;
	}
	if (!is_screen(entry * PAGE)) {
		__atomic_store_n((uint64_t*)(sRegisters + TABLE + entry * 8), value,
			__ATOMIC_RELEASE);
	}
}


static bool
is_heard(int bank, unsigned int identity)
{
	const unsigned int class = identity >> 16 & 7;

	/* small_rings() has looked already */
	if (class == 4 && (identity >> 20 & 63) != 6)
		return true;
	return get(bank == 1 ? HEARD_VIDEO : class == 4 ? HEARD_SECRET
		: class == 5 ? HEARD_COMPUTE : HEARD_DRAW) != 0;
}


static void
engines_stop(const struct small* small)
{
	unsigned int i;

	for (i = 0; i < ENGINES; i++) {
		if (kEngines[i].half == small->half)
			sState[i].current = -1;
	}
}


/* the high half of the value says which bits of the low half count */
static void
set_masked(unsigned int offset, uint32_t value)
{
	const uint32_t mask = value >> 16;

	set(offset, (get(offset) & ~mask) | (value & mask));
}


/* True: that was all of it. */
static bool
i915_written(unsigned int offset, uint32_t value)
{
	const int half = offset >= VIDEO_HALF && sModel->hasTwoHalves;
	const unsigned int of = offset - half_base(half);
	unsigned int i;

	for (i = 0; i < ENGINES; i++) {
		const unsigned int base = kEngines[i].base;

		if (offset - base >= ENGINE_SPACE)
			continue;
		switch (offset - base) {
			case ENGINE_MODE:
			case ENGINE_LIST:
				set_masked(offset, value);
				break;
			case ENGINE_RESET:
				set_masked(offset, value);
				set_masked(offset, RESET_READY << 16
					| ((get(offset) & RESET_ASKED) != 0 ? RESET_READY : 0));
				break;
			case ENGINE_ERRORS:
				set(offset, get(offset) & ~value);
				break;
			default:
				set(offset, value);
		}
		return true;
	}
	if (offset == ALL_IRQ || offset == MASTER_IRQ) {
		wrong("the driver takes the interrupt that another one has", offset);
		return true;
	}
	if (of == RESET) {
		set(offset, value);
		if (sIgnoreResets)
			return true;
		if ((value & RESET_ALL) != 0)
			sTheirCounts.fullResets++;
		if ((value & (RESET_ALL | RESET_SMALL)) != 0)
			small_stops(&sSmall[half]);
		for (i = 0; (value & RESET_ALL) != 0 && i < ENGINES; i++) {
			if (kEngines[i].half == half)
				memset(sRegisters + kEngines[i].base, 0, ENGINE_SPACE);
		}
		set(offset, 0);
		return true;
	}
	if ((of >= FORGET_FIRST && of <= FORGET_LAST)
			|| (of >= 0x4260 && of <= 0x4274)) {
		/* done at once */
		set(offset, 0);
		return true;
	}
	return false;
}


static bool
i915_read(unsigned int offset, uint32_t* value)
{
	unsigned int i;

	for (i = 0; i < ENGINES; i++) {
		if (offset == kEngines[i].base + ENGINE_MODE) {
			*value = get(offset);
			if (sState[i].current < 0 || (*value & MODE_STOP) != 0)
				*value |= MODE_IDLE;
			return true;
		}
	}
	return false;
}


/* #pragma mark - who has an engine */


static bool
has_engine(const struct small* small, const struct context* context)
{
	const int current = sState[context->engine - kEngines].current;

	return current >= 0 && &small->contexts[current] == context;
}


/* what the driver says about one context, in pairs of a name and a number */
static void
new_policy(struct small* small, const uint32_t* word, unsigned int count)
{
	struct context* context = context_of(small, word[0]);
	unsigned int i;

	for (i = 1; context != NULL && i + 1 < count; i += 1 + (word[i] & 0xffff)) {
		switch (word[i] >> 16) {
			case POLICY_QUANTUM:
				context->quantum = TICKS(word[i + 1]);
				break;
			case POLICY_PATIENCE:
				context->patience = TICKS(word[i + 1]);
				break;
			case POLICY_PRIORITY:
				context->priority = word[i + 1];
				break;
		}
	}
}


/* The next one for this engine, or -1: who goes first, and of those in turn. */
static int
who_waits(const struct small* small, const struct engine* engine, int after)
{
	const int contexts = small->count - FIRST_CONTEXT;
	const int from = after < 0 ? 0 : after - FIRST_CONTEXT + 1;
	int best = -1;
	int i;

	for (i = 0; i < contexts; i++) {
		const int number = FIRST_CONTEXT + (from + i) % contexts;
		const struct context* context = &small->contexts[number];

		if (number != after && context->known && context->enabled
				&& context->rung && context->engine == engine
				&& (best < 0
					|| context->priority < small->contexts[best].priority))
			best = number;
	}
	return best;
}


static void
count_time(struct context* context)
{
	const uint64_t now = clock_ticks();

	context->time += now - context->seen;
	context->seen = now;
	own_store(context->place + PAGE + CONTEXT_TIME * 4, context->time);
	set(context->engine->base + ENGINE_OWN_TIME, context->time);
}


static void
come(struct small* small, struct engine_state* state, int number)
{
	struct context* context = &small->contexts[number];
	const uint64_t words = context->place + PAGE;
	const uint32_t control = own_load(words + CONTEXT_CONTROL * 4);
	const uint32_t batch = own_load(words + CONTEXT_BATCH * 4);
	/* "do not restore": there is nothing of an earlier time in it */
	const bool fresh = (control & 1) != 0;
	uint32_t each;
	int i;

	state->current = number;
	state->since = context->seen = clock_ticks();
	state->asked = 0;
	state->head = own_load(words + CONTEXT_HEAD * 4) & 0x1ffffc;
	context->mayStop = true;
	context->time = own_load(words + CONTEXT_TIME * 4);
	context->inBatch = !fresh && (batch & 1) != 0;
	context->batchHasTree = (batch & 2) != 0;
	context->batch = (uint64_t)own_load(words + CONTEXT_BATCH_HIGH * 4) << 32
		| (batch & ~3u);
	context->tree = (uint64_t)own_load(words + CONTEXT_TREE_HIGH * 4) << 32
		| own_load(words + CONTEXT_TREE * 4);
	for (i = 0; i < 16; i++) {
		const uint64_t place = words + (CONTEXT_NUMBERS + i * 4) * 4;

		context->number[i] = fresh ? 0
			: (uint64_t)own_load(place + 8) << 32 | own_load(place);
	}
	each = own_load(words + CONTEXT_EXTRA * 4);
	if ((each & 0x3f) != 0)
		do_each_time(context, each & ~0x3fu, (each & 0x3f) * 16);
	each = own_load(words + CONTEXT_EACH * 4);
	if ((each & 1) != 0)
		do_each_time(context, each & ~0xfffu, WORDS);
}


/* it goes, and can come back where it was */
static void
go(struct small* small, struct engine_state* state)
{
	const int number = state->current;
	struct context* context = &small->contexts[number];
	const uint64_t words = context->place + PAGE;
	int i;

	count_time(context);
	own_store(words + CONTEXT_CONTROL * 4,
		own_load(words + CONTEXT_CONTROL * 4) & ~1u);
	own_store(words + CONTEXT_HEAD * 4, state->head);
	own_store(words + CONTEXT_BATCH * 4, context->inBatch
		? (uint32_t)context->batch | 1 | (context->batchHasTree ? 2 : 0) : 0);
	own_store(words + CONTEXT_BATCH_HIGH * 4,
		context->inBatch ? context->batch >> 32 : 0);
	for (i = 0; i < 16; i++) {
		const uint64_t place = words + (CONTEXT_NUMBERS + i * 4) * 4;

		own_store(place, context->number[i]);
		own_store(place + 8, context->number[i] >> 32);
	}
	context->inBatch = false;
	state->current = -1;
	if (context->leaving) {
		context->leaving = false;
		send_event(small, LETTER_MODE_DONE, number, 0, 2);
	}
}


/* It did not go, or did what it may not: a reset of the engine takes it off, and the
   driver hears whose job it was. */
static void
end_context(struct small* small, struct engine_state* state)
{
	const int number = state->current;
	struct context* context = &small->contexts[number];

	count_time(context);
	if (sIgnoreResets) {
		/*	The engine does not come back. The small processor says so, and that
			is the last thing that the card does, both halves of it; the job keeps
			the engine. */
		const uint32_t which[3] = { context->engine->class,
			context->engine->place, 0 };

		send(small, 0, EVENT | LETTER_NO_RESET, which, 3);
		sBroken = XE_CARD_NO_ANSWER;
		sSmall[0].on = sSmall[1].on = false;
		return;
	}
	context->enabled = context->rung = false;
	context->inBatch = context->stuck = false;
	state->current = -1;
	sTheirCounts.resets++;
	send_event(small, LETTER_RESET, number, 0, 1);
	if (context->leaving) {
		context->leaving = false;
		send_event(small, LETTER_MODE_DONE, number, 0, 2);
	}
}


/* Some commands of the context that has the engine; false when it only waits. */
static bool
do_commands(struct small* small, struct engine_state* state)
{
	struct context* context = &small->contexts[state->current];
	const uint64_t words = context->place + PAGE;
	const uint32_t ring = own_load(words + CONTEXT_START * 4);
	const uint32_t size = (own_load(words + CONTEXT_RING * 4) & 0x1ff000) + PAGE;
	const uint32_t tail = own_load(words + CONTEXT_TAIL * 4) & 0x1ffff8;
	uint32_t word[WORDS];
	bool any = false;
	int turn;

	for (turn = 0; turn < TURN && !context->stuck; turn++) {
		uint64_t jump = 0;
		bool end = false;
		unsigned int count, i;

		if (!context->inBatch && state->head == tail) {
			context->rung = false;
			go(small, state);
			return true;
		}
#define NEXT_WORD(n) \
	(context->inBatch \
		? load(context, context->batch + (n) * 4, !context->batchHasTree) \
		: own_load(ring + (state->head + (n) * 4) % size))
		word[0] = NEXT_WORD(0);
		if (context->stuck)
			break;
		count = length_of(word[0]);
		for (i = 1; i < count; i++)
			word[i] = NEXT_WORD(i);
		for (; i < 16; i++)
			word[i] = 0;
#undef NEXT_WORD
		count = do_command(context, word, &jump, &end);
		if (count == 0)
			break;
		any = true;
		if (!context->inBatch)
			state->head = (state->head + count * 4) % size;
		else
			context->batch += count * 4;
		if (end) {
			if (!context->inBatch)
				wrong("the end of a batch in the ring", state->head);
			context->inBatch = false;
			sTheirCounts.batches++;
		} else if (jump != 0) {
			if (!context->inBatch)
				context->batchHasTree = (word[0] & 1 << 8) != 0;
			context->inBatch = true;
			context->batch = jump;
		}
	}
	if (context->stuck)
		end_context(small, state);
	else
		count_time(context);
	return any;
}


/*	One look at an engine: whose turn it is, and some of its commands. *_runs: it has
	to be looked at again, also when nothing comes. */
static bool
engine_turn(struct small* small, int which, bool* _runs)
{
	struct engine_state* state = &sState[which];
	int next;

	if ((get(kEngines[which].base + ENGINE_MODE) & MODE_STOP) != 0
			|| small->count == 0)
		return false;
	next = who_waits(small, &kEngines[which], state->current);
	if (state->current >= 0) {
		struct context* context = &small->contexts[state->current];
		const uint64_t now = clock_ticks();
		const uint32_t other = next >= 0 ? small->contexts[next].priority : ~0u;

		if (!context->leaving && other >= context->priority
				&& (next < 0 || other > context->priority || context->quantum == 0
					|| now - state->since < context->quantum)) {
			state->asked = 0;
		} else if (context->mayStop) {
			if (next >= 0)
				sTheirCounts.switches++;
			go(small, state);
		} else if (state->asked == 0) {
			state->asked = now;
		} else if (context->patience != 0
				&& now - state->asked > context->patience) {
			end_context(small, state);
		}
	}
	if (state->current < 0 && next >= 0)
		come(small, state, next);
	if (state->current < 0)
		return false;
	*_runs = true;
	return do_commands(small, state);
}


/* #pragma mark - the interrupt */


static uint32_t
master_level(void)
{
	return (sWaiting[0] != 0 ? 1 : 0) | (sWaiting[1] != 0 ? 2 : 0);
}


/* as the driver that has it does it */
static void*
interrupt_main(void* unused)
{
	pthread_mutex_lock(&sLock);
	while (!sQuit) {
		void (*owner)(unsigned int) = sOwner;
		const uint32_t level = master_level();

		if (level == 0 || owner == NULL || !sMasterOn) {
			pthread_cond_wait(&sChanged, &sLock);
			continue;
		}
		sMasterOn = false;
		sTheirCounts.interrupts++;
		sOwnerRuns = true;
		pthread_mutex_unlock(&sLock);
		gHostInterrupt = 1;
		owner(level);
		gHostInterrupt = 0;
		pthread_mutex_lock(&sLock);
		sOwnerRuns = false;
		pthread_cond_broadcast(&sChanged);
	}
	pthread_mutex_unlock(&sLock);
	return NULL;
}


int
lx_haiku_pci_enable_msi(int bus, int device, int function)
{
	host_fail("the driver takes the interrupt that another one has");
	return -ENODEV;
}


void
lx_haiku_pci_disable_msi(int bus, int device, int function)
{
	host_fail("the driver takes away the interrupt of another one");
}


void*
lx_haiku_install_interrupt(unsigned int vector, void (*hook)(void*), void* data)
{
	host_fail("the driver wants the interrupt that another one has");
	return NULL;
}


void
lx_haiku_remove_interrupt(void* handle)
{
}


/* #pragma mark - for the test */


static void plug(const struct model* model);


static void
set_up_i915(void)
{
	int half;

	/* 8 MB of entries, and nothing set apart for the screen */
	*(uint16_t*)&sConfig[CARD][0x50] = 3 << 6;
	sConfig[CARD][0x3c] = 11;
	if (sModel->hasTwoHalves) {
		/* 64 MB set apart, and the screen of the firmware at the start of it */
		set(0x108040, 2 << 8 | 3 << 6);
		*(uint16_t*)&sConfig[CARD][0x50] = 2 << 8 | 3 << 6;
		memset(sWindow + SET_APART, 0x36, PICTURE_BYTES);
		/* on: both engines for video, and that for the picture */
		set(VIDEO_HALF + FUSES_VIDEO, 1 << 16 | 5);
		/* and all banks of cache */
		set(FUSES_COUNT, 7 << 4);
		for (half = 0; half < 2; half++) {
			/* the firmware said that it may sleep, and where the small one is */
			set(half_base(half) + 0xa094, 6 << 16);
			set(half_base(half) + SMALL_PLACE, 0x200000 | 1);
			set(half_base(half) + SMALL_FENCE, 0x200000 | 1);
		}
		return;
	}
	/* six parts of sixteen units; here a 1 says that a part is not there */
	set(FUSES_SLICES, 1);
	set(FUSES_DRAW, 0x3f);
	set(FUSES_UNITS, 0);
	set(FUSES_VIDEO, 0);
	set(FUSES_CACHE, 0);
	/* 100 to 1300 MHz in steps of 50, best at 400 */
	set(0x145998, 2 << 16 | 8 << 8 | 26);
	set(0x145ef0, 8 << 8);
}


const struct intel_card_kind*
intel_card_kind(void)
{
	static const struct intel_card_kind kKinds[] = {
		{ "Alder Lake", 0x46a6, 19200000, 3, true, true },
		{ "Meteor Lake", 0x7d55, 19200000, 3, true, false },
	};
	const char* card = getenv("CARD");

	return &kKinds[card != NULL && card[0] == 'm' ? 1 : 0];
}


void
intel_card_plug(unsigned long start, unsigned long bytes)
{
	int i;

	memset(&sTheirCounts, 0, sizeof(sTheirCounts));
	sScreen = start;
	sScreenEnd = start + bytes;
	sIgnoreResets = false;
	sMasterOn = true;
	sMapped = 0;
	for (i = 0; i < MOST_ENGINES; i++)
		sState[i] = (struct engine_state){ .current = -1 };
	plug(intel_card_kind()->device == kMeteorLake.device ? &kMeteorLake
		: &kAlderLake);
}


void
intel_card_unplug(void)
{
	unsigned long i;

	if (sOwner != NULL)
		host_fail("the driver kept the interrupt");
	for (i = 0; sModel->hasTwoHalves && i < PICTURE_BYTES; i++) {
		if (sWindow[SET_APART + i] != 0x36) {
			host_fail("the driver wrote in the picture of the firmware");
			break;
		}
	}
	xe_card_unplug();
}


void
intel_card_set_device(unsigned short device)
{
	*(uint16_t*)&sConfig[CARD][0x02] = device;
}


int
intel_card_mapped(void)
{
	return __atomic_load_n(&sMapped, __ATOMIC_SEQ_CST);
}


void
intel_card_owner(void (*hook)(unsigned int master))
{
	pthread_mutex_lock(&sLock);
	sOwner = hook;
	pthread_cond_broadcast(&sChanged);
	/* the one of before does not run any more after this */
	while (sOwnerRuns)
		pthread_cond_wait(&sChanged, &sLock);
	pthread_mutex_unlock(&sLock);
}


void
intel_card_interrupts_on(void)
{
	pthread_mutex_lock(&sLock);
	sMasterOn = true;
	pthread_cond_broadcast(&sChanged);
	pthread_mutex_unlock(&sLock);
}


void
intel_card_ignore_resets(int ignore)
{
	pthread_mutex_lock(&sLock);
	sIgnoreResets = ignore != 0;
	pthread_mutex_unlock(&sLock);
}


int
intel_card_idle(void)
{
	bool busy = false;
	unsigned int i;

	pthread_mutex_lock(&sLock);
	for (i = 0; i < ENGINES; i++)
		busy |= sState[i].current >= 0;
	pthread_mutex_unlock(&sLock);
	return !busy;
}


void
intel_card_count(struct intel_card_counts* counts)
{
	pthread_mutex_lock(&sLock);
	*counts = sTheirCounts;
	pthread_mutex_unlock(&sLock);
}


/* what every engine is doing, for who looks for a fault */
void
intel_card_show(void)
{
	unsigned int i, half;
	int number;

	pthread_mutex_lock(&sLock);
	for (i = 0; sRegisters != NULL && i < ENGINES; i++) {
		fprintf(stderr, "%s: context %d, mode %x, ring at %x\n", kEngines[i].name,
			sState[i].current, get(kEngines[i].base + ENGINE_MODE),
			sState[i].head);
	}
	for (half = 0; sRegisters != NULL && half < 2; half++) {
		const struct small* small = &sSmall[half];

		fprintf(stderr, "small %u:%s%s, waiting %x %x, master %s\n", half,
			small->runs ? " runs" : "", small->on ? " reads" : "", sWaiting[0],
			sWaiting[1], sMasterOn ? "on" : "off");
		for (number = FIRST_CONTEXT; number < small->count; number++) {
			const struct context* context = &small->contexts[number];

			if (context->known) {
				fprintf(stderr, " %d on %s:%s%s%s%s goes %u, %u and %u ms\n", number,
					context->engine->name, context->enabled ? " on" : " off",
					context->rung ? " work" : "", context->leaving ? " leaves" : "",
					context->mayStop ? "" : " stays", context->priority,
					(unsigned int)(context->quantum / 19200),
					(unsigned int)(context->patience / 19200));
			}
		}
	}
	pthread_mutex_unlock(&sLock);
}


unsigned int
intel_card_register(unsigned int offset)
{
	unsigned int value;

	pthread_mutex_lock(&sLock);
	value = get(offset);
	pthread_mutex_unlock(&sLock);
	return value;
}


/* #pragma mark - the files */


void
intel_card_files(int files)
{
	sFiles = files;
	sFilesRead = 0;
	sVideoBad = files == INTEL_FILES_VIDEO_BAD;
}


int
intel_card_files_read(void)
{
	return __atomic_load_n(&sFilesRead, __ATOMIC_SEQ_CST);
}


static int read_firmware(const char* path, void** data, unsigned long* size);


/* Intel's own files, in the folder FIRMWARE. A file that is damaged is not one of
   those that R5 knows. */
int
intel_card_read_file(const char* path, void** data, unsigned long* size)
{
	const bool video = strstr(path, "huc") != NULL;
	int status;

	if (strstr(path, "/non-packaged/") != NULL || sFiles == INTEL_FILES_NONE)
		return -ENOENT;
	status = read_firmware(path, data, size);
	if (status != 0)
		return status;
	__atomic_add_fetch(&sFilesRead, 1, __ATOMIC_SEQ_CST);
	if (sFiles == INTEL_FILES_ALL_DAMAGED
			|| (sFiles == INTEL_FILES_VIDEO_DAMAGED && video))
		((char*)*data)[*size / 2] ^= 1 << 7;
	return 0;
}


/* these cards do not sleep in the test (i915_shell.cpp) */
void
intel_card_away(void)
{
	abort();
}


void
intel_card_back(int lost)
{
	abort();
}
