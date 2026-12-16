/*
 * SPDX-License-Identifier: MIT
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 *
 * Step I6 of docs/design/INTEL-GPU-PLAN.md: power and speed of the Intel
 * render GPU, opt-in with "intel_power true" in the intel_extreme driver
 * settings (it needs "intel_kernel true").
 *
 * Without it the GT runs at the frequency the firmware left and never
 * enters RC6, because the backend holds forcewake from the start on. With
 * it, as Linux i915 does on the X1:
 *
 *  - At start, the register writes of the X1 trace in the trace's order
 *    (generated/trace-x1-gpu-1/out-intel/trace.txt, 133.5396 to 133.5484):
 *    RC6 off, the frequency limits from RP_STATE_CAP, the efficient
 *    frequency from PCODE, RPS, the PCODE frequency table, RC6.
 *  - The values are not copied as numbers: each is computed the way Linux
 *    6.18 computes it (gt/intel_rps.c, gt/intel_llc.c, gt/intel_rc6.c),
 *    from what this GPU reports, and the trace is the check: on the X1 they
 *    give the trace's values (named at each write).
 *  - At run time (not in the trace, which ends while the GT is parked),
 *    gt/intel_rps.c: the GT is "unparked" while it has work and "parked"
 *    when it is idle (intel_gt_pm.c). Unparked, the PM interrupts in GT
 *    bank 2 report that the GPU was busy (up) or idle (down) over the last
 *    evaluation interval, and rps_work() moves the requested frequency.
 *    Parked, the interrupts are off, the request drops to the idle
 *    frequency and RC6 is entered straight away (intel_rc6_park()); the
 *    backend then releases forcewake (intel_gpu_r5.cpp).
 *
 * Frequencies are in the hardware's units of 50/3 MHz (Gen 9 BC,
 * GEN9_FREQ_SCALER 3), as in Linux.
 */


#include "intel_gpu.h"
#include "intel_gpu_regs.h"

#include <string.h>


// Gen 9 BC: RP_STATE_CAP and PCODE count in 50 MHz, RPS in 50/3 MHz
static const uint32 kFreqScaler = 3;

// gen9_rps_enable(): the RPS events (rps->pm_events)
static const uint32 kRpsEvents = INTEL_GEN6_PM_RP_UP_THRESHOLD
	| INTEL_GEN6_PM_RP_DOWN_THRESHOLD;

// rps_set_power(): RP_CONTROL, the same in every mode on Gen 9
// (0xd92 in the trace)
static const uint32 kRpControl = INTEL_GEN6_RP_MEDIA_TURBO
	| INTEL_GEN6_RP_MEDIA_HW_NORMAL_MODE | INTEL_GEN6_RP_MEDIA_IS_GFX
	| INTEL_GEN6_RP_ENABLE | INTEL_GEN6_RP_UP_BUSY_AVG
	| INTEL_GEN6_RP_DOWN_IDLE_AVG;

// RC_CONTROL while the GT has work. Linux writes rc6->ctl_enable in
// intel_rc6_unpark(); on the X1 that write is 0 (trace, 133.547613), so the
// GT does not enter RC6 while it has work, only when parked.
static const uint32 kRc6Busy = 0;
// intel_rc6_park(): RC6 at once, software target RC6 (4: no RC6p on this
// GPU, "has_rc6p: no"); 0x40000 and 0x40000 in the trace
static const uint32 kRc6Park = INTEL_GEN6_RC_CTL_RC6_ENABLE;
static const uint32 kRc6ParkTarget = 4 << INTEL_RC_SW_TARGET_STATE_SHIFT;

// intel_pcode.c: __snb_pcode_rw() timeouts; a write waits 500 us, a read
// 500 us and then 20 ms more
static const bigtime_t kPcodeWriteTimeout = 500;
static const bigtime_t kPcodeReadTimeout = 20500;

// RC6 residency counts 1.28 us on Gen 9 BC (intel_rc6_residency_ns())
static const uint64 kRc6UnitNs = 1280;


enum rps_power {
	RPS_POWER_UNKNOWN = -1,
	RPS_LOW_POWER = 0,
	RPS_BETWEEN,
	RPS_HIGH_POWER
};

// rps_set_power(): evaluation intervals in microseconds and the busy
// percentage for an up and a down event, per mode
struct rps_thresholds {
	uint32	up_ei;
	uint32	up_percent;
	uint32	down_ei;
	uint32	down_percent;
};

