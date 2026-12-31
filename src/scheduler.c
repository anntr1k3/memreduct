// Mem Reduct
// Copyright (c) 2011-2027 Henry++

#include "main.h"

#include "scheduler.h"
#include "cleanup_policy.h"
#include "exclusions.h"
#include "regions.h"

static AUTO_STATE auto_state;
static AUTO_STATE previous_state;
static AUTO_CLOCK interval_clock;
static AUTO_CLOCK cooldown_clock;
static AUTO_CLOCK hold_clock;
static ULONG ineffective;
static ULONG last_ram_percent;
static BOOLEAN exclusion_paused;
static WCHAR pause_reason[128];

BOOLEAN _app_ramheld (void)
{
	return ineffective >= RETRY_HOLD_COUNT && _r_config_getboolean (L"AdaptiveCooldown", FALSE, NULL);
}

BOOLEAN _app_autopause (_Out_writes_opt_ (length) LPWSTR reason, _In_ ULONG length)
{
	if (reason && length)
		_r_str_copy (reason, length, exclusion_paused ? pause_reason : L"");

	return exclusion_paused;
}

ULONG _app_availablelimit (void)
{
	return _r_calc_clamp (_r_config_getulong (L"AvailableLimitMiB", 1024, NULL), 1, AVAILABLE_MAX_MIB);
}

ULONG _app_effectivecooldown (void)
{
	if (!_r_config_getboolean (L"AdaptiveCooldown", FALSE, NULL))
		ineffective = 0;
	return _app_backoff (_app_getcooldownvalue (), ineffective);
}

ULONG _app_getlimitvalue ()
{
	return _r_calc_clamp (_r_config_getulong (L"AutoreductValue", DEFAULT_AUTOREDUCT_VAL, NULL), 0, 100);
}

ULONG _app_getintervalvalue ()
{
	return _r_calc_clamp (_r_config_getulong (L"AutoreductIntervalValue", DEFAULT_AUTOREDUCTINTERVAL_VAL, NULL), 1, 1440);
}

ULONG _app_getcooldownvalue ()
{
	return _r_calc_clamp (_r_config_getulong (L"AutoreductCooldown", AUTOREDUCT_COOLDOWN, NULL), 5, 3600);
}

ULONG _app_getcommittedlimitvalue ()
{
	return _r_calc_clamp (_r_config_getulong (L"AutoreductCommittedValue", 90, NULL), 10, 100);
}

ULONG _app_getstandbylimitvalue ()
{
	return _r_calc_clamp (_r_config_getulong (L"AutoreductStandbyValue", 50, NULL), 10, 100);
}

VOID _app_resetautoreductinterval ()
{
	interval_clock.initialized = QueryUnbiasedInterruptTime (&interval_clock.start) != FALSE;
}

static VOID _app_resetautoreductcooldown ()
{
	cooldown_clock.initialized = QueryUnbiasedInterruptTime (&cooldown_clock.start) != FALSE;
}

VOID _app_recordcleanup (CLEANUP_RESULT result, ULONG triggers)
{
	if (_r_config_getboolean (L"AdaptiveCooldown", FALSE, NULL) &&
		(triggers & (TRIGGER_RAM | TRIGGER_AVAILABLE)))
	{
		ineffective = _app_nextstreak (ineffective, result);
		if (result.measured)
			last_ram_percent = result.after_percent;
		if (ineffective == RETRY_HOLD_COUNT)
			hold_clock.initialized = QueryUnbiasedInterruptTime (&hold_clock.start) != FALSE;
	}
	else if (!triggers)
		ineffective = 0;
	if (result.attempted & ~result.failed)
		_r_config_setlong64 (L"StatisticLastReduct", _r_unixtime_now (), NULL);

	// Rate-limit unsuccessful attempts too.
	_app_resetautoreductinterval ();
	_app_resetautoreductcooldown ();
}

BOOLEAN _app_needsstandby (void)
{
	return _r_config_getboolean (L"AutoreductStandbyEnable", FALSE, NULL);
}

ULONG _app_standbytrigger (void)
{
	if (!_app_needsstandby ())
		return 0;
	BOOLEAN inherited;
	ULONG mask = _app_autoregions (&inherited);
	return _app_standbyregion (mask, inherited, _r_config_getboolean (L"IsAllowStandbyListCleanup", FALSE, NULL));
}

ULONG _app_intervalleft (void)
{
	ULONG64 now;
	ULONG interval = _app_getintervalvalue () * 60;
	if (!interval_clock.initialized || !QueryUnbiasedInterruptTime (&now) || now < interval_clock.start)
		return MAXULONG;
	ULONG64 elapsed = (now - interval_clock.start) / 10000000ULL;
	return elapsed >= interval ? 0 : interval - (ULONG)elapsed;
}

