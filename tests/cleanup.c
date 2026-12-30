#include "main.h"
#include "cleanup_args.h"
#include "cleanup_policy.h"
#include "cleanup_worker.h"
#include <stdio.h>

#define CHECK(expr) do { if (!(expr)) { fprintf (stderr, "Line %d: %s\n", __LINE__, #expr); return 1; } ++checks; } while (0)

typedef struct _TEST_JOB
{
	HANDLE gate;
	DWORD result;
} TEST_JOB;

static DWORD WINAPI test_job (LPVOID param)
{
	TEST_JOB *job = param;
	if (WaitForSingleObject (job->gate, 5000) == WAIT_OBJECT_0)
		job->result = 42;
	return 0;
}

int main (void)
{
	unsigned checks = 0;
	AUTO_STATE state = {0};
	AUTO_CLOCK clock = {0};
	AUTO_INPUT input = {0};
	CLEANUP_RESULT result = {0};
	CLEAN_OPTIONS options = {0};
	LPWSTR full[] = {L"app", L"-clean:full", L"-silent"};
	LPWSTR combined[] = {L"app", L"--clean=silent:FULL"};
	LPWSTR invalid[] = {L"app", L"-clean:fulll"};
	LPWSTR unknown[] = {L"app", L"-clean", L"-sillent"};
	LPWSTR duplicate[] = {L"app", L"-clean", L"/clean"};
	LPWSTR standard[] = {L"app", L"/clean", L"/silent"};
	TEST_JOB job = {0};
	HANDLE thread = NULL;

	job.gate = CreateEventW (NULL, TRUE, FALSE, NULL);
	CHECK (job.gate);
	CHECK (!_app_startworker (&thread, test_job, &job));
	CHECK (_app_startworker (&thread, test_job, &job) == ERROR_BUSY);
	CHECK (!_app_reapworker (&thread) && thread);
	CHECK (SetEvent (job.gate));
	CHECK (WaitForSingleObject (thread, 5000) == WAIT_OBJECT_0);
	CHECK (_app_reapworker (&thread) && !thread && job.result == 42);
	CHECK (!_app_reapworker (&thread));
	CloseHandle (job.gate);

	CHECK (_app_elapsed (&clock, 100, 3600, TRUE));
	CHECK (!_app_elapsed (&clock, 100, 60, FALSE));
	CHECK (!_app_elapsed (&clock, 100, 60, FALSE));
	CHECK (!_app_elapsed (&clock, 600000099ULL, 60, FALSE));
	CHECK (_app_elapsed (&clock, 600000100ULL, 60, FALSE));
	CHECK (!_app_elapsed (&clock, 50, 60, FALSE) && clock.start == 50);
	CHECK (!_app_elapsed (&clock, 36000000049ULL, 3600, TRUE));
	CHECK (_app_elapsed (&clock, 36000000050ULL, 3600, TRUE));
	CHECK (_app_elapsed (&clock, 864000000050ULL, 86400, FALSE));

	input.regions = REDUCT_WORKINGSET | REDUCT_MODIFIEDLIST;
	input.physical_high = TRUE;
	CHECK (!_app_evaluateauto (&state, &input));
	input.cooldown_due = TRUE;
	CHECK (_app_evaluateauto (&state, &input) == REDUCT_WORKINGSET);
	input.physical_high = FALSE;
	input.commit_limit = 90;
	input.commit = 90;
	CHECK (_app_evaluateauto (&state, &input) == REDUCT_WORKINGSET);
	CHECK (!_app_evaluateauto (&state, &input));
	input.commit = MAXULONG;
	CHECK (!_app_evaluateauto (&state, &input));
	input.commit = 86;
	CHECK (!_app_evaluateauto (&state, &input));
	input.commit = 99;
	CHECK (!_app_evaluateauto (&state, &input));
	input.commit = 85;
	input.cooldown_due = FALSE;
	CHECK (!_app_evaluateauto (&state, &input));
	input.commit = 90;
	CHECK (!_app_evaluateauto (&state, &input));
	input.cooldown_due = TRUE;
	CHECK (_app_evaluateauto (&state, &input) == REDUCT_WORKINGSET);
	input.standby = input.standby_limit = 50;
	CHECK (_app_evaluateauto (&state, &input) == REDUCT_STANDBYPRIORITY0LIST);
	CHECK (!_app_evaluateauto (&state, &input));
	input.full_standby = TRUE;
	input.interval_due = TRUE;
	CHECK (_app_evaluateauto (&state, &input) == (input.regions | REDUCT_STANDBYLIST));
	input.full_standby = FALSE;
	input.standby = 0;
	input.regions = REDUCT_MASK_FREEZES;
	CHECK (!_app_evaluateauto (&state, &input));
	input.regions = REDUCT_WORKINGSET;
	input.cooldown_due = FALSE;
	CHECK (_app_evaluateauto (&state, &input) == REDUCT_WORKINGSET);

	CHECK (_app_resultcode (result) == 2);
	result.attempted = REDUCT_WORKINGSET | REDUCT_SYSTEMFILECACHE;
	CHECK (!_app_resultcode (result));
	result.failed = REDUCT_WORKINGSET;
	CHECK (_app_resultcode (result) == 1);
	result.failed = result.attempted;
	CHECK (_app_resultcode (result) == 2);

	CHECK (!_app_parseclean (3, full, &options) && options.clean && options.full && options.silent);
	options = (CLEAN_OPTIONS){0};
	CHECK (!_app_parseclean (2, combined, &options) && options.full && options.silent);
	options = (CLEAN_OPTIONS){0};
	CHECK (_app_parseclean (2, invalid, &options) == ERROR_INVALID_PARAMETER);
	options = (CLEAN_OPTIONS){0};
	CHECK (_app_parseclean (3, unknown, &options) == ERROR_INVALID_PARAMETER);
	options = (CLEAN_OPTIONS){0};
	CHECK (_app_parseclean (3, duplicate, &options) == ERROR_INVALID_PARAMETER);
	options = (CLEAN_OPTIONS){0};
	CHECK (!_app_parseclean (3, standard, &options) && !options.full && options.silent);
	printf ("%u checks passed\n", checks);
	return 0;
}