static const rps_thresholds kThresholds[] = {
	{ 16000, 95, 32000, 85 },	// LOW_POWER
	{ 13000, 90, 32000, 75 },	// BETWEEN
	{ 10000, 85, 32000, 60 },	// HIGH_POWER
};

struct rps_state {
	uint32		rp0;		// RP_STATE_CAP, in 50/3 MHz
	uint32		rp1;
	uint32		rpn;
	uint32		min;		// softlimits = hardware limits (no sysfs here)
	uint32		max;
	uint32		idle;
	uint32		efficient;
	uint32		cur;		// the request to go back to when unparked
	uint32		last;		// the last RPNSWREQ written, ~0 unknown
	int32		adj;		// rps->last_adj
	int32		power;		// rps_power
	uint64		timestamp_hz;
	bool		active;		// unparked, PM interrupts on
	uint32		waiters;	// live clients sleeping on GPU work (num_waiters)
	uint32		pm_imr;		// shadow of GEN8_GT_IMR(2), under sIrqLock

	bigtime_t	log_at;
	uint32		requests;	// RPNSWREQ writes since the last line
	uint32		ups;
	uint32		downs;
	uint32		boosts;		// waitboosts since the last line

	// RC6 residency: GEN6_GT_GFX_RC6 is 32 bits and wraps after about
	// 91 minutes at 1.28 us. As intel_rc6_residency_ns() does, the
	// difference to the last raw value is added up, which is right while
	// it is read at least once per wrap: at every park and unpark and on
	// every log line. An idle stretch longer than a wrap loses whole wraps
	// (Linux has the same limit).
	uint32		rc6_raw;
	uint64		rc6_units;	// since power on

	// X1 stick 2 (16 Dec 2026): RC6 off for good after a corrupt power
	// context (pctx_corrupted()), and the parks and unparks since the last
	// line
	bool		rc6_off;
	uint32		parks;
	uint32		unparks;
	uint32		irq_sync_timeouts;
};

static rps_state sRps;
// Serialises gpu.pm_iir and GEN8_GT_IMR(2) between gen8_interrupt_handler()
// and thread context, as Linux's gt->irq_lock (gt/intel_rps.c)
static spinlock sIrqLock = B_SPINLOCK_INITIALIZER;


static void
rc6_update(intel_gpu& gpu)
{
	uint32 raw = intel_gpu_read(gpu, INTEL_GEN6_GT_GFX_RC6);
	sRps.rc6_units += (uint32)(raw - sRps.rc6_raw);
	sRps.rc6_raw = raw;
}


static inline uint32
mhz(uint32 units)
{
	return units * 50 / kFreqScaler;
}


static inline uint32
gen9_frequency(uint32 units)
{
	// GEN9_FREQUENCY()
	return units << 23;
}


static uint32
pm_interval(uint64 us)
{
	// intel_gt_ns_to_pm_interval(): CS timestamp ticks, in units of 16,
	// both rounded up. 16000 us at 12 MHz is the trace's RP_UP_EI 12000.
	uint64 ticks = (us * sRps.timestamp_hz + 999999) / 1000000;
	return (uint32)((ticks + 15) / 16);
}


// #pragma mark - PCODE


static bool
pcode_rw(intel_gpu& gpu, uint32 command, uint32* data, bigtime_t timeout)
{
	// __snb_pcode_rw(): the mailbox must be free, then data, data1, the
	// command with READY, and READY clears when PCODE is done
	if (!intel_gpu_wait(gpu, INTEL_GEN6_PCODE_MAILBOX,
			INTEL_GEN6_PCODE_READY, 0, kPcodeWriteTimeout)) {
		INTEL_KERNEL_LOG("power: PCODE mailbox busy before 0x%" B_PRIx32
			"\n", command);
		return false;
	}
	intel_gpu_write(gpu, INTEL_GEN6_PCODE_DATA, *data);
	intel_gpu_write(gpu, INTEL_GEN6_PCODE_DATA1, 0);
	intel_gpu_write(gpu, INTEL_GEN6_PCODE_MAILBOX,
		INTEL_GEN6_PCODE_READY | command);
	uint32 mailbox;
	if (!intel_gpu_wait(gpu, INTEL_GEN6_PCODE_MAILBOX,
			INTEL_GEN6_PCODE_READY, 0, timeout, &mailbox)) {
		INTEL_KERNEL_LOG("power: PCODE 0x%" B_PRIx32 " timed out (0x%08"
			B_PRIx32 ")\n", command, mailbox);
		return false;
	}
	*data = intel_gpu_read(gpu, INTEL_GEN6_PCODE_DATA);
	// gen7_check_mailbox_status(): 0 is success
	uint32 error = intel_gpu_read(gpu, INTEL_GEN6_PCODE_MAILBOX)
		& INTEL_GEN6_PCODE_ERROR_MASK;
	if (error != 0) {
		INTEL_KERNEL_LOG("power: PCODE 0x%" B_PRIx32 " error 0x%" B_PRIx32
			"\n", command, error);
		return false;
	}
	return true;
}


