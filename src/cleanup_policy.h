#pragma once
#include "scheduler.h"

static ULONG _app_backoff (ULONG base, ULONG ineffective)
{
	// Two consecutive low-yield attempts start the backoff. Limit it to
	// four doublings and never exceed the supported one-hour cooldown.
	ULONG shift = ineffective > 1 ? min (ineffective - 1, 4UL) : 0;
	return min (base << shift, 3600UL);
}

static ULONG _app_nextstreak (ULONG streak, CLEANUP_RESULT result)
{
	if (result.attempted == result.failed || (result.measured && result.released < 16ULL * 1024 * 1024))
		return min (streak + 1, RETRY_HOLD_COUNT);
	return 0;
}

static BOOLEAN _app_availablelow (ULONG64 available, ULONG limit_mib)
{
	return available < limit_mib * 1024ULL * 1024;
}

// Pure policy: callers own the clock, system queries and worker lifetime.
typedef struct _AUTO_CLOCK
{
	ULONG64 start;
	BOOLEAN initialized;
} AUTO_CLOCK;

// Use awake time in 100 ns units. Only usage thresholds may fire at startup.
static BOOLEAN _app_elapsed (AUTO_CLOCK *clock, ULONG64 now, ULONG seconds, BOOLEAN immediate)
{
	if (!clock->initialized || now < clock->start)
	{
		if (!immediate)
		{
			clock->start = now;
			clock->initialized = TRUE;
		}
		return immediate;
	}
	return now - clock->start >= seconds * 10000000ULL;
}

static BOOLEAN _app_holdexpired (AUTO_CLOCK *hold, ULONG64 now, ULONG baseline, ULONG percent)
{
	return percent >= baseline + 5 || _app_elapsed (hold, now, 3600, TRUE);
}

static BOOLEAN _app_intervaldue (AUTO_CLOCK *clock, ULONG64 now, ULONG seconds, BOOLEAN combined)
{
	if (!_app_elapsed (clock, now, seconds, FALSE))
		return FALSE;
	// A scheduled RAM check consumes its tick even if pressure is low.
	// Actual cleanups reset the interval again on completion.
	if (combined)
		clock->start = now;
	return TRUE;
}

typedef struct _AUTO_INPUT
{
	ULONG regions;
	ULONG commit, commit_limit;
	ULONG standby_low, standby_all, standby_limit;
	BOOLEAN allow_freezes;
	BOOLEAN inherited_regions;
	BOOLEAN physical_high;
	BOOLEAN available_low;
	BOOLEAN interval_due;
	BOOLEAN combine_interval;
	BOOLEAN ram_paused;
	BOOLEAN cooldown_due;
} AUTO_INPUT;

typedef struct _AUTO_STATE
{
	ULONG commit_latch;
	ULONG standby_latch;
	ULONG triggers;
	BOOLEAN full_standby;
} AUTO_STATE;

static BOOLEAN _app_threshold (PULONG latch, ULONG percent, ULONG limit, BOOLEAN ready)
{
	// Limits are 10..100; zero disables the trigger. Failed samples never rearm it.
	if (*latch != limit || (percent <= 100 && percent + 5 <= limit))
		*latch = 0;

	if (!limit || *latch || percent > 100 || percent < limit || !ready)
		return FALSE;

	*latch = limit;
	return TRUE;
}

static ULONG _app_standbyregion (ULONG mask, BOOLEAN inherited, BOOLEAN allow_freezes)
{
	if (!(mask & REDUCT_MASK_AUTO))
		return 0;
	if (allow_freezes && (inherited || (mask & REDUCT_STANDBYLIST)))
		return REDUCT_STANDBYLIST;
	return (inherited || (mask & REDUCT_STANDBYPRIORITY0LIST)) ? REDUCT_STANDBYPRIORITY0LIST : 0;
}

static ULONG _app_evaluateauto (AUTO_STATE *state, const AUTO_INPUT *input)
{
	ULONG regions = input->regions & REDUCT_MASK_AUTO;
	ULONG mask = 0;
	state->triggers = 0;
	if (!input->allow_freezes)
		regions &= ~REDUCT_MASK_FREEZES;

	ULONG standby_region = _app_standbyregion (input->regions, input->inherited_regions, input->allow_freezes);
	BOOLEAN full_standby = standby_region == REDUCT_STANDBYLIST;
	if (state->full_standby != full_standby)
		state->standby_latch = 0;
	state->full_standby = full_standby;

	if (_app_threshold (&state->commit_latch, input->commit, input->commit_limit, input->cooldown_due && regions))
	{
		state->triggers |= TRIGGER_COMMIT;
		mask |= regions;
	}

	// Older configurations used a separate standby trigger. Once the user
	// edits the automatic profile, its unchecked regions are always excluded.
	ULONG percent = full_standby ? input->standby_all : input->standby_low;
	ULONG standby_limit = standby_region ? input->standby_limit : 0;
	if (_app_threshold (&state->standby_latch, percent, standby_limit, input->cooldown_due))
	{
		state->triggers |= TRIGGER_STANDBY;
		mask |= standby_region;
	}

	// Combined mode samples RAM on the periodic tick. Other triggers remain independent.
	BOOLEAN ram_due = regions && input->cooldown_due && !input->ram_paused;
	BOOLEAN ram_high = ram_due && input->physical_high;
	if (regions && input->interval_due && (!input->combine_interval || ram_high))
		state->triggers |= TRIGGER_INTERVAL;
	if (ram_high && (!input->combine_interval || input->interval_due))
		state->triggers |= TRIGGER_RAM;
	if (ram_due && input->available_low)
		state->triggers |= TRIGGER_AVAILABLE;
	if (state->triggers & (TRIGGER_RAM | TRIGGER_AVAILABLE | TRIGGER_INTERVAL))
		mask |= regions;

	return mask;
}
