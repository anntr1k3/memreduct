// Mem Reduct
// Copyright (c) 2011-2027 Henry++

#include "main.h"

#include "scheduler.h"
#include "cleanup_policy.h"
#include "regions.h"

static AUTO_STATE auto_state;
static AUTO_STATE previous_state;
static AUTO_CLOCK interval_clock;
static AUTO_CLOCK cooldown_clock;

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

VOID _app_recordcleanup (CLEANUP_RESULT result)
{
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

ULONG _app_schedule (const APP_MEMORY_SNAPSHOT *snapshot)
{
	AUTO_INPUT input = {0};
	ULONG64 now;

	if (!QueryUnbiasedInterruptTime (&now))
		return 0;

	input.regions = _app_autoregions (&input.inherited_regions);
	input.allow_freezes = _r_config_getboolean (L"IsAllowStandbyListCleanup", FALSE, NULL);
	input.interval_due = _r_config_getboolean (L"AutoreductIntervalEnable", FALSE, NULL) &&
		_app_elapsed (&interval_clock, now, _app_getintervalvalue () * 60, FALSE);
	input.cooldown_due = _app_elapsed (&cooldown_clock, now, _app_getcooldownvalue (), TRUE);
	input.physical_high = _r_config_getboolean (L"AutoreductEnable", FALSE, NULL) &&
		snapshot->memory.physical_memory.percent >= _app_getlimitvalue ();

	if (_r_config_getboolean (L"AutoreductCommittedEnable", FALSE, NULL))
		input.commit_limit = _app_getcommittedlimitvalue ();
	if (_app_needsstandby ())
		input.standby_limit = _app_getstandbylimitvalue ();

	input.commit = snapshot->committed;
	input.standby_all = snapshot->standby_all;
	input.standby_low = snapshot->standby_low;
	previous_state = auto_state;
	return _app_evaluateauto (&auto_state, &input);
}

VOID _app_schedulefailed (void)
{
	// A failure to start the worker must not consume threshold crossings.
	auto_state = previous_state;
	_app_resetautoreductinterval ();
	_app_resetautoreductcooldown ();
}
