/*
 * Shutter release (sdk/docs/release.md): one still, taken as the shutter button takes it. A CPU0
 * task injects the half press, the full press once TAKE waits for it (RdyTrig2Wait), and releases
 * the full and then the half press as soon as the take has started, on every error path too. The
 * keys are only touched while UI_IN is idle and the real button is up. Targets with the release
 * capability. Not run on the camera yet.
 */
#ifndef _FENYKL_RELEASE_H
#define _FENYKL_RELEASE_H

#include <stdbool.h>
#include <fenykl.h>
#include "log.h"

enum fenykl_release_state {
	FENYKL_RELEASE_IDLE,	/* fenykl_release_shoot() would be taken */
	FENYKL_RELEASE_BUSY,	/* a still is being taken, or the keys are being released */
	FENYKL_RELEASE_FAILED,	/* a press could not be released or the keys did not settle: no
				   more stills until fenykl_release_clear() */
};

#define FENYKL_RELEASE_EBUSY (-1)	/* a still is being taken */
#define FENYKL_RELEASE_EFAILED (-2)	/* FENYKL_RELEASE_FAILED */
#define FENYKL_RELEASE_ENOTASK (-3)	/* fenykl_release_start() did not run */

/* Module "release": one line per still or refusal at INFO and WARN, the key steps at DEBUG. */
extern struct fenykl_log_module fenykl_release_log;

/* Starts the release task (CPU0, below the stock UI_IN, HFW and REC tasks); 0 or < 0. */
int fenykl_release_start(void) FENYKL_CPU0_ONLY("fenykl_release_start");
/* Asks for one still; any task. 0 = queued, else FENYKL_RELEASE_E*. The task refuses it (a WARN
   line, no key touched) unless both shutter stages are up, UI_IN is idle and TAKE is Idle. The
   caller decides whether a still may be taken at all (mode, live view, other key users). */
int fenykl_release_shoot(void);
/* What the library does now; any task. */
enum fenykl_release_state fenykl_release_state(void);
/* Clears FENYKL_RELEASE_FAILED; any task. Presses still held stay with the task. */
void fenykl_release_clear(void);
/* Logs the counters. */
void fenykl_release_status(void);

#endif