// #pragma mark - RPS


static uint32
rps_pm_mask(uint32 value)
{
	// gen6_rps_pm_mask() and rps_pm_sanitize_mask(): interrupts only for a
	// way the frequency can still go; bit 31 must be 0 on Gen 8 to 10
	uint32 mask = 0;
	if (value > sRps.min)
		mask |= INTEL_GEN6_PM_RP_DOWN_THRESHOLD;
	if (value < sRps.max)
		mask |= INTEL_GEN6_PM_RP_UP_THRESHOLD;
	mask &= kRpsEvents;
	return ~mask & ~INTEL_GEN8_PMINTR_DISABLE_REDIRECT_TO_GUC;
}


static uint32
rps_limits(uint32 value)
{
	// rps_limits(), Gen 9
	uint32 limits = sRps.max << 23;
	if (value <= sRps.min)
		limits |= sRps.min << 14;
	return limits;
}


static void
rps_set_power(intel_gpu& gpu, int32 power)
{
	// rps_set_power(): nothing when the mode stays
	if (power < RPS_LOW_POWER || power > RPS_HIGH_POWER)
		power = RPS_LOW_POWER;
	if (power == sRps.power)
		return;
	const rps_thresholds& t = kThresholds[power];
	intel_gpu_write(gpu, INTEL_GEN6_RP_UP_EI, pm_interval(t.up_ei));
	intel_gpu_write(gpu, INTEL_GEN6_RP_UP_THRESHOLD,
		pm_interval(t.up_ei * t.up_percent / 100));
	intel_gpu_write(gpu, INTEL_GEN6_RP_DOWN_EI, pm_interval(t.down_ei));
	intel_gpu_write(gpu, INTEL_GEN6_RP_DOWN_THRESHOLD,
		pm_interval(t.down_ei * t.down_percent / 100));
	intel_gpu_write(gpu, INTEL_GEN6_RP_CONTROL, kRpControl);
	sRps.power = power;
}


static void
rps_set_thresholds(intel_gpu& gpu, uint32 value)
{
	// gen6_rps_set_thresholds(): compared with the current request
	int32 power = sRps.power;
	switch (power) {
		case RPS_LOW_POWER:
			if (value > sRps.efficient + 1 && value > sRps.cur)
				power = RPS_BETWEEN;
			break;
		case RPS_BETWEEN:
			if (value <= sRps.efficient && value < sRps.cur)
				power = RPS_LOW_POWER;
			else if (value >= sRps.rp0 && value > sRps.cur)
				power = RPS_HIGH_POWER;
			break;
		case RPS_HIGH_POWER:
			if (value < (sRps.rp1 + sRps.rp0) / 2 && value < sRps.cur)
				power = RPS_BETWEEN;
			break;
	}
	// the lowest and highest bins are special
	if (value <= sRps.min)
		power = RPS_LOW_POWER;
	if (value >= sRps.max)
		power = RPS_HIGH_POWER;
	rps_set_power(gpu, power);
}


static void
rps_set(intel_gpu& gpu, uint32 value, bool update)
{
	// rps_set() and gen6_rps_set()
	if (value == sRps.last)
		return;
	intel_gpu_write(gpu, INTEL_GEN6_RPNSWREQ, gen9_frequency(value));
	if (update)
		rps_set_thresholds(gpu, value);
	sRps.last = value;
	sRps.requests++;
}


static void
rps_request(intel_gpu& gpu, uint32 value)
{
	// intel_rps_set() while active: the request, then the interrupt
	// limits and mask for the new frequency
	rps_set(gpu, value, true);
	intel_gpu_write(gpu, INTEL_GEN6_RP_INTERRUPT_LIMITS, rps_limits(value));
	intel_gpu_write(gpu, INTEL_GEN6_PMINTRMSK, rps_pm_mask(value));
	sRps.cur = value;
}