static AUTO_INPUT _app_autosettings (ULONG64 total_bytes)
{
	AUTO_INPUT input = {0};
	input.regions = _app_autoregions (&input.inherited_regions);
	input.allow_freezes = _r_config_getboolean (L"IsAllowStandbyListCleanup", FALSE, NULL);
	input.interval_due = _r_config_getboolean (L"AutoreductIntervalEnable", FALSE, NULL);
	input.physical_high = _r_config_getboolean (L"AutoreductEnable", FALSE, NULL);
	input.combine_interval = input.interval_due && input.physical_high &&
		_r_config_getboolean (L"IntervalRequiresRam", FALSE, NULL);
	// A portable profile can move to a machine with less physical RAM.
	input.available_low = _r_config_getboolean (L"AvailableLimitEnable", FALSE, NULL) &&
		!_app_availablelow (total_bytes, _app_availablelimit ());
	input.commit_limit = _r_config_getboolean (L"AutoreductCommittedEnable", FALSE, NULL) ? _app_getcommittedlimitvalue () : 0;
	input.standby_limit = _app_needsstandby () ? _app_getstandbylimitvalue () : 0;
	return input;
}

// Evaluate a synthetic sample at all thresholds without touching live latches.
ULONG _app_autotriggers (ULONG64 total_bytes)
{
	AUTO_INPUT input = _app_autosettings (total_bytes);
	AUTO_STATE state = {0};
	input.cooldown_due = TRUE;
	input.commit = input.standby_all = input.standby_low = 100;
	_app_evaluateauto (&state, &input);
	return state.triggers;
}

ULONG _app_schedule_ex (const APP_MEMORY_SNAPSHOT *snapshot, PULONG triggers, BOOLEAN paused, _In_opt_ LPCWSTR reason)
{
	ULONG64 now;

	*triggers = 0;

	if (paused)
	{
		exclusion_paused = TRUE;
		_r_str_copy (pause_reason, RTL_NUMBER_OF (pause_reason), reason ? reason : L"");
		return 0;
	}

	if (exclusion_paused)
	{
		// Reset interval & cooldown on resume so missed ticks never burst immediately.
		exclusion_paused = FALSE;
		pause_reason[0] = UNICODE_NULL;
		_app_resetautoreductinterval ();
		_app_resetautoreductcooldown ();
	}
	if (!QueryUnbiasedInterruptTime (&now))
		return 0;

	AUTO_INPUT input = _app_autosettings (snapshot->memory.physical_memory.total_bytes);
	input.interval_due = input.interval_due &&
		_app_intervaldue (&interval_clock, now, _app_getintervalvalue () * 60, input.combine_interval);
	input.physical_high = input.physical_high &&
		snapshot->memory.physical_memory.percent >= _app_getlimitvalue ();
	input.available_low = input.available_low &&
		_app_availablelow (snapshot->memory.physical_memory.free_bytes, _app_availablelimit ());
	if (!input.physical_high && !input.available_low)
		ineffective = 0;
	// After six low-yield attempts, retry only on worsening pressure or
	// after an hour of awake time. Independent timer/commit/standby still work.
	if (_app_ramheld () && _app_holdexpired (&hold_clock, now, last_ram_percent, snapshot->memory.physical_memory.percent))
		ineffective = 0;
	input.ram_paused = _app_ramheld ();
	input.cooldown_due = _app_elapsed (&cooldown_clock, now, _app_effectivecooldown (), TRUE);

	input.commit = snapshot->committed;
	input.standby_all = snapshot->standby_all;
	input.standby_low = snapshot->standby_low;
	previous_state = auto_state;
	ULONG mask = _app_evaluateauto (&auto_state, &input);
	*triggers = auto_state.triggers;
	if (*triggers & (TRIGGER_RAM | TRIGGER_AVAILABLE))
		last_ram_percent = snapshot->memory.physical_memory.percent;
	return mask;
}

ULONG _app_schedule (const APP_MEMORY_SNAPSHOT *snapshot, PULONG triggers)
{
	WCHAR reason[128] = {0};
	BOOLEAN paused = _app_exclusionactive (reason, RTL_NUMBER_OF (reason), NULL);

	return _app_schedule_ex (snapshot, triggers, paused, reason);
}

VOID _app_schedulefailed (void)
{
	// A failure to start the worker must not consume threshold crossings.
	auto_state = previous_state;
	_app_resetautoreductinterval ();
	_app_resetautoreductcooldown ();
}
