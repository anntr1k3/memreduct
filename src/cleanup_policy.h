#pragma once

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

typedef struct _AUTO_INPUT
{
	ULONG regions;
	ULONG commit, commit_limit;
	ULONG standby, standby_limit;
	BOOLEAN full_standby;
	BOOLEAN physical_high;
	BOOLEAN interval_due;
	BOOLEAN cooldown_due;
} AUTO_INPUT;

typedef struct _AUTO_STATE
{
	ULONG commit_latch;
	ULONG standby_latch;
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

static ULONG _app_evaluateauto (AUTO_STATE *state, const AUTO_INPUT *input)
{
	ULONG regions = input->regions & REDUCT_MASK_ALL;
	ULONG mask = 0;
	if (!input->full_standby)
		regions &= ~REDUCT_MASK_FREEZES;

	if (state->full_standby != input->full_standby)
		state->standby_latch = 0;
	state->full_standby = input->full_standby;

	if (_app_threshold (&state->commit_latch, input->commit, input->commit_limit, input->cooldown_due && regions))
		mask |= regions;

	if (_app_threshold (&state->standby_latch, input->standby, input->standby_limit, input->cooldown_due))
		mask |= input->full_standby ? REDUCT_STANDBYLIST : REDUCT_STANDBYPRIORITY0LIST;

	if (input->interval_due || (input->cooldown_due && input->physical_high))
		mask |= regions;

	return mask;
}

static DWORD _app_resultcode (CLEANUP_RESULT result)
{
	if (result.attempted == result.failed)
		return 2;
	return result.failed ? 1 : ERROR_SUCCESS;
}