static void
rps_pm_imr_mask(intel_gpu& gpu, uint32 events)
{
	// gen6_gt_pm_mask_irq(): mask only the requested PM events, preserving
	// the other bits (GuC) in GEN8_GT_IMR(2). Caller holds sIrqLock.
	sRps.pm_imr |= events;
	intel_gpu_write(gpu, INTEL_GEN8_GT_IMR(2), sRps.pm_imr);
}


static void
rps_pm_imr_unmask(intel_gpu& gpu, uint32 events)
{
	// gen6_gt_pm_unmask_irq(): unmask only the requested PM events.
	// Caller holds sIrqLock.
	sRps.pm_imr &= ~events;
	intel_gpu_write(gpu, INTEL_GEN8_GT_IMR(2), sRps.pm_imr);
}


static void
rps_interrupts_off(intel_gpu& gpu)
{
	// rps_disable_interrupts() (gt/intel_rps.c): mask PMINTRMSK and bank 2
	// IMR/IER, then intel_synchronize_irq(), then clear IIR and pm_iir
	// (no separate workqueue to cancel_work_sync: power_work runs under
	// sGpuLock).
	intel_gpu_write(gpu, INTEL_GEN6_PMINTRMSK,
		~0u & ~INTEL_GEN8_PMINTR_DISABLE_REDIRECT_TO_GUC);
	cpu_status state = disable_interrupts();
	acquire_spinlock(&sIrqLock);
	rps_pm_imr_mask(gpu, kRpsEvents);
	intel_gpu_write(gpu, INTEL_GEN8_GT_IER(2), 0);
	intel_gpu_read(gpu, INTEL_GEN8_GT_IMR(2));
	release_spinlock(&sIrqLock);
	restore_interrupts(state);

	intel_gpu_power_sync_irq(gpu, "rps off");

	state = disable_interrupts();
	acquire_spinlock(&sIrqLock);
	intel_gpu_write(gpu, INTEL_GEN8_GT_IIR(2), kRpsEvents);
	intel_gpu_write(gpu, INTEL_GEN8_GT_IIR(2), kRpsEvents);
	intel_gpu_read(gpu, INTEL_GEN8_GT_IIR(2));
	atomic_set(&gpu.pm_iir, 0);
	release_spinlock(&sIrqLock);
	restore_interrupts(state);
}


static void
rps_interrupts_on(intel_gpu& gpu)
{
	// rps_enable_interrupts(): IIR cleared, then enabled and unmasked
	// (gen6_gt_pm_reset_iir(), gen6_gt_pm_enable_irq()), then PMINTRMSK
	cpu_status state = disable_interrupts();
	acquire_spinlock(&sIrqLock);
	atomic_set(&gpu.pm_iir, 0);
	intel_gpu_write(gpu, INTEL_GEN8_GT_IIR(2), kRpsEvents);
	intel_gpu_write(gpu, INTEL_GEN8_GT_IIR(2), kRpsEvents);
	intel_gpu_write(gpu, INTEL_GEN8_GT_IER(2), kRpsEvents);
	rps_pm_imr_unmask(gpu, kRpsEvents);
	intel_gpu_read(gpu, INTEL_GEN8_GT_IMR(2));
	release_spinlock(&sIrqLock);
	restore_interrupts(state);
	intel_gpu_write(gpu, INTEL_GEN6_PMINTRMSK, rps_pm_mask(sRps.last));
}


void
intel_gpu_power_sync_irq(intel_gpu& gpu, const char* where)
{
	for (int32 i = 0; i < 1000 && atomic_get(&gpu.irq_busy) != 0; i++)
		spin(1);
	if (atomic_get(&gpu.irq_busy) != 0) {
		sRps.irq_sync_timeouts++;
		INTEL_KERNEL_LOG("power: %s irq sync timed out (irq_busy %" B_PRId32
			")\n", where, atomic_get(&gpu.irq_busy));
	}
}


// X1 stick 2 (16 Dec 2026): Linux checks the RC6 power context at RC6
// enable and at every park on a GPU with NEEDS_RC6_CTX_CORRUPTION_WA
// (graphics version 9, gt/intel_rc6.c pctx_corrupted(), CVE-2019-0154);
// GEN8_RC6_CTX_INFO 0 means the context is corrupt, and RC6 goes off until
// the next start ("RC6 context corruption, disabling runtime power
// management"). R5 parked into RC6 without the check.
static bool
rc6_context_ok(intel_gpu& gpu, const char* where)
{
	if (sRps.rc6_off)
		return false;
	if (intel_gpu_read(gpu, INTEL_GEN8_RC6_CTX_INFO) != 0)
		return true;
	sRps.rc6_off = true;
	intel_gpu_write(gpu, INTEL_GEN6_RC_CONTROL, 0);
	INTEL_KERNEL_LOG("power: RC6 context corruption (%s), RC6 off\n", where);
	return false;
}


// #pragma mark - start


status_t
intel_gpu_power_start(intel_gpu& gpu, uint64 timestampHz)
{
	memset(&sRps, 0, sizeof(sRps));
	sRps.timestamp_hz = timestampHz;
	sRps.last = ~0u;
	sRps.pm_imr = ~0u;
	sRps.power = RPS_POWER_UNKNOWN;
	if (timestampHz == 0) {
		INTEL_KERNEL_LOG("power: no CS timestamp frequency, off\n");
		return B_ERROR;
	}

	// 1. intel_rc6_sanitize() -> __intel_rc6_disable() (trace 133.539665)
	intel_gpu_write(gpu, INTEL_GEN9_PG_ENABLE, 0);
	intel_gpu_write(gpu, INTEL_GEN6_RC_CONTROL, 0);
	intel_gpu_write(gpu, INTEL_GEN6_RC_STATE, 0);

	// 2. gen6_rps_init(): the limits. Gen 9 BC: RP0 in bits 7:0, RP1 in
	//    15:8, RPn in 23:16, in 50 MHz (0x00060616 on the X1: 1100, 300
	//    and 300 MHz)
	uint32 cap = intel_gpu_read(gpu, INTEL_GEN6_RP_STATE_CAP);
	sRps.rp0 = (cap & 0xff) * kFreqScaler;
	sRps.rp1 = ((cap >> 8) & 0xff) * kFreqScaler;
	sRps.rpn = ((cap >> 16) & 0xff) * kFreqScaler;
	if (sRps.rp0 == 0 || sRps.rpn == 0 || sRps.rpn > sRps.rp0) {
		INTEL_KERNEL_LOG("power: RP_STATE_CAP 0x%08" B_PRIx32 " makes no "
			"sense, off\n", cap);
		return B_ERROR;
	}
	sRps.min = sRps.rpn;
	sRps.max = sRps.rp0;
	sRps.idle = sRps.rpn;
	sRps.efficient = sRps.rp1;
	if (sRps.efficient < sRps.min)
		sRps.efficient = sRps.min;
	if (sRps.efficient > sRps.max)
		sRps.efficient = sRps.max;

	// 3. The efficient frequency (RPe) from PCODE: HSW_PCODE_DYNAMIC_DUTY_
	//    CYCLE_CONTROL, bits 15:8 (0x16000600 on the X1: 300 MHz)
	uint32 ddcc = 0;
	if (pcode_rw(gpu, INTEL_HSW_PCODE_DYNAMIC_DUTY_CYCLE_CONTROL, &ddcc,
			kPcodeReadTimeout)) {
		uint32 efficient = ((ddcc >> 8) & 0xff) * kFreqScaler;
		if (efficient < sRps.min)
			efficient = sRps.min;
		if (efficient > sRps.max)
			efficient = sRps.max;
		sRps.efficient = efficient;
	}
	sRps.cur = sRps.efficient;

	// 4. gen6_rps_init(): every PM interrupt masked (0x7fffffff), then
	//    intel_rc6_init() disables RC6 again (trace 133.544745 to .544820)
	intel_gpu_write(gpu, INTEL_GEN6_PMINTRMSK,
		~0u & ~INTEL_GEN8_PMINTR_DISABLE_REDIRECT_TO_GUC);
	intel_gpu_write(gpu, INTEL_GEN9_PG_ENABLE, 0);
	intel_gpu_write(gpu, INTEL_GEN6_RC_CONTROL, 0);
	intel_gpu_write(gpu, INTEL_GEN6_RC_STATE, 0);

	// 5. gen9_rps_enable(): the media turbo frequency at RP1, the idle
	//    hysteresis, then rps_reset(): the lowest frequency with the
	//    LOW_POWER thresholds (0x09000000, 0xa, 0x09000000, 0x2ee0,
	//    0x2c88, 0x5dc0, 0x4fb0, 0xd92 in the trace)
	intel_gpu_write(gpu, INTEL_GEN6_RC_VIDEO_FREQ, gen9_frequency(sRps.rp1));
	intel_gpu_write(gpu, INTEL_GEN6_RP_IDLE_HYSTERSIS, 10);
	rps_set(gpu, sRps.min, true);

	// 6. gen6_update_ring_freq() (gt/intel_llc.c): one PCODE entry per GPU
	//    frequency from RP0 down to RPn, in 50 MHz; on Gen 9 the ring
	//    frequency is the GPU frequency and the IA ratio 0 (0x160016 down
	//    to 0x60006 in the trace)
	uint32 tableFailed = 0;
	uint32 entries = 0;
	for (uint32 f = sRps.max / kFreqScaler; f >= sRps.min / kFreqScaler;
			f--) {
		uint32 data = f << 16 | f;
		if (!pcode_rw(gpu, INTEL_GEN6_PCODE_WRITE_MIN_FREQ_TABLE, &data,
				kPcodeWriteTimeout))
			tableFailed++;
		entries++;
		if (f == 0)
			break;
	}

	// 7. gen9_rc6_enable(): wake rate limit 54 << 16, evaluation interval
	//    125000, idle hysteresis 25, the engines' idle limit 10, no RC
	//    sleep, power-gating hysteresis 250 (render and media), RC6
	//    threshold 37500, render and media power gating on. The order is
	//    the trace's (133.547449 to .547503).
	intel_gpu_write(gpu, INTEL_GEN6_RC6_WAKE_RATE_LIMIT, 54 << 16);
	intel_gpu_write(gpu, INTEL_GEN6_RC_EVALUATION_INTERVAL, 125000);
	intel_gpu_write(gpu, INTEL_GEN6_RC_IDLE_HYSTERSIS, 25);
	intel_gpu_write(gpu, INTEL_RING_MAX_IDLE(INTEL_RENDER_RING_BASE), 10);
	intel_gpu_write(gpu, INTEL_RING_MAX_IDLE(INTEL_BLT_RING_BASE), 10);
	intel_gpu_write(gpu, INTEL_RING_MAX_IDLE(INTEL_BSD_RING_BASE), 10);
	intel_gpu_write(gpu, INTEL_RING_MAX_IDLE(INTEL_VEBOX_RING_BASE), 10);
	// Intel A (13 Dec 2026): written even with the GuC off (trace
	// 133.547495, gen9_rc6_enable())
	intel_gpu_write(gpu, INTEL_GUC_MAX_IDLE_COUNT, 0xa);
	intel_gpu_write(gpu, INTEL_GEN6_RC_SLEEP, 0);
	intel_gpu_write(gpu, INTEL_GEN9_MEDIA_PG_IDLE_HYSTERESIS, 250);
	intel_gpu_write(gpu, INTEL_GEN9_RENDER_PG_IDLE_HYSTERESIS, 250);
	intel_gpu_write(gpu, INTEL_GEN6_RC6_THRESHOLD, 37500);
	intel_gpu_write(gpu, INTEL_GEN9_PG_ENABLE,
		INTEL_GEN9_RENDER_PG_ENABLE | INTEL_GEN9_MEDIA_PG_ENABLE);

	// intel_rc6_enable(): the power context check (0x0fc004c3 on the X1,
	// trace 133.548380)
	uint32 contextInfo = intel_gpu_read(gpu, INTEL_GEN8_RC6_CTX_INFO);
	rc6_context_ok(gpu, "enable");

	INTEL_KERNEL_LOG("power: RC6_CTX_INFO 0x%08" B_PRIx32 "\n", contextInfo);
	INTEL_KERNEL_LOG("power: RP0 %" B_PRIu32 " MHz, RP1 %" B_PRIu32
		" MHz, RPn %" B_PRIu32 " MHz, efficient %" B_PRIu32 " MHz, "
		"frequency table %" B_PRIu32 " entries%s, EI up %" B_PRIu32 "\n",
		mhz(sRps.rp0), mhz(sRps.rp1), mhz(sRps.rpn), mhz(sRps.efficient),
		entries, tableFailed != 0 ? " (failed)" : "", pm_interval(16000));

	// 8. The trace parks the GT next, as nothing runs; here the backend
	//    has work in flight or parks on its next idle look. Start busy.
	gpu.pm_iir = 0;
	sRps.rc6_raw = intel_gpu_read(gpu, INTEL_GEN6_GT_GFX_RC6);
	sRps.rc6_units = 0;
	sRps.rc6_off = contextInfo == 0;
	gpu.power_on = true;
	intel_gpu_power_unpark(gpu);
	INTEL_KERNEL_LOG("power: on\n");
	return B_OK;
}


// #pragma mark - park and unpark


void
intel_gpu_power_unpark(intel_gpu& gpu)
{
	if (!gpu.power_on || sRps.active)
		return;
	// __gt_unpark(): intel_rc6_unpark(), then intel_rps_unpark()
	rc6_update(gpu);
	intel_gpu_write(gpu, INTEL_GEN6_RC_CONTROL, kRc6Busy);
	sRps.active = true;
	sRps.unparks++;
	uint32 value = sRps.cur;
	if (value < sRps.min)
		value = sRps.min;
	if (value > sRps.max)
		value = sRps.max;
	rps_request(gpu, value);
	atomic_set(&gpu.pm_iir, 0);
	rps_interrupts_on(gpu);
}


void
intel_gpu_power_park(intel_gpu& gpu)
{
	if (!gpu.power_on || !sRps.active)
		return;
	// __gt_park(): intel_rps_park(), then intel_rc6_park()
	rc6_update(gpu);
	sRps.active = false;
	sRps.parks++;
	rps_interrupts_off(gpu);
	if (sRps.last > sRps.idle) {
		// the idle frequency, thresholds unchanged
		rps_set(gpu, sRps.idle, false);
		// the idle point counts as a down event for the next unpark
		// X1 boot i7d: -2 as Linux 6.18 (it applies Cherryview's even
		// step to all); this said -1
		int32 adj = sRps.adj < 0 ? sRps.adj * 2 : -2;
		sRps.adj = adj;
		int32 cur = (int32)sRps.cur + adj;
		sRps.cur = cur < (int32)sRps.min ? sRps.min : (uint32)cur;
		if (sRps.cur < sRps.efficient) {
			sRps.cur = sRps.efficient;
			sRps.adj = 0;
		}
	}
	// intel_rc6_park(): RC6 only with a sound power context
	if (!rc6_context_ok(gpu, "park"))
		return;
	intel_gpu_write(gpu, INTEL_GEN6_RC_CONTROL, kRc6Park);
	intel_gpu_write(gpu, INTEL_GEN6_RC_STATE, kRc6ParkTarget);
}


// #pragma mark - work


void
intel_gpu_power_interrupt(intel_gpu& gpu, uint32 iir)
{
	// gen6_rps_irq_handler(): keep the events, mask only those PM events
	// until the work ran (bank 2 IMR needs no forcewake); serialised with
	// thread context by sIrqLock (interrupts are already disabled in ISR)
	uint32 events = iir & kRpsEvents;
	if (events == 0)
		return;
	acquire_spinlock(&sIrqLock);
	atomic_or(&gpu.pm_iir, (int32)events);
	rps_pm_imr_mask(gpu, events);
	release_spinlock(&sIrqLock);
	intel_gpu_kernel_interrupt();
}


void
intel_gpu_power_work(intel_gpu& gpu)
{
	if (!gpu.power_on || !sRps.active)
		return;
	cpu_status state = disable_interrupts();
	acquire_spinlock(&sIrqLock);
	uint32 iir = (uint32)atomic_get_and_set(&gpu.pm_iir, 0);
	release_spinlock(&sIrqLock);
	restore_interrupts(state);

	// rps_work(): client_boost stays true while any client is waiting
	// (sRps.waiters > 0), so DOWN is blocked across passes while a waiter
	// sleeps, preventing max / max-1 oscillation.
	bool boost = sRps.waiters > 0;

	if ((iir & kRpsEvents) != 0 || (boost && sRps.cur < sRps.max)) {
		int32 adj = sRps.adj;
		int32 value = (int32)sRps.cur;
		if (boost && sRps.cur < sRps.max) {
			value = (int32)sRps.max;
			adj = 0;
		} else if ((iir & INTEL_GEN6_PM_RP_UP_THRESHOLD) != 0) {
			adj = adj > 0 ? adj * 2 : 1;
			if (sRps.cur >= sRps.max)
				adj = 0;
			value += adj;
			sRps.ups++;
		} else if (boost) {
			adj = 0;
		} else if ((iir & INTEL_GEN6_PM_RP_DOWN_THRESHOLD) != 0) {
			adj = adj < 0 ? adj * 2 : -1;
			if (sRps.cur <= sRps.min)
				adj = 0;
			value += adj;
			sRps.downs++;
		} else
			adj = 0;
		if (value < (int32)sRps.min)
			value = (int32)sRps.min;
		if (value > (int32)sRps.max)
			value = (int32)sRps.max;
		rps_request(gpu, (uint32)value);
		sRps.adj = adj;
		if ((iir & kRpsEvents) != 0) {
			// the events were masked by the interrupt handler
			state = disable_interrupts();
			acquire_spinlock(&sIrqLock);
			if (gpu.power_on && sRps.active)
				rps_pm_imr_unmask(gpu, kRpsEvents);
			release_spinlock(&sIrqLock);
			restore_interrupts(state);
		}
	}

	// One line a second at most while the GT has work: what was asked,
	// what the GPU runs at (RPSTAT1 CAGF), and RC6 since power on
	bigtime_t now = system_time();
	if (now - sRps.log_at < 1000000)
		return;
	sRps.log_at = now;
	uint32 rpstat = intel_gpu_read(gpu, INTEL_GEN6_RPSTAT1);
	uint32 actual = (rpstat & INTEL_GEN9_CAGF_MASK) >> INTEL_GEN9_CAGF_SHIFT;
	rc6_update(gpu);
	INTEL_KERNEL_LOG("power: request %" B_PRIu32 " MHz, actual %" B_PRIu32
		" MHz, %" B_PRIu32 " up and %" B_PRIu32 " down events, %" B_PRIu32
		" boosts, %" B_PRIu32 " requests, RC6 %" B_PRIu64
		" ms since power on%s, %" B_PRIu32 " parks, %" B_PRIu32
		" unparks, waiters %" B_PRIu32 ", kswitch %" B_PRIu32 ", rtcr %"
		B_PRIu32 ", fw_to %" B_PRIu32 ", irq_to %" B_PRIu32 "\n",
		mhz(sRps.cur), mhz(actual), sRps.ups, sRps.downs, sRps.boosts,
		sRps.requests, sRps.rc6_units * kRc6UnitNs / 1000000,
		sRps.rc6_off ? " (RC6 off)" : "", sRps.parks, sRps.unparks,
		sRps.waiters, gpu.diag_kswitch, gpu.diag_rtcr,
		gpu.diag_fw_timeouts, sRps.irq_sync_timeouts);
	sRps.parks = 0;
	sRps.unparks = 0;
	sRps.ups = 0;
	sRps.boosts = 0;
	sRps.downs = 0;
	sRps.requests = 0;
	gpu.diag_kswitch = 0;
	gpu.diag_rtcr = 0;
	gpu.diag_fw_timeouts = 0;
	sRps.irq_sync_timeouts = 0;
}


bigtime_t
intel_gpu_power_park_delay()
{
	// the down evaluation interval of the current mode (rps_set_power())
	int32 power = sRps.power;
	if (power < RPS_LOW_POWER || power > RPS_HIGH_POWER)
		power = RPS_LOW_POWER;
	return (bigtime_t)kThresholds[power].down_ei;
}


void
intel_gpu_power_boost(intel_gpu& gpu, bool hasWork)
{
	// intel_rps_boost(): always increment the live waiter count so it stays
	// balanced with intel_gpu_power_boost_end(); kick rps_work() when
	// unparked with unfinished work and below max frequency.
	bool first = sRps.waiters++ == 0;
	if (!gpu.power_on || !sRps.active || !hasWork)
		return;
	if (first || sRps.cur < sRps.max) {
		if (sRps.cur < sRps.max)
			sRps.boosts++;
		intel_gpu_power_work(gpu);
	}
}


void
intel_gpu_power_boost_end(intel_gpu& /*gpu*/)
{
	// intel_rps_dec_waiters()
	if (sRps.waiters > 0)
		sRps.waiters--;
}


// #pragma mark - stop


void
intel_gpu_power_stop(intel_gpu& gpu)
{
	// intel_rps_disable() -> gen6_rps_disable(): RP_CONTROL 0; then
	// intel_rc6_disable() -> __intel_rc6_disable(): power gating, RC6 and
	// the RC state off. Also when intel_power never started: these are
	// the trace's first writes at load, so they leave the GT as a fresh
	// start finds it.
	sRps.active = false;
	gpu.power_on = false;
	rps_interrupts_off(gpu);
	intel_gpu_write(gpu, INTEL_GEN6_RP_CONTROL, 0);
	intel_gpu_write(gpu, INTEL_GEN9_PG_ENABLE, 0);
	intel_gpu_write(gpu, INTEL_GEN6_RC_CONTROL, 0);
	intel_gpu_write(gpu, INTEL_GEN6_RC_STATE, 0);
}
