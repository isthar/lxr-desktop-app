/*
 * seq_core.c
 *
 * Timing core of the LICHOMAT sequencer, see seq_core.h for the interface and
 * its rules. Plain C11 without the HAL, interrupts or allocation, so the same
 * file builds in the firmware and in the host tests (tests/).
 *
 * Design: docs/superpowers/specs/2026-10-23-timing-core-design.md (the spec) and
 * docs/superpowers/specs/2026-10-24-timing-core-implementation-notes.md (N1-N21;
 * they win where the two differ).
 *
 * Copyright (C) 2026 Tomasz Krzywicki
 * SPDX-License-Identifier: GPL-3.0-only
 *
 * Licensed under the GNU General Public License version 3, with the additional
 * permission and terms in NOTICE.md. See LICENSE and NOTICE.md in the root of
 * the repository.
 */

#include "Soundengine/Sequencer/seq_core.h"

#include <string.h>

//------------------------------------------------------------------------------
// Constants
//------------------------------------------------------------------------------
#define SEQC_NEVER		UINT64_MAX	/**< nextDue when nothing is scheduled */
#define SEQC_NO_TICK		INT64_MAX	/**< no item pending */

//------------------------------------------------------------------------------
/* Entries of the event queue. 7 tracks cannot fill SEQC_QUEUE_SIZE: at most
 * about 170 events are pending (3 steps of 8 hits and a roll per track). The
 * host test of a full queue (T19) builds a copy of the core with a smaller one. */
#ifndef SEQC_QUEUE_CAPACITY
#define SEQC_QUEUE_CAPACITY	SEQC_QUEUE_SIZE
#endif
/* The most events one step boundary generates (seqc_boundary()), which the
 * queue's staging buffer holds (E1.18). Per track: the roll hits of step n, at
 * most SEQC_MAX_ROLL_HITS (v0.3: 1/32 has 2 in every step, 1/24 2 in the even
 * ones, the others 1); the late part of step n, at most SEQC_MAX_HITS hits; and
 * the early part of step n+1, its hits
 * before (n+1) * 96. The earliest hit is SEQC_MAX_SHIFT_TICKS before that (the
 * swing only delays), and k hits are 96 / k ticks apart, so at most
 * ceil(84 * k / 96) of them are early: 7 for x8, fewer for smaller k. */
#define SEQC_MAX_HITS		8u
#define SEQC_MAX_ROLL_HITS	2u
#define SEQC_EARLY_HITS		((SEQC_MAX_SHIFT_TICKS * SEQC_MAX_HITS + SEQC_TICKS_PER_STEP - 1u) / SEQC_TICKS_PER_STEP)
#define SEQC_STAGE_SIZE		(SEQC_NUM_TRACKS * (SEQC_MAX_ROLL_HITS + SEQC_MAX_HITS + SEQC_EARLY_HITS))
_Static_assert(SEQC_EARLY_HITS == 7u && SEQC_STAGE_SIZE == 119u, "a boundary generates at most 7 x (2 + 8 + 7) events");
_Static_assert(SEQC_STAGE_SIZE <= 255u, "the staging indices are 8 bits");
_Static_assert(SEQC_NUM_TRACKS <= 8u, "seqc_queue_t.chokeTracks has a bit per track");
//------------------------------------------------------------------------------
/* The tempo fit (N21), see the Tempo estimate section. The windows, the outlier
 * band and the restart counts are in seq_core.h. The tunables can be set with
 * -D for host measurements. */
/** ring points: a long window, the next point, and the SEQC_TEMPO_RESTART - 1 more
 * that a restart writes, so that a restart leaves the points of the fit before it
 * intact and a joining clock can undo it (seqc_tempoClock()) */
#define SEQC_TEMPO_RING		(SEQC_TEMPO_LONG_WINDOW + SEQC_TEMPO_RESTART + 1u)
#define SEQC_TEMPO_SPAN_S	16u	/**< the long window holds at most 16 s, so 32-bit stamps suffice in the ring */
#ifndef SEQC_TEMPO_BAND_STEP
#define SEQC_TEMPO_BAND_STEP	1.25	/**< the outlier band is at least this many step amplitudes */
#endif
#ifndef SEQC_TEMPO_SWITCH_STEP
#define SEQC_TEMPO_SWITCH_STEP	1.5	/**< the windows' slopes may differ by this many step bounds */
#endif
#ifndef SEQC_TEMPO_STEP_DECAY
#define SEQC_TEMPO_STEP_DECAY	(1.0 / 64.0)	/**< of the step amplitude, per point */
#endif
#ifndef SEQC_TEMPO_DRIFT_GAIN
#define SEQC_TEMPO_DRIFT_GAIN	0.25	/**< of the mean interval deviation, per point */
#endif
_Static_assert(SEQC_TEMPO_RING <= 255u, "the ring indexes are 8 bits");

//------------------------------------------------------------------------------
// State
//------------------------------------------------------------------------------
/** The items of the timeline. At equal ticks they are handled in this order
 * (seq_core.h, "Processing order"). */
typedef enum
{
	SEQC_ITEM_NONE = 0,
	SEQC_ITEM_TEMPO_STEP,	/**< tempoStep(), internal sync */
	SEQC_ITEM_BOUNDARY,	/**< the next step boundary */
	SEQC_ITEM_TRACK,	/**< v0.2: the boundary of a track on its own grid */
	SEQC_ITEM_NOTE_OFF,	/**< a pending note-off */
	SEQC_ITEM_EVENT,	/**< the next queued event */
	SEQC_ITEM_PULSE,	/**< clockOutPulse(), while running */
	SEQC_ITEM_MIDI_CLOCK,	/**< midiClockOut(), internal sync */
} seqc_item_t;

//------------------------------------------------------------------------------
/** time base, musical clock and transport */
typedef struct
{
	seqc_host_t	host;
	uint32_t	cyclesPerSecond;
	bool		busy;		/**< inside a seqc_ call that can run callbacks */
	bool		haveTime;	/**< seqc_process() or seqc_syncEvent() has set the time */
	seqc_time_t	now;		/**< the core's current time */
	seqc_time_t	nextDue;	/**< N10: nothing is due before this time */

	seqc_sync_t	mode;
	double		masterBpm;
	double		ticksPerCycle;	/**< of the master tempo */
	double		cyclesPerTick;

	/* Internal sync (N1): the timeline is at tick
	 * anchorTick + (t - anchorTime) * ticksPerCycle at time t. It runs all the
	 * time. While the transport runs, the position is on it: a start re-anchors
	 * it at tick 0. */
	seqc_time_t	anchorTime;
	double		anchorTick;

	seqc_state_t	state;
	bool		startPending;	/**< internal start: step 0 at the next seqc_process() or seqc_syncEvent() */
	bool		atStart;	/**< rewound, and nothing has played since */
	double		pos;		/**< the position handled so far, ticks */
	int32_t		absStep;	/**< n of the current step, -1 before the first */
	seqc_stats_t	stats;
	seqc_time_t	itemTime;	/**< v0.5: the due time of the item being handled */
} seqc_core_t;

//------------------------------------------------------------------------------
#define SEQC_ALL_TRACKS	((uint8_t)((1u << SEQC_NUM_TRACKS) - 1u))
#define SEQC_BIT(t)	((uint8_t)(1u << (t)))
/** per-track step counters; v0.2: each track on the master grid or on its own */
typedef struct
{
	int8_t		index[SEQC_NUM_TRACKS];	/**< track step, -1 before the first step */
	int8_t		bar[SEQC_NUM_TRACKS];	/**< v0.2: the index the track would have at x1; the pattern end follows bar[master] */
	uint8_t		master;			/**< master track of the pattern that plays from the last boundary on */
	bool		seeked;			/**< after a song position: the next boundary is absStep itself */
	uint8_t		own;			/**< v0.2: bit t: track t steps on its own grid */
	uint8_t		first;			/**< v0.2: bit t: its occurrence at this master boundary begins a run */
	uint8_t		restartDone;		/**< v0.2: bit t: the predicted restart's first step is generated */
	uint8_t		restartPattern;		/**< v0.2: the pattern of the predicted restart, SEQC_NO_PATTERN at a song end */
	seqc_tick_t	restartAt;		/**< v0.2: the tick of the predicted restart or song end, SEQC_NO_TICK if none */
	int32_t		abs[SEQC_NUM_TRACKS];	/**< v0.2: the track's occurrence count (events' absStep), -1 before the first */
	uint32_t	loop[SEQC_NUM_TRACKS];	/**< v0.2: the track's loops since the start or the last restart */
	seqc_tick_t	next[SEQC_NUM_TRACKS];	/**< v0.2: own grid: the tick of the track's next boundary */
	uint16_t	len[SEQC_NUM_TRACKS];	/**< v0.2: ticks of the track's current step, 96 at x1 */
	uint32_t	serial;			/**< v0.2: changes whenever an index changes */
} seqc_tracks_t;

//------------------------------------------------------------------------------
/** one step occurrence (N3): its probability draw, and the timing and result of
 * its early part */
typedef struct
{
	bool		valid;		/**< the slot holds occurrence (absStep, pattern, step) */
	bool		drawn;		/**< r is drawn */
	bool		timed;		/**< the early part was evaluated: played, hits and offset are set */
	bool		played;		/**< the early part passed stepOn() and the draw */
	uint32_t	absStep;
	uint8_t		pattern;
	uint8_t		step;
	uint8_t		r;		/**< 1..100 */
	uint8_t		hits;		/**< the ratchet hits it read */
	int16_t		offset;		/**< the offset it read (swing + shift, v0.2: + delay + humanize), ticks after its grid tick */
	uint16_t	len;		/**< v0.2: the track step length the early part read */
	int8_t		jitter;		/**< v0.2: the humanize time draw, ticks */
	int8_t		velPct;		/**< v0.2: the humanize volume draw, percent */
	bool		preIn;		/**< v0.2: the PRE state before this occurrence */
	bool		preOut;		/**< v0.2: and after it */
} seqc_draw_t;

//------------------------------------------------------------------------------
/** event generation */
typedef struct
{
	seqc_draw_t	draw[SEQC_NUM_TRACKS][2];	/**< N3: slots for n and n+1, by absStep & 1 */
	uint8_t		swing;				/**< swing ticks read at the last boundary */
	uint8_t		shuffle;			/**< v0.2: shuffle() read at the last master boundary */
	bool		fill;				/**< v0.2: fill mode (seqc_setFill()) */
	double		bpm;				/**< v0.13: the tempo at the boundary that generates, for seqc_msTicks() */
} seqc_gen_t;

//------------------------------------------------------------------------------
/** the event queue: a ring, earliest first (N2). The event at logical index i,
 * 0 being the next to fire, is in events[(head + i) % SEQC_QUEUE_CAPACITY]. */
typedef struct
{
	seqc_event_t	events[SEQC_QUEUE_CAPACITY];
	uint16_t	head;		/**< slot of the next event to fire */
	uint16_t	count;		/**< with the events of recorded chokes, until they are compacted */
	uint8_t		chokeTracks;	/**< bit t: track t has a recorded choke (seqc_queueChoke()) */
	uint32_t	chokeStep[SEQC_NUM_TRACKS];	/**< it removes the track's events below this absolute step */
} seqc_queue_t;

//------------------------------------------------------------------------------
/** the events of one step boundary, before they join the queue (E1.18) */
typedef struct
{
	seqc_event_t	events[SEQC_STAGE_SIZE];	/**< in the order they were generated */
	/** indices into events, in firing order, in order[first .. first + count - 1].
	 * It starts in the middle and grows at either end. */
	uint8_t		order[2 * SEQC_STAGE_SIZE];
	uint8_t		first;
	uint8_t		count;
} seqc_stage_t;

//------------------------------------------------------------------------------
/** per-track firing state: note-off and the same-tick rule (N2) */
typedef struct
{
	uint8_t		off;				/**< v0.13: bit t: a note-off is pending on track t */
	uint8_t		offTrack;			/**< v0.13: the first of them to fall due, the lowest track of equals */
	seqc_tick_t	offAt;				/**< v0.13: and when; SEQC_NO_TICK if none */
	seqc_tick_t	offTick[SEQC_NUM_TRACKS];
	bool		fired[SEQC_NUM_TRACKS];		/**< lastTick and lastStep are valid */
	seqc_tick_t	lastTick[SEQC_NUM_TRACKS];
	uint32_t	lastStep[SEQC_NUM_TRACKS];
} seqc_fire_t;

//------------------------------------------------------------------------------
/** clock outputs and the tempo step (N8) */
typedef struct
{
	seqc_tick_t	nextMidiClock;	/**< internal timeline */
	seqc_tick_t	nextTempoStep;	/**< internal timeline */
	seqc_tick_t	nextPulse;	/**< position */
} seqc_outputs_t;

//------------------------------------------------------------------------------
/** a skip-once marker (D6); each track has one (N18.1) */
typedef struct
{
	bool		valid;
	uint8_t		pattern;
	uint8_t		step;
	uint32_t	absStep;	/**< the occurrence it applies to */
} seqc_skip_t;

//------------------------------------------------------------------------------
/** how an armed transport starts */
typedef enum
{
	SEQC_ARM_STEP_CLOCK = 0,	/**< local start: with the next clock that begins a step */
	SEQC_ARM_NEXT_CLOCK,		/**< MIDI Start or Continue: with the next clock */
} seqc_arm_t;

//------------------------------------------------------------------------------
/** a point of the tempo fit (N21): the last clock of a transfer, the clocks
 * that share a stamp */
typedef struct
{
	uint64_t	stamp;
	uint32_t	clock;		/**< the fit's own clock count */
} seqc_point_t;

//------------------------------------------------------------------------------
/** least-squares sums of points (x, y): x in clocks and y in cycles from the
 * base point. Every value is an integer below 2^53, so the sums are exact. */
typedef struct
{
	double		n, sx, sy, sxx, sxy;
} seqc_sums_t;

//------------------------------------------------------------------------------
/** what the fit did with the point of a transfer */
typedef enum
{
	SEQC_POINT_USED,	/**< in the fit, tested or not */
	SEQC_POINT_LEFT_OUT,	/**< an outlier, counted in intervalsExcluded */
	SEQC_POINT_RESTARTED,	/**< it completed a tempo jump: the fit restarted (N16) */
} seqc_pointFate_t;

/** what seqc_fitDoubleTrigger() did on the jack (E1.19) */
typedef enum
{
	SEQC_SPLIT_NONE,	/**< no double trigger */
	SEQC_SPLIT_MERGED,	/**< the pulse between left out, p's interval merged */
	SEQC_SPLIT_BOUNCE,	/**< p left out */
} seqc_split_t;

//------------------------------------------------------------------------------
/** the tempo fit (N9, N16, N21) */
typedef struct
{
	seqc_sums_t	lng;		/**< long window: the points of the last SEQC_TEMPO_LONG_WINDOW clocks */
	seqc_sums_t	sht;		/**< short window: the points of the last SEQC_TEMPO_WINDOW clocks */
	uint32_t	baseClock;	/**< the base point, x = y = 0: the oldest of the long window */
	uint64_t	baseStamp;
	uint8_t		head;		/**< ring index of the next point */
	uint8_t		tailL;		/**< ring index of the oldest point of the long window */
	uint8_t		tailS;		/**< ring index of the oldest point of the short window */
	bool		havePrev;
	seqc_point_t	prev;		/**< the newest point, in the windows or not */
	seqc_point_t	row[SEQC_TEMPO_RESTART];	/**< N16: the outliers in a row */
	uint8_t		rowCount;
	bool		rowLate;	/**< they lie after the fitted line (else before it) */
	double		rowResidual;	/**< residual of the row's first outlier, cycles */
	double		stepBeforeRow;	/**< the step amplitude before it */
	int64_t		phase;		/**< jack: cycles taken off the stamps, the deviations of the intervals left out */
	double		drift;		/**< mean of interval - slope x clocks over the recent points, cycles */
	double		lastOff;	/**< the newest point's interval - slope x clocks, less the drift */
	bool		haveLastOff;
	double		step;		/**< step amplitude: decaying peak of the steps, cycles */
	double		slope;		/**< the estimate, cycles per clock; 0 while there is none */
	double		split;		/**< jack: the newest interval less splitSlope if it may be part of a double trigger (< 0), else 0 */
	double		splitSlope;	/**< the slope it was tested against */
	bool		steady;		/**< jack: the newest interval was within a quarter band of the slope, not merged */
	uint32_t	extraClocks;	/**< spurious clocks the fit leaves out of its count (E1.19) */
} seqc_fit_t;

//------------------------------------------------------------------------------
/** slave modes: clock count, tempo estimate and the interpolation (N9) */
typedef struct
{
	uint8_t		ppq;		/**< clock in jack: 4 or 24 */
	seqc_arm_t	arm;
	uint32_t	clockCount;	/**< clocks since the last reset of the count */
	bool		haveStamp;
	seqc_time_t	lastStamp;	/**< stamp of the last clock, in any state */
	double		lastClockPos;	/**< position of the last clock while running, ticks */
	seqc_time_t	lastClockTime;	/**< its stamp */
	bool		droppedOut;	/**< no clock for the dropout time (N15): the position holds */
	double		bpm;		/**< the estimate, or the last known tempo */
	double		ticksPerCycle;	/**< of bpm */
	double		cyclesPerTick;
	uint32_t	fitClock;	/**< clocks counted by the tempo fit */
	bool		transferOpen;	/**< a transfer is being collected (N21) */
	seqc_point_t	transfer;	/**< its stamp, and its last clock so far */
	bool		joinable;	/**< a MIDI clock less than SEQC_TEMPO_JOIN_MS after the last transfer joins it */
	bool		joinLeftOut;	/**< that transfer was left out as an outlier */
	bool		joinRestarted;	/**< that transfer restarted the fit */
	bool		joinDropped;	/**< that transfer took a point of the fit out (seqc_fitDropNewest()) */
	uint8_t		dropSlot;	/**< the ring slot of the last point taken out, and what it held */
	uint32_t	dropClock;
	uint32_t	dropStamp;
	seqc_fit_t	fitBefore;	/**< the fit before the last MIDI transfer, for a clock that joins it; the jack: before a merged double trigger */
	bool		mergeTentative;	/**< the jack: the last pulse merged a double trigger, which the next one may undo (seqc_fitUndoMerge()) */
	seqc_point_t	mergePoint;	/**< that pulse, in the position's count */
	bool		mergeCounted;	/**< the merge counted the pulse between in intervalsExcluded */
	seqc_fit_t	fit;		/**< the tempo fit (N9, N16, N21) */
	uint32_t	ringClock[SEQC_TEMPO_RING];	/**< the points of the long window */
	uint32_t	ringStamp[SEQC_TEMPO_RING];	/**< their stamps, low 32 bits */
} seqc_slave_t;
_Static_assert(SEQC_TEMPO_RESTART_4PPQ <= SEQC_TEMPO_RESTART, "row[] holds a row at either threshold (N16)");

//------------------------------------------------------------------------------
/* the state, one part per area */
static seqc_core_t seqc;
static seqc_tracks_t seqc_trk;
static seqc_gen_t seqc_gen;
static seqc_queue_t seqc_queue;
static seqc_stage_t seqc_stage;
static seqc_fire_t seqc_fire;
static seqc_outputs_t seqc_out;
static seqc_skip_t seqc_skip[SEQC_NUM_TRACKS];
static seqc_slave_t seqc_sl;
/** LICHOMAT v0.13: the early parts that a master boundary left for later (seqc_setSpread()) */
static struct
{
	uint32_t	spread;		/**< so many cycles later; 0: at the boundary */
	bool		wait;		/**< they wait: those of the boundary at tick */
	uint8_t		pattern;
	uint8_t		grid;
	seqc_tick_t	tick;
	seqc_tick_t	first;		/**< none of them has a hit before this tick */
	seqc_time_t	at;		/**< until then at most */
	double		bpm;		/**< the tempo at the boundary (seqc_gen.bpm) */
} seqc_ahead;
/** LICHOMAT v0.13: the pattern data in place (seqc_host_t.patternView()) */
static struct
{
	seqc_view_t	v;
	uint8_t		pattern;
	bool		valid;
} seqc_view;

#ifdef SEQC_QUEUE_TEST
uint32_t seqc_queueMoves;
#define SEQC_QUEUE_MOVED(n)	(seqc_queueMoves += (uint32_t)(n))
#else
#define SEQC_QUEUE_MOVED(n)	((void)0)
#endif

//------------------------------------------------------------------------------
// Helpers
//------------------------------------------------------------------------------
/* LICHOMAT v0.13: a tick or a time as a double and back in the instructions of the FPU, which knows
 * 32-bit integers only: the library's 64-bit conversions take 20 to 60 cycles each, several of them for
 * every item of the timeline. The same results: both halves are exact, so there is one rounding, at the sum. */
static inline double seqc_u2d(uint64_t v)
{
	return (double)(uint32_t)(v >> 32) * 4294967296.0 + (double)(uint32_t)v;
}
static inline double seqc_t2d(seqc_tick_t v)
{
	return (double)(int32_t)(v >> 32) * 4294967296.0 + (double)(uint32_t)v;
}
/** x without its fraction; 0 <= x < 2^64 */
static inline uint64_t seqc_d2u(double x)
{
	const uint32_t hi = (uint32_t)(x * (1.0 / 4294967296.0));
	return ((uint64_t)hi << 32) | (uint32_t)(x - (double)hi * 4294967296.0);
}
/** x without its fraction, |x| < 2^63 */
static inline seqc_tick_t seqc_d2t(double x)
{
	return x < 0.0 ? -(seqc_tick_t)seqc_d2u(-x) : (seqc_tick_t)seqc_d2u(x);
}
//------------------------------------------------------------------------------
/** LICHOMAT v0.13: the pattern's data in place, or NULL if the host only has the callbacks */
static inline const seqc_view_t *seqc_viewOf(uint8_t pattern)
{
	if (seqc_view.valid && seqc_view.pattern == pattern)
		return &seqc_view.v;
	if (seqc.host.patternView == NULL)
		return NULL;
	seqc.host.patternView(seqc.host.ctx, pattern, &seqc_view.v);
	seqc_view.pattern = pattern;
	seqc_view.valid = true;
	return &seqc_view.v;
}
/** stepOn(), step() and timing(), in place or through the host */
static inline bool seqc_stepOn(uint8_t pattern, uint8_t track, uint8_t step)
{
	const seqc_view_t *v = seqc_viewOf(pattern);
	return v != NULL ? ((v->on[(step >> 4) & 3u][track] >> (step & 15u)) & 1u) != 0
			: seqc.host.stepOn(seqc.host.ctx, pattern, track, step);
}
static inline const Step *seqc_step(uint8_t pattern, uint8_t track, uint8_t step)
{
	const seqc_view_t *v = seqc_viewOf(pattern);
	return v != NULL ? &v->step[track * SEQC_NUM_STEPS + step] : seqc.host.step(seqc.host.ctx, pattern, track, step);
}
static inline StepTiming seqc_timing(uint8_t pattern, uint8_t track, uint8_t step)
{
	const seqc_view_t *v = seqc_viewOf(pattern);
	return v != NULL ? v->timing[track * SEQC_NUM_STEPS + step] : seqc.host.timing(seqc.host.ctx, pattern, track, step);
}
static inline uint8_t seqc_rawLength(uint8_t pattern, uint8_t track)
{
	const seqc_view_t *v = seqc_viewOf(pattern);
	return v != NULL ? v->length[track] : seqc.host.trackLength(seqc.host.ctx, pattern, track);
}
//------------------------------------------------------------------------------
/** ticks per cycle at bpm */
static double seqc_ticksPerCycle(double bpm)
{
	return bpm * SEQC_TICKS_PER_BEAT / 60.0 / (double)seqc.cyclesPerSecond;
}
//------------------------------------------------------------------------------
/** the absolute step of the next boundary */
static uint32_t seqc_nextBoundaryStep(void)
{
	return (uint32_t)(seqc_trk.seeked ? seqc.absStep : seqc.absStep + 1);
}
//------------------------------------------------------------------------------
/** a raw track length as the sequencer plays it: 0 is 16, above 64 is 64 */
static uint8_t seqc_effectiveLength(uint8_t raw)
{
	if (raw == 0)
		return SEQC_DEFAULT_LENGTH;
	return raw > SEQC_NUM_STEPS ? SEQC_NUM_STEPS : raw;
}
//------------------------------------------------------------------------------
/** the effective length of a track */
static uint8_t seqc_trackLength(uint8_t pattern, uint8_t track)
{
	return seqc_effectiveLength(seqc_rawLength(pattern, track));
}
//------------------------------------------------------------------------------
/** the master track of a pattern, as fw 1.7 seq_getLongestTrack(): the largest
 * raw length, the lowest track on a tie */
static uint8_t seqc_longestTrack(uint8_t pattern)
{
	uint8_t master = 0;
	uint8_t longest = seqc_rawLength(pattern, 0);
	for (uint8_t t = 1; t < SEQC_NUM_TRACKS; t++)
	{
		const uint8_t len = seqc_rawLength(pattern, t);
		if (len > longest)
		{
			longest = len;
			master = t;
		}
	}
	return master;
}
//------------------------------------------------------------------------------
/** the track index after index on a track of length len (fw 1.7 seq_nextStep()).
 * The master track wraps when this is 0. */
static int8_t seqc_nextIndex(int8_t index, uint8_t len)
{
	const int next = index + 1;
	return (next >= len || (next & 0x3f) == 0) ? 0 : (int8_t)next;
}
//------------------------------------------------------------------------------
/** swing ticks of a shuffle value: round(shuffle * 64 / 127) */
static uint8_t seqc_swingTicks(uint8_t shuffle)
{
	if (shuffle > SEQC_MAX_SHUFFLE)
		shuffle = SEQC_MAX_SHUFFLE;
	return (uint8_t)((shuffle * SEQC_MAX_SWING_TICKS + SEQC_MAX_SHUFFLE / 2) / SEQC_MAX_SHUFFLE);
}
//------------------------------------------------------------------------------
/** hits of StepTiming.flam: 0..5 give 1, 2, 3, 4, 6, 8; any other value 1 */
static uint8_t seqc_hitCount(uint8_t flam)
{
	static const uint8_t hits[6] = { 1, 2, 3, 4, 6, SEQC_MAX_HITS };
	return flam < 6 ? hits[flam] : 1;
}
//------------------------------------------------------------------------------
/** ticks of StepTiming.shift in a track step of len ticks: units of len / 8 (12 at x1);
 * 0..14 are -7..+7 units, 15 counts as 0 */
static int seqc_shiftFor(uint8_t shift, uint16_t len)
{
	if (shift > 14)
		return 0;
	return ((int)shift - (int)SEQC_SHIFT_CENTER) * (int)(len / 8u);
}
//------------------------------------------------------------------------------
/** swing ticks in a track step of len ticks: round(shuffle * 64 * len / (127 * 96));
 * at 96 it is seqc_swingTicks() */
static uint16_t seqc_swingFor(uint8_t shuffle, uint16_t len)
{
	if (len == SEQC_TICKS_PER_STEP)
		return seqc_swingTicks(shuffle);
	if (shuffle > SEQC_MAX_SHUFFLE)
		shuffle = SEQC_MAX_SHUFFLE;
	const uint32_t den = SEQC_MAX_SHUFFLE * SEQC_TICKS_PER_STEP;
	return (uint16_t)(((uint32_t)shuffle * SEQC_MAX_SWING_TICKS * len + den / 2u) / den);
}
//------------------------------------------------------------------------------
/** v0.2: ticks of a track step at each tempo index (TrackGroove.tempo + 5): 96 * den / num */
static const uint16_t seqc_tempoSteps[GROOVE_TEMPO_COUNT] = { 384, 288, 192, 144, 128, 96, 72, 64, 48, 32, 24 };
_Static_assert(SEQC_TICKS_PER_STEP == 96u, "seqc_tempoSteps is for 96 ticks a step");

/** the track's settings in the pattern, checked; the defaults without a groove() callback */
static TrackGroove seqc_groove(uint8_t pattern, uint8_t track)
{
	const TrackGroove none = { 0, 0, 0, 0 };
	const seqc_view_t *v = seqc_viewOf(pattern);
	if (v != NULL)
		return trackGroove_checked(v->groove[track]);
	if (seqc.host.groove == NULL)
		return none;
	return trackGroove_checked(seqc.host.groove(seqc.host.ctx, pattern, track));
}

/** ticks of a track step with these settings */
static uint16_t seqc_stepTicks(const TrackGroove *g)
{
	return seqc_tempoSteps[g->tempo + GROOVE_TEMPO_X1];
}
//------------------------------------------------------------------------------
/** floor() for ticks; seq_core does not use <math.h> (spec 4.1) */
static seqc_tick_t seqc_floor(double x)
{
	seqc_tick_t i = seqc_d2t(x);
	if (seqc_t2d(i) > x)
		i--;
	return i;
}
//------------------------------------------------------------------------------
/** the first multiple of m above x */
static seqc_tick_t seqc_nextMultiple(double x, seqc_tick_t m)
{
	const seqc_tick_t i = seqc_floor(x);
	seqc_tick_t q = i / m;
	if (i % m != 0 && i < 0)
		q--;
	return (q + 1) * m;
}
//------------------------------------------------------------------------------
/** ticks of one clock: a MIDI clock or a jack pulse */
static double seqc_ticksPerClock(void)
{
	if (seqc.mode == SEQC_SYNC_ANALOG && seqc_sl.ppq != 24)
		return SEQC_TICKS_PER_STEP;
	return SEQC_TICKS_PER_MIDI_CLOCK;
}
//------------------------------------------------------------------------------
/** clocks of one step: 6, or 1 for the jack at 4 PPQ */
static uint32_t seqc_clocksPerStep(void)
{
	if (seqc.mode == SEQC_SYNC_ANALOG && seqc_sl.ppq != 24)
		return 1;
	return SEQC_MIDI_CLOCKS_PER_STEP;
}
//------------------------------------------------------------------------------
/** the position before step 0: 0 in internal sync, minus one clock in the slave
 * modes, so that the next clock brings it to 0 */
static double seqc_startPosition(void)
{
	return seqc.mode == SEQC_SYNC_INTERNAL ? 0.0 : -seqc_ticksPerClock();
}
//------------------------------------------------------------------------------
/** the dropout time (N15): SEQC_DROPOUT_MS, or two expected clock intervals if
 * that is longer. Without an estimate the interval is the one at
 * SEQC_SLAVE_BPM_MIN, so that a slow clock can still build its first estimate. */
static seqc_time_t seqc_dropoutCycles(void)
{
	const double cyclesPerTick = seqc_sl.fit.slope > 0.0 ? seqc_sl.cyclesPerTick
			: 1.0 / seqc_ticksPerCycle(SEQC_SLAVE_BPM_MIN);
	const double twoClocks = 2.0 * seqc_ticksPerClock() * cyclesPerTick;
	const double minimum = (double)seqc.cyclesPerSecond * SEQC_DROPOUT_MS / 1000.0;
	return (seqc_time_t)(twoClocks > minimum ? twoClocks : minimum);
}

//------------------------------------------------------------------------------
// Position
//------------------------------------------------------------------------------
/** the internal timeline at time t (N1) */
static double seqc_internalTick(seqc_time_t t)
{
	return seqc.anchorTick + seqc_u2d(t - seqc.anchorTime) * seqc.ticksPerCycle;
}
//------------------------------------------------------------------------------
/** the time at which the internal timeline reaches tick (rounded down, so that
 * a process call at that time handles it or finds it just short) */
static seqc_time_t seqc_internalTime(seqc_tick_t tick)
{
	const double cycles = (seqc_t2d(tick) - seqc.anchorTick) * seqc.cyclesPerTick;
	if (cycles <= 0.0)
		return seqc.now;
	return seqc.anchorTime + seqc_d2u(cycles);
}
//------------------------------------------------------------------------------
/** slave modes, while running: the position at time t (N9). It is interpolated
 * from the last clock at the estimated tempo, clamped to the next clock and never
 * goes back. After a dropout it holds. */
static double seqc_slaveTarget(seqc_time_t t)
{
	if (seqc_sl.droppedOut)
		return seqc.pos;
	const double limit = seqc_sl.lastClockPos + seqc_ticksPerClock();
	double p = seqc_sl.lastClockPos;
	if (t > seqc_sl.lastClockTime)
		p += seqc_u2d(t - seqc_sl.lastClockTime) * seqc_sl.ticksPerCycle;
	if (p > limit)
		p = limit;
	return p > seqc.pos ? p : seqc.pos;
}
//------------------------------------------------------------------------------
/** the position at time t, at or after the core's current time */
static double seqc_positionAt(seqc_time_t t)
{
	if (seqc.state != SEQC_RUNNING || seqc.startPending)
		return seqc.pos;
	const double p = seqc.mode == SEQC_SYNC_INTERNAL ? seqc_internalTick(t) : seqc_slaveTarget(t);
	return p > seqc.pos ? p : seqc.pos;
}

//------------------------------------------------------------------------------
// Event queue
//------------------------------------------------------------------------------
/*
 * The queue (N2, amended for tasks E1.16 and E1.18) is a ring, earliest first,
 * and the events of a step boundary join it together:
 * - generation stages them (seqc_queueStage()), keeping an index of the staged
 *   events in firing order;
 * - at the end of the boundary, seqc_queueMerge() merges them into the ring in
 *   one pass from the nearer end, so a boundary writes O(new + pending)
 *   elements;
 * - a choke only records the step below which its track's events are removed;
 *   those events are dropped when they reach the head, and the ring is
 *   compacted once, from the nearer end, before the next events are staged and
 *   at the end of the call (seqc_leave()).
 * Every element is moved with a struct copy (newlib-nano's memmove copies
 * bytes).
 */
/** true if event a fires before event b (N2) */
static bool seqc_firesBefore(const seqc_event_t *a, const seqc_event_t *b)
{
	if (a->tick != b->tick)
		return a->tick < b->tick;
	if (a->absStep != b->absStep)
		return a->absStep > b->absStep;
	if ((a->flags & SEQC_EVF_ROLL) != (b->flags & SEQC_EVF_ROLL))
		return (a->flags & SEQC_EVF_ROLL) == 0;
	return a->track < b->track;
}
//------------------------------------------------------------------------------
/** the slot of logical index i, i <= SEQC_QUEUE_CAPACITY - 1 */
static uint16_t seqc_queueSlot(uint16_t i)
{
	const uint32_t s = (uint32_t)seqc_queue.head + i;
	return (uint16_t)(s >= SEQC_QUEUE_CAPACITY ? s - SEQC_QUEUE_CAPACITY : s);
}
//------------------------------------------------------------------------------
/** the event at logical index i */
static seqc_event_t *seqc_queueAt(uint16_t i)
{
	return &seqc_queue.events[seqc_queueSlot(i)];
}
//------------------------------------------------------------------------------
/** the slots after and before slot s */
static uint16_t seqc_slotAfter(uint16_t s)
{
	return s + 1u < SEQC_QUEUE_CAPACITY ? (uint16_t)(s + 1u) : 0u;
}
static uint16_t seqc_slotBefore(uint16_t s)
{
	return s > 0 ? (uint16_t)(s - 1u) : (uint16_t)(SEQC_QUEUE_CAPACITY - 1u);
}
//------------------------------------------------------------------------------
/** the number of pending events that fire before ev: ev goes after them, and
 * before the pending events with the same key */
static uint16_t seqc_queueFiresBefore(const seqc_event_t *ev)
{
	uint16_t lo = 0;
	uint16_t hi = seqc_queue.count;
	if (hi > 0 && seqc_firesBefore(seqc_queueAt((uint16_t)(hi - 1u)), ev))
		return hi;				/* the common case: after every pending one */
	while (lo < hi)
	{
		const uint16_t mid = (uint16_t)((lo + hi) / 2u);
		if (seqc_firesBefore(seqc_queueAt(mid), ev))
			lo = (uint16_t)(mid + 1u);
		else
			hi = mid;
	}
	return lo;
}
//------------------------------------------------------------------------------
/** Merge the staged events into the ring, in one pass from one end (N2):
 * - a merge from the tail moves every pending event from the first staged one's
 *   place to the tail (those that do not fire before it) towards the tail; in
 *   the common case that is none, and the merge is an append;
 * - a merge from the head moves every pending event before the last staged one's
 *   place (those that fire before it) towards the head;
 * - it takes whichever of the two groups is smaller.
 * Each element is written once. Of events with the same key, the staged ones
 * fire first, so the order is that of one insert per event in the order they
 * were staged (N2). */
static void seqc_queueMerge(void)
{
	const uint16_t k = seqc_stage.count;
	if (k == 0)
		return;
	seqc_stage.count = 0;
	const uint16_t m = seqc_queue.count;
	const seqc_event_t *const staged = seqc_stage.events;
	const uint8_t *const order = &seqc_stage.order[seqc_stage.first];
	/* pending events [0, before) fire before the first staged one, and events
	 * [after, m) not before the last one */
	const uint16_t before = seqc_queueFiresBefore(&staged[order[0]]);
	const uint16_t after = seqc_queueFiresBefore(&staged[order[k - 1u]]);

	if (m - before <= after)
	{
		/* from the tail: the latest of the two goes to the last free slot */
		uint16_t dst = seqc_queueSlot((uint16_t)(m + k - 1u));
		uint16_t src = seqc_queueSlot(m > 0 ? (uint16_t)(m - 1u) : 0u);
		uint16_t pending = (uint16_t)(m - before);
		uint16_t j = (uint16_t)(k - 1u);
		for (;;)
		{
			const seqc_event_t *ev = &staged[order[j]];
			if (pending > 0 && !seqc_firesBefore(&seqc_queue.events[src], ev))
			{
				seqc_queue.events[dst] = seqc_queue.events[src];
				src = seqc_slotBefore(src);
				pending--;
			}
			else
			{
				seqc_queue.events[dst] = *ev;
				if (j == 0)
					break;
				j--;
			}
			SEQC_QUEUE_MOVED(1u);
			dst = seqc_slotBefore(dst);
		}
		SEQC_QUEUE_MOVED(1u);
	}
	else
	{
		/* from the head: the ring starts k slots earlier, which are free */
		uint16_t src = seqc_queue.head;
		uint16_t dst = seqc_queueSlot((uint16_t)(SEQC_QUEUE_CAPACITY - k));
		seqc_queue.head = dst;
		uint16_t pending = after;
		uint16_t j = 0;
		for (;;)
		{
			const seqc_event_t *ev = &staged[order[j]];
			if (pending > 0 && seqc_firesBefore(&seqc_queue.events[src], ev))
			{
				seqc_queue.events[dst] = seqc_queue.events[src];
				src = seqc_slotAfter(src);
				pending--;
			}
			else
			{
				seqc_queue.events[dst] = *ev;
				if (++j == k)
					break;
			}
			SEQC_QUEUE_MOVED(1u);
			dst = seqc_slotAfter(dst);
		}
		SEQC_QUEUE_MOVED(1u);
	}
	seqc_queue.count = (uint16_t)(m + k);
}
//------------------------------------------------------------------------------
/** true if a choke that is not compacted yet removes ev (seqc_queueChoke()) */
static bool seqc_isChoked(const seqc_event_t *ev, const void *arg)
{
	(void)arg;
	return (seqc_queue.chokeTracks & (1u << ev->track)) != 0 && ev->absStep < seqc_queue.chokeStep[ev->track];
}
//------------------------------------------------------------------------------
/** Remove the events for which drop() is true, keeping the order of the rest,
 * from the end nearer to them: the kept events after the first removed one move
 * towards the head, or those before the last removed one towards the tail,
 * whichever are fewer. Nothing is written if nothing is removed. Returns how many
 * were removed. */
static uint16_t seqc_queueRemoveIf(bool (*drop)(const seqc_event_t *ev, const void *arg), const void *arg)
{
	const uint16_t m = seqc_queue.count;
	uint16_t first = 0;
	while (first < m && !drop(seqc_queueAt(first), arg))
		first++;
	if (first == m)
		return 0;
	uint16_t last = (uint16_t)(m - 1u);
	while (!drop(seqc_queueAt(last), arg))
		last--;
	uint16_t kept;
	if (m - 1u - first <= last)
	{
		kept = first;
		for (uint16_t i = (uint16_t)(first + 1u); i < m; i++)
		{
			const seqc_event_t *ev = seqc_queueAt(i);
			if (drop(ev, arg))
				continue;
			*seqc_queueAt(kept++) = *ev;
			SEQC_QUEUE_MOVED(1u);
		}
	}
	else
	{
		/* the kept events of [0, last) move to the end of [0, last], and the
		 * ring then starts at the first of them */
		uint16_t dst = last;
		for (uint16_t i = last; i-- > 0;)
		{
			const seqc_event_t *ev = seqc_queueAt(i);
			if (drop(ev, arg))
				continue;
			*seqc_queueAt(dst--) = *ev;
			SEQC_QUEUE_MOVED(1u);
		}
		kept = (uint16_t)(m - 1u - dst);
		seqc_queue.head = seqc_queueSlot((uint16_t)(dst + 1u));
	}
	seqc_queue.count = kept;
	return (uint16_t)(m - kept);
}
//------------------------------------------------------------------------------
/** compact the chokes recorded since the last compaction (seqc_queueChoke()) */
static void seqc_queueCompact(void)
{
	if (seqc_queue.chokeTracks == 0)
		return;
	seqc.stats.chokeDrops += seqc_queueRemoveIf(seqc_isChoked, NULL);
	seqc_queue.chokeTracks = 0;
}
//------------------------------------------------------------------------------
/** Stage ev, generated at a step boundary; seqc_queueMerge() queues it. A queue
 * that would be full with the staged events rejects it: the same events as one
 * insert per event would reject, the boundary's last ones in the order they
 * were generated. */
static void seqc_queueStage(const seqc_event_t *ev)
{
	seqc_queueCompact();			/* the choked events do not count */
	if (seqc_queue.count + seqc_stage.count >= SEQC_QUEUE_CAPACITY)
	{
		seqc.stats.queueOverflow++;
		return;
	}
	if (seqc_stage.count == SEQC_STAGE_SIZE)
		seqc_queueMerge();		/* more than a boundary generates (the test hook) */
	if (seqc_stage.count == 0)
		seqc_stage.first = SEQC_STAGE_SIZE;
	const uint8_t i = seqc_stage.count++;
	seqc_stage.events[i] = *ev;
	SEQC_QUEUE_MOVED(1u);
	/* its place in firing order: after the staged events that fire before it,
	 * before those with the same key. The indices on the shorter side of it
	 * move, as in the ring: a boundary generates the late hits of step n before
	 * the early hits of step n+1, which fire first. */
	uint8_t *const order = &seqc_stage.order[seqc_stage.first];
	uint8_t lo = 0;
	uint8_t hi = i;
	if (hi > 0 && seqc_firesBefore(&seqc_stage.events[order[hi - 1u]], ev))
		lo = hi;
	while (lo < hi)
	{
		const uint8_t mid = (uint8_t)((lo + hi) / 2u);
		if (seqc_firesBefore(&seqc_stage.events[order[mid]], ev))
			lo = (uint8_t)(mid + 1u);
		else
			hi = mid;
	}
	if (lo < i - lo)
	{
		/* first > 0: it started at SEQC_STAGE_SIZE, and at most that many are staged */
		for (uint8_t j = 0; j < lo; j++)
			order[j - 1] = order[j];
		order[lo - 1] = i;
		seqc_stage.first--;
	}
	else
	{
		for (uint8_t j = i; j > lo; j--)
			order[j] = order[j - 1u];
		order[lo] = i;
	}
	const uint16_t depth = (uint16_t)(seqc_queue.count + seqc_stage.count);
	if (depth > seqc.stats.queueMax)
		seqc.stats.queueMax = depth;
}
//------------------------------------------------------------------------------
/** the next event to fire, or NULL if the queue is empty; events a choke
 * removed are dropped here */
static const seqc_event_t *seqc_queueFront(void)
{
	while (seqc_queue.count > 0)
	{
		const seqc_event_t *ev = &seqc_queue.events[seqc_queue.head];
		if (!seqc_isChoked(ev, NULL))
			return ev;
		seqc_queue.head = seqc_queueSlot(1u);
		seqc_queue.count--;
		seqc.stats.chokeDrops++;
	}
	return NULL;
}
//------------------------------------------------------------------------------
/** take the next event; the queue is not empty */
static seqc_event_t seqc_queuePop(void)
{
	const seqc_event_t ev = seqc_queue.events[seqc_queue.head];
	seqc_queue.head = seqc_queueSlot(1u);
	seqc_queue.count--;
	return ev;
}
//------------------------------------------------------------------------------
/** choke of a fired event (track, absStep): the queued events of track with an
 * absolute step below absStep are removed. They are dropped when they reach the
 * head or at the next compaction (seqc_queueCompact()), and counted then. */
static void seqc_queueChoke(uint8_t track, uint32_t absStep)
{
	const uint8_t bit = (uint8_t)(1u << track);
	if ((seqc_queue.chokeTracks & bit) == 0 || absStep > seqc_queue.chokeStep[track])
		seqc_queue.chokeStep[track] = absStep;
	seqc_queue.chokeTracks |= bit;
}
//------------------------------------------------------------------------------
/** true if ev is a step hit of the occurrence (track, absStep, pattern, step) of
 * the event arg */
static bool seqc_isStepHit(const seqc_event_t *ev, const void *arg)
{
	const seqc_event_t *o = arg;
	return ev->track == o->track && ev->absStep == o->absStep && ev->pattern == o->pattern
			&& ev->step == o->step && (ev->flags & SEQC_EVF_ROLL) == 0;
}
//------------------------------------------------------------------------------
/** remove the queued step hits of one occurrence (skip-once). It can be called
 * from a callback, while chokes are recorded or events are staged. */
static void seqc_queueRemoveStep(uint8_t track, uint32_t absStep, uint8_t pattern, uint8_t step)
{
	seqc_event_t o;
	memset(&o, 0, sizeof o);
	o.track = track;
	o.absStep = absStep;
	o.pattern = pattern;
	o.step = step;
	seqc_queueCompact();
	seqc_queueMerge();
	seqc_queueRemoveIf(seqc_isStepHit, &o);
}
#ifdef SEQC_QUEUE_TEST
//------------------------------------------------------------------------------
void seqc_testQueueInsert(const seqc_event_t *ev)
{
	seqc_testQueueInsertBatch(ev, 1);
}
//------------------------------------------------------------------------------
void seqc_testQueueInsertBatch(const seqc_event_t *evs, uint16_t count)
{
	for (uint16_t i = 0; i < count; i++)
		seqc_queueStage(&evs[i]);
	seqc_queueMerge();
}
//------------------------------------------------------------------------------
bool seqc_testQueuePop(seqc_event_t *out)
{
	if (seqc_queue.count == 0)
		return false;
	*out = seqc_queuePop();
	return true;
}
//------------------------------------------------------------------------------
uint32_t seqc_testQueueChoke(uint8_t track, uint32_t absStep)
{
	const uint32_t drops = seqc.stats.chokeDrops;
	seqc_queueChoke(track, absStep);
	seqc_queueCompact();
	return seqc.stats.chokeDrops - drops;
}
//------------------------------------------------------------------------------
uint16_t seqc_testQueueHead(void)
{
	return seqc_queue.head;
}
#endif

//------------------------------------------------------------------------------
// Firing
//------------------------------------------------------------------------------
/** LICHOMAT v0.13: the pending note-off that falls due first is kept (seqc_nextItem() asks for it before
 * every item), and looked for again when one is over */
static void seqc_noteOffOver(uint8_t track)
{
	seqc_fire.off &= (uint8_t)~SEQC_BIT(track);
	seqc_fire.offAt = SEQC_NO_TICK;
	for (uint8_t t = 0, w = seqc_fire.off; w != 0; t++, w >>= 1)
	{
		if ((w & 1u) && seqc_fire.offTick[t] < seqc_fire.offAt)
		{
			seqc_fire.offAt = seqc_fire.offTick[t];
			seqc_fire.offTrack = t;
		}
	}
}
/** a note-off on track at tick, in place of the one that is pending there */
static void seqc_noteOffAt(uint8_t track, seqc_tick_t tick)
{
	if (seqc_fire.off & SEQC_BIT(track))
		seqc_noteOffOver(track);
	seqc_fire.off |= SEQC_BIT(track);
	seqc_fire.offTick[track] = tick;
	if (tick < seqc_fire.offAt || (tick == seqc_fire.offAt && track < seqc_fire.offTrack))
	{
		seqc_fire.offAt = tick;
		seqc_fire.offTrack = track;
	}
}
//------------------------------------------------------------------------------
/** send every pending note-off now (stop, rewind, seek, slave dropout) */
static void seqc_flushNoteOffs(void)
{
	for (uint8_t t = 0; t < SEQC_NUM_TRACKS; t++)
	{
		if (seqc_fire.off & SEQC_BIT(t))
		{
			seqc_noteOffOver(t);
			seqc.host.noteOff(seqc.host.ctx, t);
		}
	}
}
//------------------------------------------------------------------------------
/** a pending note-off is due */
static void seqc_noteOffDue(uint8_t track)
{
	seqc.pos = seqc_t2d(seqc_fire.offTick[track]);
	seqc_noteOffOver(track);
	seqc.host.noteOff(seqc.host.ctx, track);
}
//------------------------------------------------------------------------------
/** LICHOMAT v0.13: the kick out by hand (seqc_kickHold()): a window of master 16ths. A drop at fire
 * time and not a mute, so that scatter, which looks at the mutes, goes on as if the kick played */
enum { SEQC_KICK_IN, SEQC_KICK_HELD, SEQC_KICK_BACK };
static struct
{
	uint8_t state;			/**< SEQC_KICK_*; BACK: let go, until is the next line */
	uint8_t unit;			/**< BACK: the lines are every so many steps of a bar, 16 or 4 */
	uint32_t from, until;		/**< no kick from the first to before the second */
} seqc_kick;

static bool seqc_kickIsOut(const seqc_event_t *ev)
{
	if (ev->track != 0 || seqc_kick.until == seqc_kick.from || (ev->flags & SEQC_EVF_ROLL) != 0)
		return false;		/* a roll held by hand plays, as on a muted track */
	/* the 16th the hit belongs to, not the one it falls into: an early kick of the one is back too.
	 * On a grid of its own by its place, a quarter of a 16th early at most */
	const uint32_t n = (seqc_trk.own & SEQC_BIT(0)) ? (uint32_t)((ev->tick + 23) / (seqc_tick_t)SEQC_TICKS_PER_STEP)
			: (uint32_t)seqc.absStep + (ev->absStep - (uint32_t)seqc_trk.abs[0]);
	return (int32_t)(n - seqc_kick.from) >= 0 && (int32_t)(n - seqc_kick.until) < 0;
}
/** the line after step n, of the master track's bar: its end or, let go in its first 16th, its next
 * quarter; the pattern's own start if that comes first. A silence that would begin on it lasts at
 * least that step */
static uint32_t seqc_kickLine(uint32_t n, uint8_t pattern)
{
	const uint8_t m = seqc_trk.master, len = seqc_trackLength(pattern, m);
	const uint8_t bar = (uint8_t)seqc_trk.bar[m];	/* before the first step 255: the next one is it */
	uint32_t left = seqc_kick.unit - bar % seqc_kick.unit;
	if (bar + 1u >= len)
		left = 1;
	else if ((uint32_t)(len - bar) < left)
		left = (uint32_t)(len - bar);
	return (n + left == seqc_kick.from) ? n + left + 1u : n + left;
}
/** at the master boundary of step n: the window's end anew, since the pattern may have changed */
static void seqc_kickBoundary(uint32_t n, uint8_t pattern)
{
	if (seqc_kick.state == SEQC_KICK_HELD)
		seqc_kick.until = n + 2u;	/* past the next step's early hits */
	else if (seqc_kick.state == SEQC_KICK_BACK)
	{
		const bool line = seqc_trk.bar[seqc_trk.master] % seqc_kick.unit == 0 && n != seqc_kick.from;
		seqc_kick.until = line ? n : seqc_kickLine(n, pattern);
		if (line)
			seqc_kick.state = SEQC_KICK_IN;	/* the window stays for a late hit of the step before */
	}
}
/** the run ends: nothing is left of a kick that waits for its line, one still held stays out. moved:
 * the place is another too, and a held one is out from the first step there */
static void seqc_kickCut(bool moved)
{
	if (seqc_kick.state != SEQC_KICK_HELD)
		memset(&seqc_kick, 0, sizeof seqc_kick);
	else if (moved)
		seqc_kick.from = seqc_kick.until = UINT32_MAX;	/* -1; the first boundary opens the window */
}
//------------------------------------------------------------------------------
/** the next queued event is due: mutes, the same-tick rule, choke, note-off,
 * trigger (spec 6.4, N2) */
static void seqc_fireNext(void)
{
	const seqc_event_t ev = seqc_queuePop();
	const uint8_t t = ev.track;

	seqc.pos = seqc_t2d(ev.tick);
	if (((ev.flags & SEQC_EVF_ROLL) == 0 && seqc.host.muted(seqc.host.ctx, t)) || seqc_kickIsOut(&ev))
	{
		seqc.stats.muteDrops++;
		return;
	}
	if (seqc_fire.fired[t] && seqc_fire.lastTick[t] == ev.tick && ev.absStep <= seqc_fire.lastStep[t])
	{
		seqc.stats.chokeDrops++;
		return;
	}
	seqc_queueChoke(t, ev.absStep);
	if (seqc_fire.off & SEQC_BIT(t))
		seqc.host.noteOff(seqc.host.ctx, t);
	seqc_fire.fired[t] = true;
	seqc_fire.lastTick[t] = ev.tick;
	seqc_fire.lastStep[t] = ev.absStep;
	seqc_noteOffAt(t, ev.tick + SEQC_NOTE_OFF_TICKS);
	seqc.host.trigger(seqc.host.ctx, &ev);
}

//------------------------------------------------------------------------------
// Generation
//------------------------------------------------------------------------------
/** v0.2: where a step occurrence lies, and what its trig conditions see */
typedef struct
{
	seqc_tick_t	base;		/**< its grid tick: the boundary of its track step */
	seqc_tick_t	minTick;	/**< no hit before this tick: the boundary that generates it */
	uint16_t	len;		/**< ticks of its track step, 96 at x1 */
	uint16_t	swing;		/**< the swing at that length, for an odd occurrence */
	uint32_t	loop;		/**< the track's loop count at the occurrence (V5) */
	bool		first;		/**< the first occurrence of a run (V5) */
} seqc_place_t;

/** a place at base with a step of len ticks, generated at minTick */
static seqc_place_t seqc_place(seqc_tick_t base, seqc_tick_t minTick, uint16_t len, uint32_t loop, bool first)
{
	const seqc_place_t pl = { .base = base, .minTick = minTick, .len = len,
		.swing = len == SEQC_TICKS_PER_STEP ? seqc_gen.swing : seqc_swingFor(seqc_gen.shuffle, len),
		.loop = loop, .first = first };
	return pl;
}
//------------------------------------------------------------------------------
/** the slot of occurrence (track, absStep) at (pattern, step), N3. A slot that holds
 * another occurrence, or the same one at another (pattern, step), is cleared for it, so a
 * different step gets a new draw. v0.2: a new slot takes the PRE state left by the
 * occurrence before it on the track, or false for the first of a run */
static seqc_draw_t *seqc_slot(uint8_t track, uint32_t absStep, uint8_t pattern, uint8_t step, bool first)
{
	seqc_draw_t *d = &seqc_gen.draw[track][absStep & 1u];
	if (!d->valid || d->absStep != absStep || d->pattern != pattern || d->step != step)
	{
		const seqc_draw_t *prev = &seqc_gen.draw[track][(absStep + 1u) & 1u];
		const bool pre = !first && prev->valid && prev->absStep + 1u == absStep && prev->preOut;
		memset(d, 0, sizeof *d);
		d->valid = true;
		d->absStep = absStep;
		d->pattern = pattern;
		d->step = step;
		d->preIn = pre;
		d->preOut = pre;
	}
	return d;
}
//------------------------------------------------------------------------------
/** the tempo now, for seqc_gen.bpm */
static double seqc_tempoNow(void)
{
	return seqc.mode == SEQC_SYNC_INTERNAL ? seqc.masterBpm : seqc_sl.bpm;
}
//------------------------------------------------------------------------------
/** v0.2: ms at the current tempo in whole ticks, rounded half away from zero; v0.13: the tempo at the
 * boundary, which is the current one but for parts it left for later */
static int seqc_msTicks(int ms)
{
	if (ms == 0)
		return 0;
	const double t = (double)ms * seqc_gen.bpm * ((double)SEQC_TICKS_PER_BEAT / 60000.0);
	return t >= 0.0 ? (int)(t + 0.5) : -(int)(0.5 - t);
}
//------------------------------------------------------------------------------
/** the draws of the occurrence in slot d, made once (N3): r for the probability; then,
 * v0.2, the humanize time (ticks, uniform in +-T) if humTime > 0 and the humanize volume
 * (percent, uniform in +-humVol) if humVol > 0 */
static void seqc_draw(seqc_draw_t *d, const TrackGroove *g)
{
	if (d->drawn)
		return;
	d->r = (uint8_t)(1u + seqc.host.random(seqc.host.ctx) % 100u);
	if (g->humTime > 0)
	{
		const int span = seqc_msTicks(g->humTime);
		const uint32_t v = seqc.host.random(seqc.host.ctx);
		d->jitter = (int8_t)(span > 0 ? (int)(v % (uint32_t)(2 * span + 1)) - span : 0);
	}
	if (g->humVol > 0)
		d->velPct = (int8_t)((int)(seqc.host.random(seqc.host.ctx) % (2u * g->humVol + 1u)) - (int)g->humVol);
	d->drawn = true;
}
//------------------------------------------------------------------------------
/** whether an occurrence with Step.prob plays: 0..100 the probability (r <= prob), 101..115
 * the trig conditions (SeqStepTypes.h) on the track's loop count, 116..255 like 100. A
 * probability below 100 and the conditions but PRE and !PRE set the PRE state */
static bool seqc_plays(seqc_draw_t *d, uint8_t prob, const seqc_place_t *pl)
{
	static const uint8_t ab[9][2] = { {1,2}, {2,2}, {1,3}, {2,3}, {3,3}, {1,4}, {2,4}, {3,4}, {4,4} };
	bool plays;
	bool counts = true;
	if (prob <= 100u)
	{
		plays = d->r <= prob;
		counts = prob < 100u;
	}
	else if (prob > STEP_COND_NOT_PRE)
	{
		plays = true;
		counts = false;
	}
	else if (prob < STEP_COND_FILL)
	{
		const uint8_t *c = ab[prob - STEP_COND_1_2];
		plays = pl->loop % c[1] == (uint32_t)(c[0] - 1u);
	}
	else switch (prob)
	{
	case STEP_COND_FILL:		plays = seqc_gen.fill; break;
	case STEP_COND_NOT_FILL:	plays = !seqc_gen.fill; break;
	case STEP_COND_FIRST:		plays = pl->loop == 0u; break;
	case STEP_COND_NOT_FIRST:	plays = pl->loop != 0u; break;
	case STEP_COND_PRE:		plays = d->preIn; counts = false; break;
	default:			plays = !d->preIn; counts = false; break;	/* !PRE */
	}
	d->preOut = counts ? plays : d->preIn;
	return plays;
}
//------------------------------------------------------------------------------
/** an occurrence without a trig: the PRE state passes on */
static void seqc_noTrig(seqc_draw_t *d)
{
	d->preOut = d->preIn;
}
//------------------------------------------------------------------------------
/** v0.6 (spec v0.6 4.2, M4): the groove templates 1..7 (swg lay lyb rlx 2bt psh drg), the
 * offset in ticks at 100 % of each 16th of the bar from the downbeat; id 0 is off */
static const int8_t seqc_templates[TEMPLATE_BUILTIN - 1][TEMPLATE_STEPS] = {	//LICHOMAT v0.7: ids 8..11 are the host's (V7-1)
	{ 0, 16, 0, 16, 0, 16, 0, 16, 0, 16, 0, 16, 0, 16, 0, 16 },	/* swg: even 16ths late */
	{ 0, 18, 0,  5, 0, 18, 0,  5, 0, 18, 0,  5, 0, 18, 0,  5 },	/* lay: the reference's track 5, by beat */
	{ 0, 15, 0, 11, 0, 24, 0,  5, 0, 17, 0,  1, 0, 16, 0,  3 },	/* lyb: track 5, the whole bar */
	{ 0, 15, 1,  3, 0, 16, 2, 22, 0, 14, 2, 16, 0,  9, 2, 18 },	/* rlx: track 7, the whole bar */
	{ 0,  7, 3,  8, 0,  1, 2,  1, 0,  7, 3,  8, 0,  1, 2,  1 },	/* 2bt: track 6, beats 1 and 3 swung */
	{ 0,  0, -4, 0, 0,  0, -4, 0, 0,  0, -4, 0, 0,  0, -4, 0 },	/* psh: the offbeat 8ths early */
	{ 0,  0, 6,  0, 0,  0, 6,  0, 0,  0, 6,  0, 0,  0, 6,  0 },	/* drg: the offbeat 8ths late */
};
//------------------------------------------------------------------------------
/** v0.7 (plan v0.7 V7-2): the velocity templates 1..4 (of8 ful dep qtr), the offset in dB at
 * 100 % of each 16th of the bar from the downbeat, measured on the reference album's hats; id 0
 * is off */
static const int8_t seqc_velTemplates[VEL_TEMPLATE_BUILTIN - 1][TEMPLATE_STEPS] = {
	{ -10, -15, 0, -14, -10, -14,  0, -13, -10, -16, 0, -14, -10, -15,  0, -13 },	/* of8: the median of 8 tracks */
	{  -7, -15, 0,  -5,  -7,  -9, -1, -10,  -7, -14, 0,  -7,  -6, -10, -1, -10 },	/* ful: dense 16ths */
	{ -14, -12, 0, -19, -14, -11,  0, -19, -15, -12, 0, -16, -13, -12,  0, -21 },	/* dep: deep ghosts */
	{  -5, -15, 0, -20,  -6, -17,  0, -16,  -5, -17, 0, -15,  -6, -17, -1, -16 },	/* qtr: quarters just after the offbeat */
};
/** v0.7 (V7-4): 10^(-k/20) in Q15 for k = 0..84 dB */
static const uint16_t seqc_gainDb[85] = {
	32768, 29205, 26029, 23198, 20675, 18427, 16423, 14637, 13045, 11627, 10362, 9235, 8231, 7336, 6538,
	5827, 5193, 4629, 4125, 3677, 3277, 2920, 2603, 2320, 2068, 1843, 1642, 1464, 1305, 1163, 1036, 924,
	823, 734, 654, 583, 519, 463, 413, 368, 328, 292, 260, 232, 207, 184, 164, 146, 130, 116, 104, 92,
	82, 73, 65, 58, 52, 46, 41, 37, 33, 29, 26, 23, 21, 18, 16, 15, 13, 12, 10, 9, 8, 7, 7, 6, 5, 5, 4,
	4, 3, 3, 3, 2, 2,
};
_Static_assert((int)(sizeof seqc_gainDb / sizeof seqc_gainDb[0]) == -VEL_TEMPLATE_DB_MIN * (100 + TEMPLATE_AMOUNT_MAX) / 100 + 1,
		"seqc_gainDb reaches the deepest dB at the deepest depth (42 dB at 200 %: 84 dB)");	//LICHOMAT v0.7
/** v0.7: 10^(-j/2000) in Q15 for j = 0..99 hundredths of a dB */
static const uint16_t seqc_gainCentiDb[100] = {
	32768, 32730, 32693, 32655, 32617, 32580, 32542, 32505, 32468, 32430, 32393, 32356, 32318, 32281,
	32244, 32207, 32170, 32133, 32096, 32059, 32022, 31985, 31948, 31912, 31875, 31838, 31802, 31765,
	31729, 31692, 31656, 31619, 31583, 31546, 31510, 31474, 31438, 31401, 31365, 31329, 31293, 31257,
	31221, 31185, 31149, 31114, 31078, 31042, 31006, 30971, 30935, 30899, 30864, 30828, 30793, 30757,
	30722, 30687, 30651, 30616, 30581, 30546, 30511, 30475, 30440, 30405, 30370, 30335, 30301, 30266,
	30231, 30196, 30161, 30127, 30092, 30057, 30023, 29988, 29954, 29919, 29885, 29850, 29816, 29782,
	29747, 29713, 29679, 29645, 29611, 29577, 29543, 29509, 29475, 29441, 29407, 29373, 29339, 29306,
	29272, 29238,
};
_Static_assert(sizeof seqc_gainCentiDb / sizeof seqc_gainCentiDb[0] == 100u, "seqc_gainCentiDb holds the hundredths of a dB");	//LICHOMAT v0.7
//------------------------------------------------------------------------------
/** v0.6: a / b rounded half away from zero (b > 0), as seqc_msTicks() rounds */
static int seqc_rhaDiv(int a, int b)
{
	return a >= 0 ? (2 * a + b) / (2 * b) : -((-2 * a + b) / (2 * b));
}
//------------------------------------------------------------------------------
/** v0.6 (spec v0.6 4.1): F, the step's fine part in ticks of its track step of len ticks */
static int seqc_fineTicks(uint8_t pattern, uint8_t track, uint8_t step, uint16_t len)
{
	const seqc_view_t *v = seqc_viewOf(pattern);
	if (v == NULL && seqc.host.fine == NULL)
		return 0;
	const int f = v != NULL ? stepFine_get(&v->fine[track * STEP_FINE_BYTES], step)
			: seqc.host.fine(seqc.host.ctx, pattern, track, step);
	if (f == 0 || f < STEP_FINE_MIN || f > STEP_FINE_MAX)
		return 0;
	return seqc_rhaDiv(f * (int)len, (int)SEQC_TICKS_PER_STEP);
}
//------------------------------------------------------------------------------
/** v0.6 (spec v0.6 M6): the template position q = (loop * length + s) mod 16 of the occurrence
 * at pl of track step s; v0.7: the timing and the velocity template share it (plan v0.7 V7-5) */
static uint32_t seqc_templatePos(uint8_t pattern, uint8_t track, uint8_t step, const seqc_place_t *pl)
{
	return (pl->loop * seqc_trackLength(pattern, track) + step) % TEMPLATE_STEPS;
}
//------------------------------------------------------------------------------
/** the track's timing template through tmpl(), checked; off without the callback */
static TrackTemplate seqc_tmplOf(uint8_t pattern, uint8_t track)
{
	const seqc_view_t *v = seqc_viewOf(pattern);
	if (v != NULL)
		return trackTemplate_checked(v->tmpl[track]);
	if (seqc.host.tmpl == NULL)
		return (TrackTemplate){ 0, 0 };
	return trackTemplate_checked(seqc.host.tmpl(seqc.host.ctx, pattern, track));
}
//------------------------------------------------------------------------------
/** v0.7 (V7-3, V7-6): timing template id 1..11 at position q in ticks at 100 %: the table, or
 * the own template's timing part (0 without userTemplates or out of range) */
static int seqc_templateValue(uint8_t id, uint32_t q)
{
	if (id < TEMPLATE_BUILTIN)
		return seqc_templates[id - 1u][q];
	if (seqc.host.userTemplates == NULL)
		return 0;
	return userTemplate_timing(seqc.host.userTemplates[id - TEMPLATE_BUILTIN].timing[q]);
}
//------------------------------------------------------------------------------
/** v0.6 (spec v0.6 4.1, M5): G, template tp at position q in a track step of len ticks, scaled
 * by its amount; 0 for off. v0.7: the caller has checked tp (trackTemplate_checked(): id 0..11) */
static int seqc_templateG(TrackTemplate tp, uint32_t q, uint16_t len)
{
	if (tp.id == 0)
		return 0;
	return seqc_rhaDiv(seqc_templateValue(tp.id, q) * ((int)tp.amount + 100) * (int)len, 100 * (int)SEQC_TICKS_PER_STEP);
}
//------------------------------------------------------------------------------
/** v0.6: G at the occurrence at pl of track step s, for seqc_recordPlace() */
static int seqc_templateTicks(uint8_t pattern, uint8_t track, uint8_t step, const seqc_place_t *pl)
{
	const TrackTemplate tp = seqc_tmplOf(pattern, track);
	if (tp.id == 0)
		return 0;
	return seqc_templateG(tp, seqc_templatePos(pattern, track, step, pl), pl->len);
}
//------------------------------------------------------------------------------
/** v0.6 (spec v0.6 4.1, M7): the step's own position P = clamp(C + F + G) to the shift's
 * reach, 7/8 of a track step of len ticks; with F = G = 0 it is C, v0.5's shift */
static int seqc_stepPos(int c, int f, int g, uint16_t len)
{
	if (f == 0 && g == 0)
		return c;
	const int reach = (int)(len - len / 8u);
	const int p = c + f + g;
	return p < -reach ? -reach : (p > reach ? reach : p);
}
//------------------------------------------------------------------------------
/** the first hit's offset from the grid tick: swing on an odd occurrence, the step's own
 * position pos (v0.6: shift, fine part and template, seqc_stepPos()), and v0.2's delay +
 * humanize time, at most one track step later; the sum at least 7/8 of a track step
 * earlier (-84 at x1), so the lookahead holds at every tempo */
static int seqc_offset(const seqc_draw_t *d, const TrackGroove *g, int pos, uint32_t absStep,
		const seqc_place_t *pl)
{
	int groove = seqc_msTicks(g->delay) + d->jitter;
	if (groove > (int)pl->len)
		groove = (int)pl->len;
	const int offset = ((absStep & 1u) ? (int)pl->swing : 0) + pos + groove;
	const int earliest = -(int)(pl->len - pl->len / 8u);
	return offset < earliest ? earliest : offset;
}
//------------------------------------------------------------------------------
/** the velocity of the occurrence's hits: v0.2's humanize volume, rounded, at most 127 */
static uint8_t seqc_humanVel(uint8_t vel, const seqc_draw_t *d)
{
	if (d->velPct == 0)
		return vel;
	const int v = ((int)vel * (100 + d->velPct) + 50) / 100;
	return (uint8_t)(v > 127 ? 127 : v);
}
//------------------------------------------------------------------------------
_Static_assert(100 + TEMPLATE_AMOUNT_MAX == 200, "seqc_velScale() clamps the depth at 200 %, the amount's maximum + 100");	//LICHOMAT v0.7
uint8_t seqc_velScale(uint8_t vel, int db, uint8_t pct)
{
	if (vel == 0 || db >= 0 || pct == 0)
		return vel;
	if (db < VEL_TEMPLATE_DB_MIN)
		db = VEL_TEMPLATE_DB_MIN;
	if (pct > 200u)
		pct = 200u;
	const uint32_t a = (uint32_t)(-db) * (uint32_t)pct;	/* hundredths of a dB, 0..8400 */
	const uint32_t g = ((uint32_t)seqc_gainDb[a / 100u] * (uint32_t)seqc_gainCentiDb[a % 100u] + (1u << 14)) >> 15;
	const uint32_t v = ((uint32_t)vel * g + (1u << 14)) >> 15;
	return (uint8_t)(v < 1u ? 1u : (v > 127u ? 127u : v));
}
//------------------------------------------------------------------------------
int8_t seqc_velDb(uint8_t vel, uint8_t loudest)
{
	if (loudest == 0 || vel >= loudest)
		return 0;
	if (vel == 0)
		return VEL_TEMPLATE_DB_MIN;
	/* k whole dB below: the count of k with vel / loudest <= 10^(-(k + 0.5) / 20) */
	int k = 0;
	while (k < -VEL_TEMPLATE_DB_MIN && ((uint64_t)vel << 30)
			<= (uint64_t)loudest * (uint64_t)seqc_gainDb[k] * (uint64_t)seqc_gainCentiDb[50])
		k++;
	return (int8_t)-k;
}
//------------------------------------------------------------------------------
/** v0.7 (V7-2): the track's velocity template through vtmpl(), checked; off without it */
static TrackTemplate seqc_vtmplOf(uint8_t pattern, uint8_t track)
{
	const seqc_view_t *v = seqc_viewOf(pattern);
	if (v != NULL)
		return velTemplate_checked(v->vtmpl[track]);
	if (seqc.host.vtmpl == NULL)
		return (TrackTemplate){ 0, 0 };
	return velTemplate_checked(seqc.host.vtmpl(seqc.host.ctx, pattern, track));
}
//------------------------------------------------------------------------------
/** v0.7 (V7-4): vel through velocity template vt at position q; vel itself when vt is off or its
 * depth is 0. The caller has checked vt (velTemplate_checked(): id 0..8, amount -100..+100) */
static uint8_t seqc_templateVel(uint8_t vel, TrackTemplate vt, uint32_t q)
{
	if (vt.id == 0 || vt.amount == TEMPLATE_AMOUNT_MIN)
		return vel;
	int db = 0;
	if (vt.id < VEL_TEMPLATE_BUILTIN)
		db = seqc_velTemplates[vt.id - 1u][q];
	else if (seqc.host.userTemplates != NULL)
		db = userTemplate_vel(seqc.host.userTemplates[vt.id - VEL_TEMPLATE_BUILTIN].vel[q]);
	return seqc_velScale(vel, db, (uint8_t)(vt.amount + 100));
}
//------------------------------------------------------------------------------
int seqc_templateTicksAt(TrackTemplate tp, uint8_t q)
{
	return seqc_templateG(trackTemplate_checked(tp), (uint32_t)(q % TEMPLATE_STEPS), SEQC_TICKS_PER_STEP);
}
//------------------------------------------------------------------------------
uint8_t seqc_templateVelAt(uint8_t vel, TrackTemplate vt, uint8_t q)
{
	return seqc_templateVel(vel, velTemplate_checked(vt), (uint32_t)(q % TEMPLATE_STEPS));
}

//------------------------------------------------------------------------------
// LICHOMAT v0.11: scatter as four parts, one knob each, and the landing (seq_core.h)
//------------------------------------------------------------------------------
/** pc per cent of a velocity, at least 1: a hit that plays is never a note off */
static uint8_t seqc_percent(uint8_t vel, uint8_t pc)
{
	const uint32_t v = ((uint32_t)vel * pc + 50u) / 100u;
	return (uint8_t)((v == 0 && vel != 0) ? 1u : (v > 127u) ? 127u : v);
}
//------------------------------------------------------------------------------
/** how one occurrence of a track plays: the step it takes its sound from and the loudness in per
 * cent of that step's; v0.12: the velocity of scatter's own hit there, 0 none, which plays if the
 * step does not or is softer, and of the hits after the first, 0 as the first; its least number of hits */
typedef struct
{
	uint8_t src, main, add, rat;
	uint8_t hits : 4;
	uint8_t added : 4;	/**< not programmed: it plays whatever the source step's probability */
} seqc_score_t;

enum { SEQC_LAND_OFF, SEQC_LAND_HELD, SEQC_LAND_SET };

static struct
{
	uint8_t amount[SEQC_SCAT_KNOBS];
	uint8_t phase;				/**< (master step + phase) % 16 is the place in the bar */
	uint8_t place[2], bar[2];		/**< of the 16th that plays and of the next: in the bar, and the bar of the phrase */
	uint8_t land;				/**< SEQC_LAND_* */
	uint8_t tight;				/**< the loops tighten up to the landing */
	uint8_t hole;				/**< the 16ths left out before it */
	uint8_t landings;			/**< counts the landings reached */
	uint32_t from, at;			/**< the tightening's first step, the landing's */
	seqc_score_t score[SEQC_NUM_TRACKS];	/**< of the occurrence whose early part played */
} seqc_scat;

/* the voices by their usual job */
#define SCAT_KICK 0u
#define SCAT_SNARE 3u
#define SCAT_HAT 5u
#define SCAT_OPEN 6u
//------------------------------------------------------------------------------
/** the track's programmed steps, bit s step s, the length's only */
static uint64_t seqc_bits(uint8_t pattern, uint8_t t)
{
	const uint32_t len = seqc_trackLength(pattern, t);
	uint64_t w = 0;
	if (seqc.host.trackSteps != NULL)
		w = seqc.host.trackSteps(seqc.host.ctx, pattern, t);
	else
		for (uint32_t s = 0; s < len; s++)
			if (seqc.host.stepOn(seqc.host.ctx, pattern, t, (uint8_t)s))
				w |= (uint64_t)1 << s;
	return (len >= 64u) ? w : (w & (((uint64_t)1 << len) - 1u));
}
static bool seqc_isOn(uint8_t pattern, uint8_t t, uint32_t step)
{
	return ((seqc_bits(pattern, t) >> (step % seqc_trackLength(pattern, t))) & 1u) != 0;
}
/** the track's last programmed step before step, or itself after a whole round; SEQC_NO_STEP if
 * it has none */
static uint8_t seqc_lastHit(uint8_t pattern, uint8_t t, uint32_t step)
{
	const uint64_t w = seqc_bits(pattern, t), below = w & (((uint64_t)1 << (step & 63u)) - 1u);
	return (w == 0) ? SEQC_NO_STEP : (uint8_t)(63 - __builtin_clzll((below != 0) ? below : w));
}
/** the first of the three tracks with a hit in the pattern that is not taken; SEQC_NUM_TRACKS: none */
static uint8_t seqc_role(uint8_t pattern, uint8_t a, uint8_t b, uint8_t c, uint8_t taken)
{
	const uint8_t order[3] = { a, b, c };
	for (uint8_t i = 0; i < 3u; i++)
		if (order[i] != taken && seqc_bits(pattern, order[i]) != 0)
			return order[i];
	return SEQC_NUM_TRACKS;
}
/** the start of the track's window of n steps to loop: on a hit, with two hits if there is one */
static uint8_t seqc_window(uint8_t pattern, uint8_t t, uint8_t n)
{
	const uint32_t len = seqc_trackLength(pattern, t);
	uint8_t best = 0;
	uint32_t most = 0;
	for (uint32_t s = 0; s < len && s < 16u; s++)
	{
		if (!seqc_isOn(pattern, t, s))
			continue;
		uint32_t hits = 1;
		for (uint32_t i = 1; i < n; i++)
			hits += seqc_isOn(pattern, t, s + i) ? 1u : 0u;
		if (hits > 2u)
			hits = 1;	/* straight 16ths would loop into themselves */
		if (hits > most)
		{
			most = hits;
			best = (uint8_t)s;
		}
	}
	return best;
}
//------------------------------------------------------------------------------
/** the landing: from the button's next beat the kick is out; bar 2 two voices loop three steps,
 * bar 3 three voices two steps, rising; from bar 4 they share out the 16ths without the hats. The
 * last 16ths before the landing are empty but for one snare. True if it decides the occurrence */
static bool seqc_landScore(uint8_t t, uint32_t now, uint8_t pattern, uint8_t step, seqc_score_t *sc)
{
	if (seqc_scat.land == SEQC_LAND_OFF)
		return false;
	if (seqc_scat.land == SEQC_LAND_SET)
	{
		const int32_t left = (int32_t)(seqc_scat.at - now);
		if (left <= 0)
			return true;		/* landed: the pattern as it is */
		if (left <= (int32_t)seqc_scat.hole)
		{
			sc->main = 0;
			if (left == 1 && seqc_scat.hole >= 4u && t == seqc_role(pattern, 3, 2, 4, SEQC_NUM_TRACKS))
			{
				sc->src = seqc_lastHit(pattern, t, step);
				sc->main = 100;
				sc->added = 1;
			}
			return true;
		}
	}
	const int32_t k = (int32_t)(now - seqc_scat.from);
	if (!seqc_scat.tight || k < 0)
		return false;
	const uint32_t bar = (uint32_t)k / 16u, i = (uint32_t)k % 16u;
	if (t == SCAT_KICK)
		sc->main = 0;
	else if (bar == 0)
		return false;		/* the knobs go on */
	else if (bar == 1u && (t == 1u || t == 2u))
		sc->src = (uint8_t)((seqc_window(pattern, t, 3) + (uint32_t)k % 3u) % seqc_trackLength(pattern, t));
	else if (bar == 2u && t <= 3u)
	{
		sc->src = (uint8_t)((seqc_window(pattern, t, 2) + (uint32_t)k % 2u) % seqc_trackLength(pattern, t));
		sc->main = (uint8_t)(50u + 10u * i / 3u);
	}
	else if (bar >= 3u)
	{
		/* one hit each 16th, handed round: the snare carries, voice 3 answers off the beat, voice 2
		 * between; an empty voice's turn goes to the next. With none of them the others play on */
		static const uint8_t order[3] = { 3, 2, 1 };
		uint8_t before = 0, some = 0;
		for (uint8_t o = 0; o < 3u; o++)
			if (seqc_bits(pattern, order[o]) != 0)
			{
				some++;
				before += (order[o] > t) ? 1u : 0u;
			}
		if (some == 0)
			return false;
		const uint8_t src = seqc_lastHit(pattern, t, step);
		const bool mine = (before == 0) || (before == 1u && (i & 1u)) || (before == 2u && (i & 3u) == 2u);
		sc->main = 0;
		if (t <= 3u && mine && src != SEQC_NO_STEP)
		{
			sc->src = src;
			sc->main = (i % 4u == 0) ? 100 : (i & 1u) ? 60 : 75;
			sc->added = 1;
		}
	}
	return true;
}
//------------------------------------------------------------------------------
// LICHOMAT v0.12: the four parts. A part gives its hits to the tracks that can take them now
//------------------------------------------------------------------------------
/** what the parts make of a track in one 16th: per cent left of the hit that is written there; the
 * velocity of scatter's own hit, 0 none, and of the hits after its first; how many hits */
typedef struct { uint8_t keep, add, rat, hits; } seqc_part_t;

/** the bar as the parts see it: only tracks that sound now: with hits, on the master grid, not muted,
 * their fader up */
typedef struct
{
	uint32_t w[SEQC_NUM_TRACKS];	/**< bit SCAT_AT(p): a hit is written at place p of the bar, from 4 before it on */
	uint8_t at[SEQC_NUM_TRACKS], len[SEQC_NUM_TRACKS];	/**< the track's step in this 16th; its length */
	uint8_t loud[SEQC_NUM_TRACKS];	/**< its normal velocity, seqc_loud(); 0 not asked yet */
	uint8_t pattern, p, use;	/**< p: this 16th's place; bit t of use: the track sounds */
} seqc_look_t;

#define SCAT_AT(p) ((uint32_t)1u << (4 + (p)))
#define SCAT_WHISPER 48u	/* a track written 8 dB under the full velocity: nobody hears it join in */
#define SCAT_HOLD 3 		/* an open hat rings for a beat if the pattern does not close it */
/* who takes a job, the best first; never the kick */
static const uint8_t seqc_hats[6] = { SCAT_HAT, 4, 2, SCAT_SNARE, SCAT_OPEN, 1 };
static const uint8_t seqc_snares[6] = { SCAT_SNARE, 2, 4, SCAT_HAT, 1, SCAT_OPEN };
static const uint8_t seqc_percs[6] = { 2, 4, SCAT_HAT, 1, SCAT_SNARE, SCAT_OPEN };
//------------------------------------------------------------------------------
static void seqc_look(seqc_look_t *l, uint8_t pattern, bool early)
{
	memset(l, 0, sizeof *l);
	l->pattern = pattern;
	l->p = seqc_scat.place[early];
	for (uint8_t t = 0; t < SEQC_NUM_TRACKS; t++)
	{
		const uint64_t bits = seqc_bits(pattern, t);
		if (bits == 0 || (seqc_trk.own & SEQC_BIT(t)) || seqc.host.muted(seqc.host.ctx, t)
				|| (seqc.host.silent != NULL && seqc.host.silent(seqc.host.ctx, t)))
			continue;
		const uint32_t len = seqc_trackLength(pattern, t);
		const uint32_t at = (uint32_t)(early ? seqc_nextIndex(seqc_trk.index[t], (uint8_t)len) : seqc_trk.index[t]) % len;
		const uint32_t from = (at + 20u * len - l->p - 4u) % len;	/* its step 4 before the bar */
		uint64_t w = bits >> from;
		if (from != 0)
			w |= bits << (len - from);
		for (uint32_t n = len; n < 20u; n *= 2u)
			w |= w << n;
		l->w[t] = (uint32_t)w & 0xFFFFFu;
		l->at[t] = (uint8_t)at;
		l->len[t] = (uint8_t)len;
		l->use |= SEQC_BIT(t);
	}
}
//------------------------------------------------------------------------------
/** true if track t has a hit at place p that plays more often than not */
static bool seqc_there(const seqc_look_t *l, uint8_t t, int p)
{
	if (!(l->w[t] & SCAT_AT(p)))
		return false;
	const uint8_t step = (uint8_t)((uint32_t)(l->at[t] + 20 * l->len[t] + p - l->p) % l->len[t]);
	const uint8_t prob = seqc_step(l->pattern, t, step)->prob & STEP_PROB_MASK;
	return (prob <= 100u) ? prob >= 50u
			: (prob > STEP_COND_NOT_PRE || prob == STEP_COND_NOT_FILL || prob == STEP_COND_NOT_FIRST);
}
//------------------------------------------------------------------------------
/** the track's normal velocity: the loudest of its last four hits before this beat */
static uint8_t seqc_loud(seqc_look_t *l, uint8_t t)
{
	if (l->loud[t] == 0)
	{
		const uint32_t s = (l->at[t] + 4u * l->len[t] - (l->p & 3u)) % l->len[t];
		uint64_t left = seqc_bits(l->pattern, t), below = left & (((uint64_t)2 << s) - 1u);
		uint8_t most = 1;
		for (uint8_t i = 0; i < 4u && left != 0; i++)
		{
			if (below == 0)
				below = left;
			const uint32_t h = 63u - (uint32_t)__builtin_clzll(below);
			const uint8_t v = seqc_step(l->pattern, t, (uint8_t)h)->volume & 0x7fu;
			if (v > most)
				most = v;
			below &= ~((uint64_t)1 << h);
			left &= ~((uint64_t)1 << h);
		}
		l->loud[t] = most;
	}
	return l->loud[t];
}
//------------------------------------------------------------------------------
/** true if the voice is free for track t at place p: the hats share one, and a closed hat cuts the
 * open one: it may only come where the pattern has closed it, or a beat later */
static bool seqc_voiceFree(const seqc_look_t *l, uint8_t t, int p)
{
	if (t == SCAT_OPEN)
		return !(l->w[SCAT_HAT] & SCAT_AT(p));
	if (t == SCAT_HAT)
		for (int i = p; i >= p - SCAT_HOLD; i--)
		{
			if (l->w[SCAT_OPEN] & SCAT_AT(i))
				return false;
			if (seqc_there(l, SCAT_HAT, i))
				break;
		}
	return true;
}
//------------------------------------------------------------------------------
/** the first of the tracks in order that can take a hit at place p: with nothing there yet, or
 * (twice) for a second hit after its own; not one of not. A whisper only if there is no other */
static uint8_t seqc_pick(seqc_look_t *l, const uint8_t order[6], int p, uint8_t not, bool twice)
{
	for (uint8_t whisper = 0; whisper < 2u; whisper++)
		for (uint8_t i = 0; i < 6u; i++)
		{
			const uint8_t t = order[i];
			if ((l->use & ~not & SEQC_BIT(t)) && (seqc_loud(l, t) >= SCAT_WHISPER) == (whisper == 0)
					&& seqc_voiceFree(l, t, p) && (twice || !seqc_there(l, t, p)))
				return t;
		}
	return SEQC_NUM_TRACKS;
}
//------------------------------------------------------------------------------
/** the first of the tracks in order that sounds, for the whole bar */
static uint8_t seqc_player(seqc_look_t *l, const uint8_t order[6], uint8_t not)
{
	for (uint8_t whisper = 0; whisper < 2u; whisper++)
		for (uint8_t i = 0; i < 6u; i++)
			if ((l->use & ~not & SEQC_BIT(order[i])) && (seqc_loud(l, order[i]) >= SCAT_WHISPER) == (whisper == 0))
				return order[i];
	return SEQC_NUM_TRACKS;
}
//------------------------------------------------------------------------------
/** a part's level at knob position k: 0 below start, there at low per cent, at the end at high */
static int seqc_level(int k, int start, int low, int high)
{
	return (k < start) ? 0 : (start >= 127) ? low : low + (high - low) * (k - start) / (127 - start);
}
/** track t gets a hit at pc per cent of its normal velocity, hits of them */
static void seqc_give(seqc_look_t *l, seqc_part_t *part, uint8_t t, int pc, uint8_t hits)
{
	if (t >= SEQC_NUM_TRACKS || pc <= 0)
		return;
	const uint8_t v = seqc_percent(seqc_loud(l, t), (uint8_t)pc);
	if (hits > 1u)
	{
		part[t].hits = hits;
		if (v > part[t].rat)
			part[t].rat = v;
	}
	if (v > part[t].add)
		part[t].add = v;
}
//------------------------------------------------------------------------------
/** true if one of the tracks, bit t track t, can be heard as a new hit at place p */
static bool seqc_room(seqc_look_t *l, uint8_t tracks, int p)
{
	const uint8_t t = seqc_pick(l, seqc_hats, p, (uint8_t)~tracks, false);
	return t < SEQC_NUM_TRACKS && seqc_loud(l, t) >= SCAT_WHISPER;
}
//------------------------------------------------------------------------------
/** true if track t's hit at place p is one of its loud ones */
static bool seqc_accent(seqc_look_t *l, uint8_t t, int p)
{
	const uint8_t step = (uint8_t)((uint32_t)(l->at[t] + 20 * l->len[t] + p - l->p) % l->len[t]);
	return seqc_there(l, t, p)
			&& 3u * (seqc_step(l->pattern, t, step)->volume & 0x7fu) >= 2u * seqc_loud(l, t);
}
#define SCAT_PICKUPS 4
/** the pickups: a drum's soft stroke one 16th before its own accent, where the track is free; the
 * snare's first, then the percussion's, each from the bar's end; not under the kick, on the beat. Returns how many the bar has and
 * at place l->p the track and the number of its pickup */
static uint8_t seqc_pickups(seqc_look_t *l, uint8_t *track, uint8_t *turn)
{
	static const uint8_t drums[3] = { SCAT_SNARE, 2, 4 };
	uint8_t n = 0;
	*track = SEQC_NUM_TRACKS;
	for (uint8_t i = 0; i < 3u; i++)
	{
		const uint8_t t = drums[i];
		if (!(l->use & SEQC_BIT(t)) || seqc_loud(l, t) < SCAT_WHISPER)
			continue;
		for (int p = 14; p > 0 && n < SCAT_PICKUPS; p--)
		{
			if ((p & 3) == 0 || (l->w[t] & (SCAT_AT(p) | SCAT_AT(p + 1))) != SCAT_AT(p + 1) || !seqc_accent(l, t, p + 1))
				continue;
			if (p == l->p && *track >= SEQC_NUM_TRACKS)
			{
				*track = t;
				*turn = n;
			}
			n++;
		}
	}
	return n;
}
//------------------------------------------------------------------------------
/** GHOST: quiet 16ths between the hits, the same in every bar. One in every beat from the first step
 * on, a hat; then the drums' pickups into their own accents, over the hat; then the snare's around
 * the backbeat, the other off 16ths, the percussion in what is left; at last the percussion joins
 * the off 16ths. But for the pickups there is one voice in each 16th */
static void seqc_ghosts(seqc_look_t *l, seqc_part_t *part, int k)
{
	static const uint8_t other[4] = { 53, 41, 47, 59 };
	const int p = l->p, q = p & 3, beat = p - q;
	uint8_t up, turn = 0;
	const uint8_t ups = seqc_pickups(l, &up, &turn);
	if (up < SEQC_NUM_TRACKS)
		seqc_give(l, part, up, seqc_level(k, 9 + 8 * turn, 65, 90), 1);
	/* a snare that has its pickups leaves the other two places to the others until later */
	const uint8_t late = (uint8_t)((ups > 1u) ? 8u * (ups - 1u) : 0u);
	uint8_t snare[16] = { 0 };
	snare[9] = (uint8_t)(17u + late);
	snare[6] = (uint8_t)(25u + late);
	snare[14] = (uint8_t)(33u + late);
	/* but not beside its own hits: with a backbeat on the third beat it would play four 16ths in a row */
	if (seqc_there(l, SCAT_SNARE, p - 1) || seqc_there(l, SCAT_SNARE, p + 1) || seqc_there(l, SCAT_SNARE, p + 2))
		snare[p] = 0;
	/* the hats' job stays with the hats and the percussion while one of them plays: a snare in every beat
	 * would be a second backbeat */
	const uint8_t hats = (uint8_t)(SEQC_BIT(SCAT_HAT) | SEQC_BIT(4)), hands = (uint8_t)(hats | SEQC_BIT(2));
	const uint8_t others = (l->use & hands) ? (uint8_t)~hands : 0u;
	uint8_t t = SEQC_NUM_TRACKS;
	bool fill = false;
	if (q & 1)
	{	/* the beat's last 16th, or its second where only that has room for a hat, or else for the percussion */
		bool second = !seqc_room(l, hats, beat + 3) && seqc_room(l, hats, beat + 1);
		if (!second && !seqc_room(l, hands, beat + 3))
			second = seqc_room(l, SEQC_BIT(2), beat + 1);
		const int start = (second == (q == 1)) ? 1 : other[beat / 4];
		/* the job that starts first comes first, so that none moves while the knob turns */
		if (snare[p] != 0 && snare[p] < start)
		{
			t = seqc_pick(l, seqc_snares, p, SEQC_BIT(SCAT_OPEN), false);
			seqc_give(l, part, t, seqc_level(k, snare[p], 65, 90), 1);
		}
		if (t >= SEQC_NUM_TRACKS)
		{
			t = seqc_pick(l, seqc_hats, p, others, false);	/* a soft one as loud as it is written */
			seqc_give(l, part, t, (t < SEQC_NUM_TRACKS && seqc_loud(l, t) < SCAT_WHISPER) ? seqc_level(k, start, 100, 100)
					: seqc_level(k, start, 75, 100), 1);
			fill = (k >= start) && (start == 1);
		}
		if (t >= SEQC_NUM_TRACKS && fill && (t = seqc_pick(l, seqc_hats, p, others, true)) < SEQC_NUM_TRACKS)
		{	/* no room at all: a soft second stroke, a 32nd after the hit */
			part[t].hits = 2;
			part[t].rat = seqc_percent(seqc_loud(l, t), (uint8_t)seqc_level(k, start, 75, 100));
		}
	}
	else if (snare[p] != 0)
	{
		t = seqc_pick(l, seqc_snares, p, SEQC_BIT(SCAT_OPEN), false);
		seqc_give(l, part, t, seqc_level(k, snare[p], 65, 90), 1);
	}
	/* the percussion proper; a hat only where nobody else plays */
	const uint8_t not = (uint8_t)(SEQC_BIT(1) | SEQC_BIT(SCAT_SNARE) | SEQC_BIT(SCAT_OPEN) | ((q == 2) ? 0u : SEQC_BIT(SCAT_HAT))
			| ((t < SEQC_NUM_TRACKS) ? SEQC_BIT(t) : 0u));
	if ((q == 2 && t >= SEQC_NUM_TRACKS) || (q & 1))
		seqc_give(l, part, seqc_pick(l, seqc_percs, p, not, false), seqc_level(k, (q == 2) ? 81 - beat : ((q == 1) ? 85 : 89) + 3 * beat, 70, 95), 1);
}
//------------------------------------------------------------------------------
/** TRI: three against four, through the bars of the phrase: the percussion plays every third 16th
 * and leaves the others, then the hats, then the other hats and cymbals go, at last the snare joins */
static void seqc_threes(seqc_look_t *l, seqc_part_t *part, int k, uint32_t b)
{
	const uint8_t one = seqc_player(l, seqc_percs, 0);
	if (one >= SEQC_NUM_TRACKS)
		return;
	const int end = (l->use & ~(SEQC_BIT(SCAT_KICK) | SEQC_BIT(1) | SEQC_BIT(one))) ? 72 : 120;	/* alone it has the whole travel */
	uint8_t two = SCAT_HAT;		/* the closed hat, however soft it is written; a cymbal or the open hat without it */
	if (!(l->use & ~SEQC_BIT(one) & SEQC_BIT(SCAT_HAT)))
		two = seqc_player(l, seqc_hats, (uint8_t)~((SEQC_BIT(4) | SEQC_BIT(SCAT_OPEN)) & ~SEQC_BIT(one)));
	if ((16u * b + l->p) % 3u == 0)
	{
		const uint8_t t = seqc_voiceFree(l, one, l->p) ? one : seqc_pick(l, seqc_percs, l->p, SEQC_BIT(one), false);
		seqc_give(l, part, t, seqc_level(k, 1, 75, 100), 1);
		if (two < SEQC_NUM_TRACKS && seqc_voiceFree(l, two, l->p))
			seqc_give(l, part, two, seqc_level(k, 25, 70, 95), 1);
		if ((l->use & SEQC_BIT(SCAT_SNARE)) && one != SCAT_SNARE)
			seqc_give(l, part, SCAT_SNARE, seqc_level(k, 97, 60, 80), 1);
		return;
	}
	for (uint8_t t = 1; t < SEQC_NUM_TRACKS; t++)
	{
		int keep = 100;
		if (t == one)
			keep = 48 - 48 * (k - 1) / end;	/* 6 dB down at once: an accent on the threes */
		else if (t == two)
			keep = 100 - 100 * (k - 24) / 64;
		else if (t >= 4u)
			keep = 100 - 100 * (k - 56) / 56;
		part[t].keep = (uint8_t)((keep < 0) ? 0 : (keep > 100) ? 100 : keep);
		part[t].add = (uint8_t)(part[t].add * (254 - k) / 254);	/* a ghost here steps back, not out */
	}
}
//------------------------------------------------------------------------------
/** GAP: every beat is eaten from its end, a 16th that has hits at a time: it sinks in every beat at
 * once and goes in one beat after the other, the bar's last first, which is also eaten faster. The
 * 16ths the pattern has share the knob up to the kick, so that a kick and a hat fill the travel as
 * a full bar does. Then the backbeat and the kick by turns, from the bar's end; the kick of its first
 * half stays */
static void seqc_holes(seqc_look_t *l, seqc_part_t *part, int k)
{
	const int p = l->p;
	/* the backbeat; a pattern in half time has it on the third beat */
	const uint32_t back = (seqc_there(l, SCAT_SNARE, 4) || seqc_there(l, SCAT_SNARE, 12) || !seqc_there(l, SCAT_SNARE, 8))
			? SCAT_AT(4) | SCAT_AT(12) : SCAT_AT(8);
	bool keepBack = false;	/* a bar of kick and backbeat, whatever else there seldom plays, has nothing else to give */
	for (uint8_t t = 1; t < SEQC_NUM_TRACKS && !keepBack; t++)
		for (uint32_t w = l->w[t] & ~(SCAT_AT(1) - 1u) & ~((t == SCAT_SNARE) ? back : 0u); w != 0 && !keepBack; )
		{
			const int last = 27 - __builtin_clz(w);
			keepBack = seqc_there(l, t, last);
			w &= ~SCAT_AT(last);
		}
	uint8_t heard = 0;	/* whispers are not counted, or the knob would spend its travel on them */
	for (uint8_t t = 1; t < SEQC_NUM_TRACKS; t++)
		if ((l->use & SEQC_BIT(t)) && seqc_loud(l, t) >= SCAT_WHISPER)
			heard |= SEQC_BIT(t);
	uint32_t give = 0;	/* the places with something to give before the backbeat and the kick */
	for (uint8_t whisper = 0; whisper < 2u && give == 0; whisper++)
	{
		if (whisper)
			heard = l->use;		/* there is nothing louder */
		for (uint8_t t = 1; t < SEQC_NUM_TRACKS; t++)
			if (heard & SEQC_BIT(t))
				give |= l->w[t] & ~(SCAT_AT(1) - 1u) & ~((t == SCAT_SNARE && keepBack) ? back : 0u);
	}
	static const uint8_t order[4] = { 3, 1, 2, 0 };
	int stages = 1, beats = 0, turn = 0;	/* the most 16ths a beat gives, the beats that give, this one's turn */
	for (uint8_t i = 0; i < 4u; i++)
	{
		const int n = __builtin_popcount(give & (0xFu << (4 + 4 * order[i])));
		if (order[i] == p / 4)
			turn = beats;
		beats += (n != 0) ? 1 : 0;
		stages = (n > stages) ? n : stages;
	}
	const int wide = 80 / stages, stay = (beats != 0) ? turn * wide / beats : 0;
	int after = 0;		/* the 16ths after it in the beat with a hit that is likely to play */
	for (int i = p + 1; i <= (p | 3); i++)
	{
		bool any = false;
		for (uint8_t t = 1; t < SEQC_NUM_TRACKS && !any; t++)
			any = (heard & SEQC_BIT(t)) && seqc_there(l, t, i);
		after += any ? 1 : 0;
	}
	for (uint8_t t = 0; t < SEQC_NUM_TRACKS; t++)
	{
		int start = 1 + after * ((p >= 12) ? wide * 2 / 3 : wide), fade = stay;
		if (t == SCAT_KICK)
			start = (p >= 12) ? 85 : (p >= 8) ? 109 : 128;
		else if (t == SCAT_SNARE && keepBack && (back & SCAT_AT(p)))
			start = (p == 12) ? 73 : 97;
		if (t == SCAT_KICK || start + fade > 119 || (t == SCAT_SNARE && keepBack && (back & SCAT_AT(p))))
			fade = 8;
		if (k < start)
			continue;
		const int left = (k - start >= fade) ? 0 : 40 - 20 * (k - start) / fade;	/* 8 dB down at once */
		part[t].keep = (uint8_t)(part[t].keep * left / 100);
		part[t].add = (uint8_t)(part[t].add * left / 100);
		if (left == 0)
			part[t].hits = 1;
	}
}
//------------------------------------------------------------------------------
/** ROLL: the end of every beat in 32nds, and a run of the snare into every one; the run grows from
 * its end back, then the 32nds do; a little longer into the phrase's one */
static void seqc_rolls(seqc_look_t *l, seqc_part_t *part, int k, uint32_t b)
{
	static const uint8_t pair[16] = { 0, 0, 0, 1, 0, 0, 0, 1, 113, 97, 81, 1, 65, 49, 33, 1 };
	const int p = l->p, left = 15 - p;
	const int more = (b == 3u && k > 8) ? ((k + 16 > 127) ? 127 : k + 16) : k;
	const uint8_t run = seqc_player(l, seqc_snares, 0);
	if (run < SEQC_NUM_TRACKS && p >= 4 && seqc_voiceFree(l, run, p))
	{
		const int high = 100 - 3 * left;		/* it rises into the one */
		seqc_give(l, part, run, seqc_level(more, 9 + 10 * left, (high > 80) ? high * 3 / 4 : 60, high),
				(p >= 12 && more >= 97 + 8 * left) ? 2 : 1);
	}
	if (pair[p] != 0 && k >= pair[p])
	{
		uint8_t t = seqc_pick(l, seqc_hats, p, (run < SEQC_NUM_TRACKS) ? SEQC_BIT(run) : 0, true);
		if (t >= SEQC_NUM_TRACKS)
			t = seqc_pick(l, seqc_hats, p, 0, true);
		seqc_give(l, part, t, seqc_level(k, pair[p], 70, 100), 2);
	}
}
//------------------------------------------------------------------------------
/** what the knobs make of every track in the 16th that plays, or in the next (early). Worked out from
 * the knobs, the pattern, the mutes and the place alone: the same knobs always play the same. Who
 * wins: the roll plays through the holes, the holes take the ghosts and the threes, a ghost off the
 * threes steps back. True if a knob is up; the bar's first 16th is never touched */
static bool seqc_scatParts(uint8_t pattern, bool early, seqc_part_t part[SEQC_NUM_TRACKS])
{
	const uint8_t *k = seqc_scat.amount;
	for (uint8_t t = 0; t < SEQC_NUM_TRACKS; t++)
		part[t] = (seqc_part_t){ .keep = 100, .add = 0, .rat = 0, .hits = 1 };
	if (seqc_scat.place[early] == 0 || (k[0] | k[1] | k[2] | k[3]) == 0)
		return false;
	seqc_look_t l;
	seqc_look(&l, pattern, early);
	if (k[SEQC_SCAT_GHOST] != 0)
		seqc_ghosts(&l, part, k[SEQC_SCAT_GHOST]);
	if (k[SEQC_SCAT_TRI] != 0)
		seqc_threes(&l, part, k[SEQC_SCAT_TRI], seqc_scat.bar[early]);
	if (k[SEQC_SCAT_GAP] != 0)
		seqc_holes(&l, part, k[SEQC_SCAT_GAP]);
	if (k[SEQC_SCAT_ROLL] != 0)
		seqc_rolls(&l, part, k[SEQC_SCAT_ROLL], seqc_scat.bar[early]);
	return true;
}
//------------------------------------------------------------------------------
/** how the occurrence of track t at (pattern, step) plays, now or as the next 16th (early): the
 * landing decides, or the knobs' part of it; NULL: as it is written. No track loses its place */
static seqc_score_t seqc_scoreOf(uint8_t t, uint8_t pattern, uint8_t step, bool early, const seqc_part_t *part)
{
	seqc_score_t sc = { .src = step, .main = 100, .add = 0, .rat = 0, .hits = 1, .added = 0 };
	if ((seqc_trk.own & SEQC_BIT(t)) || seqc_landScore(t, (uint32_t)(seqc.absStep + (early ? 1 : 0)), pattern, step, &sc)
			|| part == NULL)
		return sc;
	sc.main = part->keep;
	sc.add = part->add;
	sc.rat = part->rat;
	sc.hits = part->hits & 15u;
	return sc;
}
//------------------------------------------------------------------------------
/** true if the pattern fills whole bars: then the phrase counts from the start, whatever plays */
static bool seqc_wholeBars(uint8_t pattern) { return seqc_trackLength(pattern, seqc_trk.master) % 16u == 0; }
/** at the master boundary n, before the host hears of it */
static void seqc_scatBoundary(uint32_t n, uint8_t pattern)
{
	const uint8_t m = seqc_trk.master;
	const uint32_t bar = (seqc_trk.bar[m] < 0) ? 0u : (uint32_t)seqc_trk.bar[m], len = seqc_trackLength(pattern, m);
	seqc_scat.phase = (uint8_t)((bar - n) & 15u);
	const bool whole = seqc_wholeBars(pattern);
	for (uint32_t e = 0; e < 2u; e++)
	{
		const uint32_t s = (bar + e) % len;
		seqc_scat.place[e] = (uint8_t)(s % 16u);
		seqc_scat.bar[e] = (uint8_t)((whole ? (n + e + seqc_scat.phase) / 16u
				: (seqc_trk.loop[m] + (bar + e) / len) * ((len + 15u) / 16u) + s / 16u) % 4u);
	}
	if (seqc_scat.land == SEQC_LAND_SET && (int32_t)(n - seqc_scat.at) >= 0)
	{
		seqc_scat.land = SEQC_LAND_OFF;
		seqc_scat.landings++;
	}
}

//------------------------------------------------------------------------------
/** v0.13: the late part of an occurrence as most are, on the grid as it is written: one hit without a
 * shift, on a track without delay, humanize or templates, and nothing of scatter's. It does what
 * seqc_generate() would, in a third of the time: seven of these are in the block of a full 16th.
 * False if the occurrence has more to it, and nothing is done */
static bool seqc_generatePlain(uint8_t track, uint32_t absStep, uint8_t pattern, uint8_t step,
		const seqc_place_t *pl, seqc_draw_t *d)
{
	const seqc_view_t *v = seqc_viewOf(pattern);
	if (v == NULL || (d->timed && d->offset < 0))
		return false;
	seqc_scat.score[track] = (seqc_score_t){ .src = step, .main = 100, .hits = 1 };	/* seqc_scoreOf()'s */
	if (!((v->on[(step >> 4) & 3u][track] >> (step & 15u)) & 1u))
	{
		seqc_noTrig(d);
		return true;
	}
	const uint32_t i = track * SEQC_NUM_STEPS + step;
	const StepTiming timing = v->timing[i];
	const TrackGroove g = v->groove[track];
	if (timing.flam != 0 || timing.shift != SEQC_SHIFT_CENTER || (g.humTime | g.humVol) != 0 || g.delay != 0
			|| d->jitter != 0 || d->velPct != 0
			|| (v->tmpl[track].id | v->vtmpl[track].id) != 0 || stepFine_get(&v->fine[track * STEP_FINE_BYTES], step) != 0)
		return false;
	const Step *data = &v->step[i];
	seqc_draw(d, &g);
	if (!seqc_plays(d, (uint8_t)(data->prob & STEP_PROB_MASK), pl))
		return true;
	const seqc_event_t ev = {
		.tick = pl->base + ((absStep & 1u) ? pl->swing : 0), .absStep = absStep, .track = track, .pattern = pattern,
		.step = step, .hit = 0, .vel = data->volume & 0x7f, .note = data->note, .reserved = 0,
		.flags = (data->prob & STEP_SLIDE_FLAG) ? SEQC_EVF_SLIDE : 0,
		.p1Nr = data->param1Nr, .p1Val = data->param1Val, .p2Nr = data->param2Nr, .p2Val = data->param2Val,
	};
	seqc_queueStage(&ev);
	return true;
}
//------------------------------------------------------------------------------
/** queue the hits of occurrence (track, absStep) at (pattern, step) that belong to
 * one part (N3): the early part has the hits before absStep * 96, the late part
 * the rest.
 * The early part keeps the timing it read (swing + shift, ratchet hits) in the
 * slot, and whether it played (stepOn() and the draw), also when the step did
 * not play. If that timing had a hit before absStep * 96, the late part follows
 * the early part: it plays if the early part played, whatever stepOn() and the
 * probability read now, and otherwise not at all. So the hits of a step play
 * together or not at all.
 * Otherwise the late part reads stepOn() and the probability again, with the
 * same draw, and reads the timing again, so an edit or a shuffle change before
 * the boundary applies; but it keeps the early part's timing if the timing read
 * now would put a hit before absStep * 96, which has passed. Either way every
 * hit is generated once (decision 9 of epic E1).
 * v0.2: the occurrence lies at the place pl; its hits are spread over the track
 * step pl->len, and an early part generates none before pl->minTick.
 * v0.11: scatter's part decides its loudness, its source step and its hits (seqc_scoreOf()).
 * v0.12: part is what the knobs make of it, NULL as written; where the step does not play, by its
 * probability or condition, scatter's own hit does. */
static void seqc_generate(uint8_t track, uint32_t absStep, uint8_t pattern, uint8_t step, bool early,
		const seqc_place_t *pl, const seqc_part_t *part)
{
	seqc_draw_t *d = seqc_slot(track, absStep, pattern, step, pl->first);
	if (!early && part == NULL && seqc_scat.land == SEQC_LAND_OFF && seqc_generatePlain(track, absStep, pattern, step, pl, d))
		return;
	const bool followsEarly = !early && d->timed && d->offset < 0;
	if (followsEarly && !d->played)
		return;
	//LICHOMAT v0.11: scatter's part; the late hits of a step whose first ones were early keep theirs
	if (!followsEarly)
		seqc_scat.score[track] = seqc_scoreOf(track, pattern, step, early, part);
	seqc_score_t sc = seqc_scat.score[track];
	if (sc.main == 0 && sc.add == 0)
	{
		seqc_noTrig(d);
		return;
	}
	const Step *data = NULL;
	bool plays = followsEarly;
	const bool on = !followsEarly && sc.main != 0 && (sc.added || seqc_stepOn(pattern, track, sc.src));
	if (!early && !followsEarly && !on && sc.add == 0)
	{	//LICHOMAT v0.13: a 16th without a hit, which most are: nothing to read
		seqc_noTrig(d);
		return;
	}
	const TrackGroove g = seqc_groove(pattern, track);
	if (on)
	{
		seqc_draw(d, &g);
		data = seqc_step(pattern, track, sc.src);
		plays = sc.added || seqc_plays(d, (uint8_t)(data->prob & STEP_PROB_MASK), pl);
	}
	else if (!followsEarly)
		seqc_noTrig(d);
	if (!plays && sc.add != 0)
	{	//LICHOMAT v0.12: scatter's own hit; it draws only what it needs, so the chances of the others stay
		sc.src = seqc_lastHit(pattern, track, step);
		sc.main = 0;
		seqc_scat.score[track] = sc;
		if (g.humTime > 0 || g.humVol > 0)
			seqc_draw(d, &g);
		data = seqc_step(pattern, track, sc.src);
		plays = true;
	}
	if (!plays && !early)
		return;
	const StepTiming timing = seqc_timing(pattern, track, step);
	uint8_t hits = (sc.main != 0) ? seqc_hitCount(timing.flam) : 1u;
	const bool rolled = sc.hits > hits;	//LICHOMAT v0.11: scatter's roll
	if (rolled)
		hits = sc.hits;
	uint16_t len = pl->len;
	//v0.7: the timing and the velocity template at one position q (plan v0.7 V7-5)
	const TrackTemplate tp = seqc_tmplOf(pattern, track);
	const TrackTemplate vt = seqc_vtmplOf(pattern, track);
	const uint32_t q = (tp.id != 0 || vt.id != 0) ? seqc_templatePos(pattern, track, step, pl) : 0u;
	const int pos = seqc_stepPos(seqc_shiftFor(timing.shift, len), seqc_fineTicks(pattern, track, step, len),
			seqc_templateG(tp, q, len), len);
	int offset = seqc_offset(d, &g, pos, absStep, pl);
	if (early)
	{
		d->timed = true;
		d->played = plays;
		d->hits = hits;
		d->offset = (int16_t)offset;
		d->len = len;
		if (!plays || offset >= 0)	//LICHOMAT v0.7: no hit before the boundary, so none to queue here: skip the velocity and the hit loop (CPU)
			return;
	}
	else if (d->timed && (d->offset < 0 || offset < 0))
	{
		hits = d->hits;
		offset = d->offset;
		len = d->len;
	}
	if (data == NULL)
		data = seqc_step(pattern, track, sc.src);
	const seqc_tick_t first = pl->base + offset;
	uint8_t vel = seqc_humanVel(seqc_templateVel((uint8_t)(data->volume & 0x7f), vt, q), d);	//v0.7: the velocity template, then v0.2's humanize volume (V7-4)

	vel = seqc_percent(vel, sc.main);
	const uint8_t own = seqc_humanVel(sc.add, d);	//LICHOMAT v0.12: scatter's hits have their own velocity, not the template's
	if (own > vel)
		vel = own;
	const uint8_t velRat = (sc.rat != 0) ? seqc_humanVel(sc.rat, d) : vel;
	for (uint8_t j = 0; j < hits; j++)
	{
		const seqc_tick_t tick = first + (seqc_tick_t)((uint32_t)j * len / hits);
		if ((tick < pl->base) != early || tick < pl->minTick)
			continue;
		const seqc_event_t ev = {
			.tick = tick, .absStep = absStep, .track = track, .pattern = pattern, .step = step,
			.hit = j, .vel = (rolled && j) ? velRat : vel, .note = data->note, .reserved = 0,
			.flags = (j == 0 && sc.main != 0 && (data->prob & STEP_SLIDE_FLAG)) ? SEQC_EVF_SLIDE : 0,
			.p1Nr = data->param1Nr, .p1Val = data->param1Val, .p2Nr = data->param2Nr, .p2Val = data->param2Val,
		};
		seqc_queueStage(&ev);
	}
}
//------------------------------------------------------------------------------
/** true if the track's skip-once marker drops occurrence (track, n) at its
 * boundary. A marker for n is cleared here, whether it matches or not. */
static bool seqc_skipLate(uint8_t track, uint32_t n, uint8_t pattern, uint8_t step)
{
	seqc_skip_t *m = &seqc_skip[track];
	if (!m->valid || m->absStep > n)
		return false;
	m->valid = false;
	if (m->absStep != n || m->pattern != pattern || m->step != step)
		return false;
	seqc.stats.skipDrops++;
	return true;
}
//------------------------------------------------------------------------------
/** true if the track's skip-once marker drops the early part of occurrence
 * (track, n) */
static bool seqc_skipEarly(uint8_t track, uint32_t n, uint8_t pattern, uint8_t step)
{
	const seqc_skip_t *m = &seqc_skip[track];
	return m->valid && m->absStep == n && m->pattern == pattern && m->step == step;
}
//------------------------------------------------------------------------------
static struct { uint8_t on, steps[SEQC_NUM_TRACKS]; } seqc_rollRamp;
void seqc_setRollRamp(bool on) { seqc_rollRamp.on = on; }
/** the roll events of track t at its step boundary at tick (spec 6.6): at the swung grid
 * position of the step, with its note and p-locks; v0.2: in the track's own steps, without
 * delay or humanize; v0.3: SEQC_ROLL(span, hits), each hit with the step's swing */
static void seqc_rollHits(uint8_t t, uint8_t pattern, seqc_tick_t tick, uint8_t rate)
{
	const uint32_t span = SEQC_ROLL_SPAN(rate);
	/* LICHOMAT v0.11: a held roll comes up from 45 to full over its first beat */
	uint8_t vel = SEQC_ROLL_VELOCITY;
	if (seqc_rollRamp.on)
	{
		vel = (uint8_t)(45u + 55u * seqc_rollRamp.steps[t] / 4u);
		if (seqc_rollRamp.steps[t] < 4u)
			seqc_rollRamp.steps[t]++;
	}
	const uint32_t hits = SEQC_ROLL_HITS(rate);
	const uint8_t step = (uint8_t)seqc_trk.index[t];
	const uint32_t len = (uint32_t)seqc_trk.len[t];
	const uint32_t from = (uint32_t)(step % span) * len;	/* this step's start in the span */
	const Step *data = seqc_step(pattern, t, step);
	const uint32_t abs = (uint32_t)seqc_trk.abs[t];
	const seqc_tick_t base = tick + ((abs & 1u) ? seqc_swingFor(seqc_gen.shuffle, seqc_trk.len[t]) : 0);
	for (uint32_t j = 0; j < hits; j++)
	{
		const uint32_t pos = j * span * len / hits;
		if (pos < from || pos >= from + len)
			continue;
		const seqc_event_t ev = {
			.tick = base + (seqc_tick_t)(pos - from),
			.absStep = abs, .track = t, .pattern = pattern, .step = step, .hit = (uint8_t)j,
			.vel = vel, .note = data->note, .flags = SEQC_EVF_ROLL, .reserved = 0,
			.p1Nr = data->param1Nr, .p1Val = data->param1Val, .p2Nr = data->param2Nr, .p2Val = data->param2Val,
		};
		seqc_queueStage(&ev);
	}
}
/** v0.13: and first whether it has any, for every track at every 16th */
static inline void seqc_queueRoll(uint8_t t, uint8_t pattern, seqc_tick_t tick)
{
	const uint8_t rate = seqc.host.rollRate(seqc.host.ctx, t);
	const uint32_t span = SEQC_ROLL_SPAN(rate);
	if (rate == 0 || span == 0 || span > 16u)
		seqc_rollRamp.steps[t] = 0;
	else
		seqc_rollHits(t, pattern, tick, rate);
}
//------------------------------------------------------------------------------
/** boundary step 4: the roll events of the tracks this master boundary steps (grid) */
static void seqc_queueRolls(uint8_t pattern, uint8_t grid, seqc_tick_t tick)
{
	for (uint8_t t = 0; t < SEQC_NUM_TRACKS; t++)
		if (grid & SEQC_BIT(t))
			seqc_queueRoll(t, pattern, tick);
}
//------------------------------------------------------------------------------
/** the loop count of track t's next occurrence, at index step */
static uint32_t seqc_nextLoop(uint8_t t, uint8_t step)
{
	return seqc_trk.loop[t] + ((step == 0 && seqc_trk.index[t] >= 0) ? 1u : 0u);
}
//------------------------------------------------------------------------------
/** boundary step 5: the late part of the step that begins here, for the tracks this
 * master boundary steps */
static void seqc_generateLate(uint8_t pattern, uint8_t grid, seqc_tick_t tick)
{
	seqc_part_t part[SEQC_NUM_TRACKS];
	const bool scat = seqc_scatParts(pattern, false, part);
	for (uint8_t t = 0; t < SEQC_NUM_TRACKS; t++)
	{
		if (!(grid & SEQC_BIT(t)))
			continue;
		const uint8_t step = (uint8_t)seqc_trk.index[t];
		const uint32_t abs = (uint32_t)seqc_trk.abs[t];
		if (seqc_skipLate(t, abs, pattern, step))
			continue;
		const seqc_place_t pl = seqc_place(tick, tick, seqc_trk.len[t], seqc_trk.loop[t],
				(seqc_trk.first & SEQC_BIT(t)) != 0);
		seqc_generate(t, abs, pattern, step, false, &pl, scat ? &part[t] : NULL);
	}
}
//------------------------------------------------------------------------------
/** true if ev is a step hit of the track in arg for an occurrence after its current one */
static bool seqc_isLaterHit(const seqc_event_t *ev, const void *arg)
{
	const uint8_t t = *(const uint8_t *)arg;
	return ev->track == t && (ev->flags & SEQC_EVF_ROLL) == 0 && (int64_t)ev->absStep > (int64_t)seqc_trk.abs[t];
}
/** v0.2: remove the queued step hits of the track's occurrences after its current one,
 * the prediction of a step that will not begin (a restart of a track on its own grid) */
static void seqc_queueRemoveLater(uint8_t track)
{
	seqc_queueCompact();
	seqc_queueMerge();
	(void)seqc_queueRemoveIf(seqc_isLaterHit, &track);
}
//------------------------------------------------------------------------------
/** v0.2: the early part of the predicted restart's first step on track t, as occurrence
 * abs, with no hit before minTick */
static void seqc_generateFirst(uint8_t t, uint32_t abs, seqc_tick_t minTick)
{
	const uint8_t p = seqc_trk.restartPattern;
	const TrackGroove g = seqc_groove(p, t);
	const seqc_place_t pl = seqc_place(seqc_trk.restartAt, minTick, seqc_stepTicks(&g), 0, true);
	seqc_trk.restartDone |= SEQC_BIT(t);
	if (!seqc_skipEarly(t, abs, p, 0))
		seqc_generate(t, abs, p, 0, true, &pl, NULL);
}
//------------------------------------------------------------------------------
/** v0.2: at a boundary of track t (own grid, or leaving the master grid) at now, the
 * early part of its next step, which begins at nextTick, or of the predicted restart's
 * first step if that comes first (nothing at a predicted song end). If the prediction
 * took this boundary for the track's last before the restart but the tempo read here
 * puts another one before it, the predicted first step is removed, and the last
 * boundary generates it again */
static void seqc_trackEarly(uint8_t t, uint8_t pattern, seqc_tick_t nextTick, seqc_tick_t now)
{
	const uint32_t abs = (uint32_t)seqc_trk.abs[t] + 1u;
	if (seqc_trk.restartAt != SEQC_NO_TICK)
	{
		if (nextTick >= seqc_trk.restartAt)
		{
			if (seqc_trk.restartPattern != SEQC_NO_PATTERN && !(seqc_trk.restartDone & SEQC_BIT(t)))
				seqc_generateFirst(t, abs, now);
			return;
		}
		if (seqc_trk.restartDone & SEQC_BIT(t))
		{
			seqc_queueRemoveLater(t);	/* the first step as occurrence abs */
			seqc_trk.restartDone &= (uint8_t)~SEQC_BIT(t);
		}
	}
	const uint8_t step = (uint8_t)seqc_nextIndex(seqc_trk.index[t], seqc_trackLength(pattern, t));
	if (seqc_skipEarly(t, abs, pattern, step))
		return;
	const seqc_place_t pl = seqc_place(nextTick, now, seqc_trk.len[t], seqc_nextLoop(t, step), false);
	seqc_generate(t, abs, pattern, step, true, &pl, NULL);
}
//------------------------------------------------------------------------------
/** boundary step 6: the early parts generated at the master boundary n at tick:
 * - step n+1 of each track at x1 on the master grid, as in v0.1; at a predicted
 *   restart (the master track wraps at n+1 and the pattern changes) the next pattern's
 *   first step;
 * - the next step of each track that leaves the master grid here, or the predicted
 *   restart's first step if that comes first (seqc_trackEarly()); at a song end at n+1
 *   only a next step that begins before it;
 * - at a song end at n+1, as at x1, no step of a track on its own grid that begins at
 *   or after the end: the end is predicted like a restart into no pattern, which its
 *   boundaries before the end do not generate (seqc_trackEarly()), and the prediction
 *   of such a step is removed;
 * - at a predicted restart, the first step of each other track on its own grid that has no
 *   boundary of its own before the restart, or one with a step of 96 ticks or more
 *   (that boundary skips it, unless the tempo it reads puts another one before the
 *   restart); the others generate it at their last boundary before
 *   the restart (seqc_trackEarly()) */
static void seqc_generateEarly(uint8_t pattern, uint8_t grid, seqc_tick_t tick)
{
	const uint8_t m = seqc_trk.master;
	const seqc_tick_t at = tick + SEQC_TICKS_PER_STEP;
	uint8_t next = pattern;
	bool restart = false;

	if (seqc_nextIndex(seqc_trk.bar[m], seqc_trackLength(pattern, m)) == 0)
	{
		restart = seqc.host.peekNextPattern(seqc.host.ctx, &next);
		if (next == SEQC_NO_PATTERN)
		{
			/* the song ends at n+1: only the next step of a track on its own grid that
			 * begins before the end */
			seqc_trk.restartAt = at;
			seqc_trk.restartPattern = SEQC_NO_PATTERN;
			seqc_trk.restartDone = 0;
			for (uint8_t t = 0; t < SEQC_NUM_TRACKS; t++)
			{
				if (!(seqc_trk.own & SEQC_BIT(t)))
					continue;
				if (grid & SEQC_BIT(t))
					seqc_trackEarly(t, pattern, seqc_trk.next[t], tick);	/* it leaves the master grid here */
				else if (seqc_trk.next[t] >= at)
					seqc_queueRemoveLater(t);	/* its prediction of a step after the end */
			}
			return;
		}
	}
	if (restart)
	{
		seqc_trk.restartAt = at;
		seqc_trk.restartPattern = next;
		seqc_trk.restartDone = 0;
	}
	seqc_part_t part[SEQC_NUM_TRACKS];
	const bool scat = !restart && seqc_scatParts(next, true, part);	/* a new pattern begins on a one */
	for (uint8_t t = 0; t < SEQC_NUM_TRACKS; t++)
	{
		const uint8_t bit = SEQC_BIT(t);
		const uint32_t abs = (uint32_t)seqc_trk.abs[t] + 1u;
		if (!(seqc_trk.own & bit))
		{
			if (restart)
			{
				seqc_generateFirst(t, abs, tick);
				continue;
			}
			const uint8_t step = (uint8_t)seqc_nextIndex(seqc_trk.index[t], seqc_trackLength(next, t));
			if (seqc_skipEarly(t, abs, next, step))
				continue;
			const seqc_place_t pl = seqc_place(at, tick, SEQC_TICKS_PER_STEP, seqc_nextLoop(t, step), false);
			seqc_generate(t, abs, next, step, true, &pl, scat ? &part[t] : NULL);
		}
		else if (grid & bit)
			seqc_trackEarly(t, pattern, seqc_trk.next[t], tick);	/* it leaves the master grid here */
		else if (restart)
		{
			if (seqc_trk.next[t] >= at)
			{
				seqc_queueRemoveLater(t);	/* its prediction of a step after the restart */
				seqc_generateFirst(t, abs, tick);
			}
			else if (seqc_trk.len[t] >= SEQC_TICKS_PER_STEP)
				seqc_generateFirst(t, abs + 1u, tick);
		}
	}
}

//------------------------------------------------------------------------------
// Transport
//------------------------------------------------------------------------------
/** stop and keep the position (the caller has set it) */
static void seqc_stopTransport(void)
{
	seqc.state = SEQC_STOPPED;
	seqc.startPending = false;
	seqc_kickCut(false);	/* v0.13 */
	seqc_flushNoteOffs();
	seqc.host.transport(seqc.host.ctx, SEQC_TRANSPORT_STOP);
}
//------------------------------------------------------------------------------
/** clear what belongs to the current run: queue, note-offs, draws, same-tick
 * state and the skip-once markers (rewind and seek). The events that a choke of
 * this call removed are counted first, as if compacted (seqc_queueChoke()). */
static void seqc_clearRun(void)
{
	if (seqc_queue.chokeTracks != 0)
	{
		for (uint16_t i = 0; i < seqc_queue.count; i++)
		{
			if (seqc_isChoked(seqc_queueAt(i), NULL))
				seqc.stats.chokeDrops++;
		}
	}
	seqc_queue.head = 0;
	seqc_queue.count = 0;
	seqc_queue.chokeTracks = 0;
	seqc_stage.count = 0;
	seqc_ahead.wait = false;	/* v0.13 */
	seqc_flushNoteOffs();
	memset(seqc_gen.draw, 0, sizeof seqc_gen.draw);
	memset(seqc_fire.fired, 0, sizeof seqc_fire.fired);
	memset(seqc_skip, 0, sizeof seqc_skip);
	seqc_scat.land = SEQC_LAND_OFF;	/* v0.11: a stop ends the landing, the knobs stay */
	seqc_kickCut(true);	/* v0.13: and the kick is in, unless the hand holds it out */
}
//------------------------------------------------------------------------------
/** every track on the master grid at x1, before its first step (v0.2) */
static void seqc_resetTracks(void)
{
	memset(seqc_trk.index, -1, sizeof seqc_trk.index);
	memset(seqc_trk.bar, -1, sizeof seqc_trk.bar);
	memset(seqc_trk.abs, 0xFF, sizeof seqc_trk.abs);	/* -1 */
	memset(seqc_trk.loop, 0, sizeof seqc_trk.loop);
	seqc_trk.master = 0;
	seqc_trk.seeked = false;
	seqc_trk.own = 0;
	seqc_trk.first = 0;
	seqc_trk.restartAt = SEQC_NO_TICK;
	seqc_trk.restartDone = 0;
	for (uint8_t t = 0; t < SEQC_NUM_TRACKS; t++)
		seqc_trk.len[t] = SEQC_TICKS_PER_STEP;
	seqc_trk.serial++;
}
//------------------------------------------------------------------------------
/** back to the start, before step 0 */
static void seqc_rewindTransport(void)
{
	const bool wasAtStart = seqc.atStart;

	seqc_clearRun();
	seqc.absStep = -1;
	seqc_resetTracks();
	seqc.pos = seqc_startPosition();
	seqc_sl.lastClockPos = seqc.pos;
	seqc_out.nextPulse = 0;
	seqc.atStart = true;
	if (!wasAtStart)
		seqc.host.transport(seqc.host.ctx, SEQC_TRANSPORT_REWIND);
}
//------------------------------------------------------------------------------
/** arm: playback starts with a later clock */
static void seqc_arm(seqc_arm_t how)
{
	seqc.state = SEQC_ARMED;
	seqc_sl.arm = how;
	seqc.host.transport(seqc.host.ctx, SEQC_TRANSPORT_ARM);
}
//------------------------------------------------------------------------------
/** local start (seqc_start(), jack reset release): from the beginning; a slave
 * arms */
static void seqc_localStart(void)
{
	if (!seqc.atStart)
		seqc_rewindTransport();
	if (seqc.mode == SEQC_SYNC_INTERNAL)
	{
		seqc.state = SEQC_RUNNING;
		seqc.startPending = true;
		seqc.host.transport(seqc.host.ctx, SEQC_TRANSPORT_START);
	}
	else
		seqc_arm(SEQC_ARM_STEP_CLOCK);
}
//------------------------------------------------------------------------------
/** A transport that waits for its first clock since a rewind or a song position
 * is placed where the sync mode starts it: in a slave mode one clock before
 * step 0, or before the located step, so that the first clock plays it; in
 * internal sync at that step. The clock length depends on the sync mode and the
 * PPQ, so a change of either moves it. */
static void seqc_placeWaitingPosition(void)
{
	if (seqc.atStart)
		seqc.pos = seqc_startPosition();
	else if (seqc_trk.seeked && seqc.state != SEQC_RUNNING)
		seqc.pos = (double)seqc.absStep * SEQC_TICKS_PER_STEP + seqc_startPosition();
	else
		return;
	seqc_sl.lastClockPos = seqc.pos;
}
//------------------------------------------------------------------------------
/** song position (N6): seek to step sixteenths */
static void seqc_seek(uint16_t sixteenths)
{
	seqc_clearRun();
	const uint32_t steps = seqc.host.seekPosition(seqc.host.ctx, sixteenths);
	const uint8_t pattern = seqc.host.activePattern(seqc.host.ctx);
	seqc_resetTracks();
	for (uint8_t t = 0; t < SEQC_NUM_TRACKS; t++)
	{
		const uint8_t len = seqc_trackLength(pattern, t);
		seqc_trk.index[t] = (int8_t)(steps % len);
		seqc_trk.bar[t] = seqc_trk.index[t];
		seqc_trk.loop[t] = steps / len;
		seqc_trk.abs[t] = (int32_t)sixteenths;
		const TrackGroove g = seqc_groove(pattern, t);
		const uint16_t L = seqc_stepTicks(&g);
		if (L != SEQC_TICKS_PER_STEP)
		{
			/* v0.2: on its own grid from the run's start; k of its boundaries lie before
			 * the located step, and its step in progress there does not play */
			const uint64_t elapsed = (uint64_t)steps * SEQC_TICKS_PER_STEP;
			const uint32_t k = (uint32_t)((elapsed + L - 1u) / L);
			seqc_trk.own |= SEQC_BIT(t);
			seqc_trk.len[t] = L;
			seqc_trk.abs[t] = (int32_t)k - 1;
			seqc_trk.index[t] = k > 0 ? (int8_t)((k - 1u) % len) : (int8_t)-1;
			seqc_trk.loop[t] = k > 0 ? (k - 1u) / len : 0u;
			seqc_trk.next[t] = ((seqc_tick_t)sixteenths - (seqc_tick_t)steps) * SEQC_TICKS_PER_STEP
					+ (seqc_tick_t)k * L;
		}
	}
	seqc_trk.master = seqc_longestTrack(pattern);
	seqc_trk.seeked = true;
	seqc.absStep = sixteenths;
	seqc.atStart = false;
	seqc_placeWaitingPosition();			/* one clock before step sixteenths */
	seqc_out.nextPulse = (seqc_tick_t)sixteenths * SEQC_TICKS_PER_STEP;
	seqc_sl.clockCount = 0;
}

//------------------------------------------------------------------------------
// Step boundary
//------------------------------------------------------------------------------
/** v0.2: a pattern change at the master boundary at tick: every track restarts at its step
 * 0. On the master grid the index is 0 now, as in v0.1; a track on its own grid ends its
 * step in progress here, and its own boundary item at this tick begins step 0 */
static void seqc_restartTracks(seqc_tick_t tick)
{
	memset(seqc_trk.bar, 0, sizeof seqc_trk.bar);
	memset(seqc_trk.loop, 0, sizeof seqc_trk.loop);
	for (uint8_t t = 0; t < SEQC_NUM_TRACKS; t++)
	{
		if (seqc_trk.own & SEQC_BIT(t))
		{
			seqc_trk.index[t] = -1;
			seqc_trk.next[t] = tick;
			seqc_queueRemoveLater(t);
		}
		else
		{
			seqc_trk.index[t] = 0;
			seqc_trk.first |= SEQC_BIT(t);
		}
	}
}
//------------------------------------------------------------------------------
/** boundary steps 1 and 2: advance the counters, and call patternEnd() if the master
 * track wraps on the master grid. Returns false if the song ended there. v0.13: *longest: the pattern's
 * longest track if it is the same as before the boundary, else SEQC_NUM_TRACKS */
static bool seqc_advanceCounters(seqc_tick_t tick, uint8_t *longest)
{
	*longest = SEQC_NUM_TRACKS;
	seqc_trk.first = 0;
	if (seqc_trk.seeked)
	{
		seqc_trk.seeked = false;	/* the first boundary after a song position: the counters are set */
		return true;
	}
	const uint8_t pattern = seqc.host.activePattern(seqc.host.ctx);
	const uint8_t master = seqc_longestTrack(pattern);
	const bool wrap = seqc_nextIndex(seqc_trk.bar[master], seqc_trackLength(pattern, master)) == 0;

	seqc.absStep++;
	seqc.atStart = false;
	seqc_trk.serial++;
	for (uint8_t t = 0; t < SEQC_NUM_TRACKS; t++)
	{
		const uint8_t len = seqc_trackLength(pattern, t);
		seqc_trk.bar[t] = seqc_nextIndex(seqc_trk.bar[t], len);
		if (seqc_trk.own & SEQC_BIT(t))
			continue;
		const int8_t index = seqc_nextIndex(seqc_trk.index[t], len);
		if (seqc_trk.index[t] < 0)
			seqc_trk.first |= SEQC_BIT(t);
		else if (index == 0)
			seqc_trk.loop[t]++;
		seqc_trk.index[t] = index;
		seqc_trk.abs[t]++;
	}
	if (seqc_trk.restartAt <= tick)
		seqc_trk.restartAt = SEQC_NO_TICK;	/* the predicted restart is due: over, whatever patternEnd() says */
	if (!wrap)
	{
		*longest = master;
		return true;
	}
	switch (seqc.host.patternEnd(seqc.host.ctx))
	{
	case SEQC_PAT_CHANGED:
		seqc_restartTracks(tick);
		return true;
	case SEQC_PAT_STOP:
		seqc_stopTransport();
		seqc_rewindTransport();
		return false;
	default:
		return true;
	}
}
//------------------------------------------------------------------------------
/** boundary step 3b (v0.2): the tempo of the step that begins at this master boundary,
 * for each track it steps; a track whose tempo is not x1 leaves the master grid here */
static void seqc_readTempos(uint8_t pattern, uint8_t grid, seqc_tick_t tick)
{
	for (uint8_t t = 0; t < SEQC_NUM_TRACKS; t++)
	{
		if (!(grid & SEQC_BIT(t)))
			continue;
		const TrackGroove g = seqc_groove(pattern, t);
		seqc_trk.len[t] = seqc_stepTicks(&g);
		if (seqc_trk.len[t] != SEQC_TICKS_PER_STEP)
		{
			seqc_trk.own |= SEQC_BIT(t);
			seqc_trk.next[t] = tick + seqc_trk.len[t];
		}
	}
}
//------------------------------------------------------------------------------
/** v0.13: whether the early parts that a master boundary generates may come after its other events:
 * all of them lie after its tick. That fails only where the next boundary may begin a pattern: a
 * first step longer than 96 ticks reaches back to this one, and steps on a grid of their own that will
 * not begin have hits to take back */
static bool seqc_canWait(uint8_t pattern)
{
	const uint8_t m = seqc_trk.master;
	if (seqc_nextIndex(seqc_trk.bar[m], seqc_trackLength(pattern, m)) != 0)
		return true;
	uint8_t next = pattern;
	if (seqc_trk.own != 0)
		return false;
	if (!seqc.host.peekNextPattern(seqc.host.ctx, &next))
		return true;
	for (uint8_t t = 0; t < SEQC_NUM_TRACKS; t++)
	{
		const TrackGroove g = seqc_groove(next, t);
		if (seqc_stepTicks(&g) > SEQC_TICKS_PER_STEP)
			return false;
	}
	return true;
}
//------------------------------------------------------------------------------
/** v0.13: the early parts that the last master boundary left (seqc_setSpread()) */
static void seqc_catchUp(void)
{
	if (!seqc_ahead.wait)
		return;
	seqc_ahead.wait = false;
	seqc_gen.bpm = seqc_ahead.bpm;
	seqc_generateEarly(seqc_ahead.pattern, seqc_ahead.grid, seqc_ahead.tick);
	seqc_queueMerge();
}
//------------------------------------------------------------------------------
/** the master step boundary at tick (seq_core.h, "Processing order") */
static void seqc_boundary(seqc_tick_t tick)
{
	seqc.pos = seqc_t2d(tick);
	uint8_t longest;
	if (!seqc_advanceCounters(tick, &longest))
		return;
	seqc_gen.bpm = seqc_tempoNow();
	const uint32_t n = (uint32_t)seqc.absStep;
	const uint8_t pattern = seqc.host.activePattern(seqc.host.ctx);
	const uint8_t grid = (uint8_t)(~seqc_trk.own & SEQC_ALL_TRACKS);	/* the tracks this boundary steps */

	seqc_trk.master = longest < SEQC_NUM_TRACKS ? longest : seqc_longestTrack(pattern);
	seqc_gen.shuffle = seqc.host.shuffle(seqc.host.ctx);
	seqc_gen.swing = seqc_swingTicks(seqc_gen.shuffle);
	seqc_scatBoundary(n, pattern);
	seqc_kickBoundary(n, pattern);
	seqc.host.stepBoundary(seqc.host.ctx, n);
	seqc_readTempos(pattern, grid, tick);
	seqc_queueRolls(pattern, grid, tick);
	seqc_generateLate(pattern, grid, tick);
	if (seqc_ahead.spread != 0 && seqc_canWait(pattern))
	{	//LICHOMAT v0.13: the next 16th's early parts in a call to come (seqc_setSpread())
		seqc_ahead.wait = true;
		seqc_ahead.pattern = pattern;
		seqc_ahead.grid = grid;
		seqc_ahead.tick = tick;
		/* the next step's first hit is at least an eighth of the step after this one (seqc_offset()):
		 * the steps of a faster track that leaves the master grid here are the short ones */
		uint32_t first = SEQC_TICKS_PER_STEP / 8u;
		for (uint8_t left = (uint8_t)(grid & seqc_trk.own), t = 0; left != 0; left >>= 1, t++)
			if ((left & 1u) && seqc_trk.len[t] / 8u < first)
				first = seqc_trk.len[t] / 8u;
		seqc_ahead.first = tick + first;
		seqc_ahead.at = seqc.itemTime + seqc_ahead.spread;
		seqc_ahead.bpm = seqc_gen.bpm;
	}
	else
		seqc_generateEarly(pattern, grid, tick);
	seqc_queueMerge();			/* the boundary's events join the queue together */
}
//------------------------------------------------------------------------------
/** v0.2: the boundary of track t on its own grid at tick: its next step begins */
static void seqc_trackBoundary(uint8_t t, seqc_tick_t tick)
{
	seqc.pos = seqc_t2d(tick);
	seqc_gen.bpm = seqc_tempoNow();
	const uint8_t pattern = seqc.host.activePattern(seqc.host.ctx);
	const int8_t index = seqc_nextIndex(seqc_trk.index[t], seqc_trackLength(pattern, t));
	const bool first = seqc_trk.index[t] < 0;
	if (!first && index == 0)
		seqc_trk.loop[t]++;
	seqc_trk.index[t] = index;
	seqc_trk.abs[t]++;
	seqc_trk.serial++;
	if (seqc.host.trackStep != NULL)
		seqc.host.trackStep(seqc.host.ctx, t);
	const TrackGroove g = seqc_groove(pattern, t);
	const uint16_t len = seqc_stepTicks(&g);
	seqc_trk.len[t] = len;
	if (len == SEQC_TICKS_PER_STEP)
	{
		/* x1 again: this step lasts until the next master boundary, which steps the track */
		seqc_trk.own &= (uint8_t)~SEQC_BIT(t);
		seqc_trk.next[t] = seqc_nextMultiple((double)tick, SEQC_TICKS_PER_STEP);
	}
	else
		seqc_trk.next[t] = tick + len;
	const uint32_t abs = (uint32_t)seqc_trk.abs[t];
	seqc_queueRoll(t, pattern, tick);
	if (!seqc_skipLate(t, abs, pattern, (uint8_t)index))
	{
		const seqc_place_t pl = seqc_place(tick, tick, len, seqc_trk.loop[t], first);
		seqc_generate(t, abs, pattern, (uint8_t)index, false, &pl, NULL);
	}
	seqc_trackEarly(t, pattern, seqc_trk.next[t], tick);
	seqc_queueMerge();
}

//------------------------------------------------------------------------------
// Tempo estimate (slave modes)
//------------------------------------------------------------------------------
/** the tempo estimate from bpm, clamped (N9) */
static void seqc_setSlaveBpm(double bpm)
{
	if (bpm < SEQC_SLAVE_BPM_MIN)
		bpm = SEQC_SLAVE_BPM_MIN;
	if (bpm > SEQC_SLAVE_BPM_MAX)
		bpm = SEQC_SLAVE_BPM_MAX;
	seqc_sl.bpm = bpm;
	seqc_sl.ticksPerCycle = seqc_ticksPerCycle(bpm);
	seqc_sl.cyclesPerTick = 1.0 / seqc_sl.ticksPerCycle;
}
//------------------------------------------------------------------------------
/*
 * The estimate (N9, N16, N21) is a least-squares fit of the clock stamps against
 * the clock count. Its slope is the clock period.
 * - Transfers: USB stamps the clocks of one transfer once, when the transfer is
 *   in, so they share the stamp of the last of them. The clocks with one stamp
 *   form a transfer, which is one point of the fit, at its last clock. It is
 *   evaluated once it is complete: at the next clock with a later stamp, at any
 *   other sync event, or at the next seqc_process(). seq_tick() drains the
 *   queues until they are empty, reading the time again before every pop, and
 *   passes the time of the last pop to seqc_process(); the USB interrupt queues
 *   all the clocks of a transfer before seq_tick() can run. So every clock
 *   stamped up to that time is in before the transfer is evaluated.
 * - Bursts: a MIDI clock less than SEQC_TEMPO_JOIN_MS after the newest stamp
 *   of the last transfer joins it, and the transfer takes the later stamp. A
 *   DIN interface that forwards a late buffer sends its clocks back to back,
 *   0.32 ms apart, so each reaches its own seq_tick(): the head of the burst,
 *   late, is evaluated alone. Tested, it is left out as an outlier; in the
 *   first points, which are not tested, it goes into the fit. Either way the
 *   next clock takes the fit back to before it (a copy kept for that) and
 *   joins the transfer; an outlier is uncounted. Joining only outliers would
 *   leave an untested head in, as a step of size - 1 clocks for 4 beats, and
 *   joining only untested points would treat the clocks of one audio buffer
 *   differently in the first points and later, which tilts the line. Until
 *   the next clock comes the estimate includes the head alone, for less than
 *   SEQC_TEMPO_JOIN_MS. 2 ms takes in USB transfers in consecutive 1 ms frames
 *   and a few MIDI bytes between two clocks, and is a quarter of a clock at
 *   SEQC_SLAVE_BPM_MAX. A head that completed a tempo jump is taken back too:
 *   the restart is undone (the ring has room for its points beside the fit
 *   before it) and done again, or not, with the whole burst, so a host stall
 *   with a catch-up burst is no tempo jump. A transfer followed by another sync
 *   event takes no more clocks.
 * - Windows: the points of the last SEQC_TEMPO_WINDOW clocks (short) and of the
 *   last SEQC_TEMPO_LONG_WINDOW clocks (long; the 4PPQ values for the jack at
 *   4 PPQ), and at most SEQC_TEMPO_SPAN_S. The estimate is the slope of the long
 *   window. If the short window's slope differs from it by more than the steps
 *   of the stamps explain, the tempo is changing: the long window drops its older
 *   points and becomes the short one.
 * - Steps: how far a point's interval is from the slope; their amplitude is a
 *   decaying peak. Stamps quantized to audio buffers move in steps of up to one
 *   buffer, a clock in exact stamps only by its jitter.
 * - Outliers, MIDI: a point further from the long window's line than the band
 *   is left out. The band is SEQC_TEMPO_OUTLIER_PCT of the slope, and at least
 *   SEQC_TEMPO_BAND_STEP step amplitudes, so the steps of USB stamps stay in;
 *   a lasting step is a step of the stamps, and the line takes it in. An
 *   outlier whose next point is back near the line was a glitch: its step is
 *   forgotten.
 * - Outliers, clock in jack: the stamps are exact, so a step of the stamps can
 *   only be a lost or an extra pulse. The test is on the interval: one more
 *   than SEQC_TEMPO_OUTLIER_PCT off the slope is left out, and the line goes on
 *   from its point as if the interval had had the slope (N9).
 * - The points of the first half short window are taken without the test.
 * - A tempo jump (N16): SEQC_TEMPO_RESTART outliers in a row on the same side
 *   restart the fit from them alone, as after a dropout: the first of them is
 *   the first point. The interval into it may straddle the change, so it is
 *   not used. The step amplitude stays: it belongs to the stamps, not to the
 *   tempo.
 * - Spurious clocks (E1.19): the fit has its own count, which leaves them out
 *   (extraClocks); the position counts them. MIDI: a row of early outliers
 *   that one spurious clock explains is taken in instead of restarting the fit
 *   (seqc_fitExtraClock()). The jack: a double trigger is merged at the pulse
 *   after it (seqc_fitDoubleTrigger()), and the merge undone at the next pulse
 *   if that one shows a tempo jump (seqc_fitUndoMerge()).
 */
/** true for the jack at 4 PPQ, whose clock is a step */
static bool seqc_jack4(void)
{
	return seqc.mode == SEQC_SYNC_ANALOG && seqc_sl.ppq != 24;
}
//------------------------------------------------------------------------------
/** clocks of the short window of the fit */
static uint32_t seqc_shortWindow(void)
{
	return seqc_jack4() ? SEQC_TEMPO_WINDOW_4PPQ : SEQC_TEMPO_WINDOW;
}
//------------------------------------------------------------------------------
/** clocks of the long window of the fit */
static uint32_t seqc_longWindow(void)
{
	return seqc_jack4() ? SEQC_TEMPO_LONG_WINDOW_4PPQ : SEQC_TEMPO_LONG_WINDOW;
}
//------------------------------------------------------------------------------
/** the ring index after i */
static uint8_t seqc_ringNext(uint8_t i)
{
	return i + 1u < SEQC_TEMPO_RING ? (uint8_t)(i + 1u) : 0u;
}
//------------------------------------------------------------------------------
/** the ring index before i */
static uint8_t seqc_ringPrev(uint8_t i)
{
	return i > 0u ? (uint8_t)(i - 1u) : (uint8_t)(SEQC_TEMPO_RING - 1u);
}
//------------------------------------------------------------------------------
/** x of ring point i: clocks from the base point */
static double seqc_ringX(uint8_t i)
{
	return (double)(uint32_t)(seqc_sl.ringClock[i] - seqc_sl.fit.baseClock);
}
//------------------------------------------------------------------------------
/** y of ring point i: cycles from the base point. The window spans less than
 * 2^32 cycles, and no point is stamped before the base (seqc_fitAdd()). */
static double seqc_ringY(uint8_t i)
{
	return (double)(uint32_t)(seqc_sl.ringStamp[i] - (uint32_t)seqc_sl.fit.baseStamp);
}
//------------------------------------------------------------------------------
/** add (w = 1) or remove (w = -1) a point */
static void seqc_sumsAdd(seqc_sums_t *s, double x, double y, double w)
{
	s->n += w;
	s->sx += w * x;
	s->sy += w * y;
	s->sxx += w * x * x;
	s->sxy += w * x * y;
}
//------------------------------------------------------------------------------
/** move the origin of the sums to (dx, dy); exact, as all terms are integers */
static void seqc_sumsShift(seqc_sums_t *s, double dx, double dy)
{
	s->sxy -= dy * s->sx + dx * s->sy - s->n * dx * dy;
	s->sxx -= (2.0 * s->sx - s->n * dx) * dx;
	s->sx -= s->n * dx;
	s->sy -= s->n * dy;
}
//------------------------------------------------------------------------------
/** the fitted slope in cycles per clock; 0 with fewer than two points */
static double seqc_sumsSlope(const seqc_sums_t *s)
{
	if (s->n < 2.0)
		return 0.0;
	const double mx = s->sx / s->n;
	const double sxx = s->sxx - mx * s->sx;
	const double sxy = s->sxy - mx * s->sy;
	return sxx > 0.0 && sxy > 0.0 ? sxy / sxx : 0.0;
}
//------------------------------------------------------------------------------
/** the fitted line at x, with its slope */
static double seqc_sumsAt(const seqc_sums_t *s, double x, double slope)
{
	return (s->sy + slope * (x * s->n - s->sx)) / s->n;
}
//------------------------------------------------------------------------------
/** clocks from the oldest to the newest point of the long window */
static double seqc_fitSpan(void)
{
	const seqc_fit_t *f = &seqc_sl.fit;
	if (f->tailL == f->head)
		return 0.0;
	return seqc_ringX(seqc_ringPrev(f->head));
}
//------------------------------------------------------------------------------
/** the base point becomes the oldest point of the long window */
static void seqc_fitRebase(void)
{
	seqc_fit_t *f = &seqc_sl.fit;
	const double dx = seqc_ringX(f->tailL);
	const double dy = seqc_ringY(f->tailL);
	seqc_sumsShift(&f->lng, dx, dy);
	seqc_sumsShift(&f->sht, dx, dy);
	f->baseClock = seqc_sl.ringClock[f->tailL];
	f->baseStamp += (uint64_t)dy;
}
//------------------------------------------------------------------------------
/** empty both windows */
static void seqc_fitClearWindows(void)
{
	seqc_fit_t *f = &seqc_sl.fit;
	f->tailL = f->head;
	f->tailS = f->head;
	memset(&f->lng, 0, sizeof f->lng);
	memset(&f->sht, 0, sizeof f->sht);
}
//------------------------------------------------------------------------------
/** add point p to the ring and to both windows; the points that leave a window
 * go out of its sums */
static void seqc_fitAdd(seqc_point_t p)
{
	seqc_fit_t *f = &seqc_sl.fit;
	const uint32_t shortW = seqc_shortWindow();
	const uint32_t longW = seqc_longWindow();
	uint64_t span = (uint64_t)seqc.cyclesPerSecond * SEQC_TEMPO_SPAN_S;
	if (span > UINT32_MAX)
		span = UINT32_MAX;	/* the ring keeps 32 bits of each stamp */
	bool moved = false;
	while (f->tailL != f->head)
	{
		/* The oldest point leaves when it is out of the window. It leaves too if
		 * p is stamped before it: a stale MIDI clock, untested in the first
		 * points (a tested one that early is an outlier). The base, the oldest
		 * point, must not be later than p. */
		const uint64_t tail = f->baseStamp + (uint64_t)seqc_ringY(f->tailL);
		if (p.clock - seqc_sl.ringClock[f->tailL] <= longW && p.stamp >= tail && p.stamp - tail <= span)
			break;
		if (f->tailS == f->tailL)
		{
			seqc_sumsAdd(&f->sht, seqc_ringX(f->tailS), seqc_ringY(f->tailS), -1.0);
			f->tailS = seqc_ringNext(f->tailS);
		}
		seqc_sumsAdd(&f->lng, seqc_ringX(f->tailL), seqc_ringY(f->tailL), -1.0);
		f->tailL = seqc_ringNext(f->tailL);
		moved = true;
	}
	while (f->tailS != f->head && p.clock - seqc_sl.ringClock[f->tailS] > shortW)
	{
		seqc_sumsAdd(&f->sht, seqc_ringX(f->tailS), seqc_ringY(f->tailS), -1.0);
		f->tailS = seqc_ringNext(f->tailS);
	}
	if (f->tailL == f->head)
	{
		/* p is the only point: the base */
		seqc_fitClearWindows();
		f->baseClock = p.clock;
		f->baseStamp = p.stamp;
	}
	else
	{
		/* A stale clock in the fit (untested in the first points, or inside a
		 * wide USB band) can be stamped after the oldest point but before the
		 * newest one. It goes in at the newest one's stamp: the ring stays in
		 * stamp order, so a later base (the oldest point) is never after a point
		 * of the window, and seqc_ringY() never wraps. */
		const uint8_t newest = seqc_ringPrev(f->head);
		const uint64_t last = f->baseStamp + (uint64_t)seqc_ringY(newest);
		if (p.stamp < last)
			p.stamp = last;
		if (moved)
			seqc_fitRebase();
	}
	seqc_sl.ringClock[f->head] = p.clock;
	seqc_sl.ringStamp[f->head] = (uint32_t)p.stamp;
	f->head = seqc_ringNext(f->head);
	const double x = (double)(uint32_t)(p.clock - f->baseClock);
	const double y = (double)(p.stamp - f->baseStamp);
	seqc_sumsAdd(&f->lng, x, y, 1.0);
	seqc_sumsAdd(&f->sht, x, y, 1.0);
}
//------------------------------------------------------------------------------
/** take the newest point out of the ring and both windows; not the base point.
 * The points that left a window when it came in stay out. The next point goes
 * into its slot, which the fit before the transfer uses: the slot is kept for a
 * clock that joins the transfer (seqc_tempoClock()). */
static void seqc_fitDropNewest(void)
{
	seqc_fit_t *f = &seqc_sl.fit;
	f->head = seqc_ringPrev(f->head);
	seqc_sl.joinDropped = true;
	seqc_sl.dropSlot = f->head;
	seqc_sl.dropClock = seqc_sl.ringClock[f->head];
	seqc_sl.dropStamp = seqc_sl.ringStamp[f->head];
	seqc_sumsAdd(&f->lng, seqc_ringX(f->head), seqc_ringY(f->head), -1.0);
	seqc_sumsAdd(&f->sht, seqc_ringX(f->head), seqc_ringY(f->head), -1.0);
}
//------------------------------------------------------------------------------
/** the long window becomes the short one when their slopes differ by more than
 * the steps can explain: SEQC_TEMPO_SWITCH_STEP times the largest slope error
 * that steps of the amplitude can give the two windows. The amplitude includes
 * the offset of the newest point, which may be a step the next point confirms.
 * Returns the slope of the long window, or of the short one after a switch. */
static double seqc_fitSwitch(double newestOff)
{
	seqc_fit_t *f = &seqc_sl.fit;
	const double longSlope = seqc_sumsSlope(&f->lng);
	if (f->tailS == f->tailL || f->sht.n < 3.0)
		return longSlope;
	const double step = newestOff > f->step ? newestOff : f->step;
	const double shortSlope = seqc_sumsSlope(&f->sht);
	const double d = shortSlope - longSlope;
	const double allowed = SEQC_TEMPO_SWITCH_STEP * 1.5 * step
			* (1.0 / (double)seqc_shortWindow() + 1.0 / (double)seqc_longWindow());
	if (d <= allowed && -d <= allowed)
		return longSlope;
	f->lng = f->sht;
	f->tailL = f->tailS;
	seqc_fitRebase();
	f->drift = 0.0;		/* the slope changes: the offsets start again */
	f->haveLastOff = false;
	return shortSlope;
}
//------------------------------------------------------------------------------
/** the outlier band for the slope and the step amplitude step:
 * SEQC_TEMPO_OUTLIER_PCT of the slope, and at least SEQC_TEMPO_BAND_STEP step
 * amplitudes */
static double seqc_fitBand(double slope, double step)
{
	const double band = slope * (SEQC_TEMPO_OUTLIER_PCT / 100.0);
	return band < SEQC_TEMPO_BAND_STEP * step ? SEQC_TEMPO_BAND_STEP * step : band;
}
//------------------------------------------------------------------------------
/** MIDI: a row of early outliers that one spurious clock explains (E1.19). The
 * master's clocks after a spurious one are one clock early in the count, so
 * they leave the band in a row; counted one clock earlier, they lie on the line
 * again. The spurious clock is the row's first point (up to about half a clock
 * after a real one) or the newest point of the fit (later), the one of the two
 * further from the line at their common clock. If the row's other points,
 * counted one clock earlier, lie within a quarter of the band of the line, and
 * so does the nearer of those two, the fit counts one clock fewer, takes them
 * in and leaves the spurious clock out, instead of restarting. After a tempo
 * jump the clocks move further off the line at every clock, so they do not all
 * come back that close. The test needs stamps precise to that quarter band: a
 * step amplitude before the row of at most that. Returns true if it took the
 * row in. */
static bool seqc_fitExtraClock(void)
{
	seqc_fit_t *f = &seqc_sl.fit;
	const uint8_t newest = seqc_ringPrev(f->head);
	const double tol = 0.25 * seqc_fitBand(f->slope, f->stepBeforeRow);
	if (f->rowLate || f->stepBeforeRow > tol || f->tailL == newest
			|| f->row[0].clock - 1u != seqc_sl.ringClock[newest])
		return false;
	double r0 = 0.0;
	for (uint8_t i = 0; i < f->rowCount; i++)
	{
		/* signed: a stale MIDI clock may be stamped before the base */
		const double r = (double)(int64_t)(f->row[i].stamp - f->baseStamp)
				- seqc_sumsAt(&f->lng, (double)(uint32_t)(f->row[i].clock - 1u - f->baseClock), f->slope);
		if (i == 0)
			r0 = r < 0.0 ? -r : r;
		else if (r > tol || -r > tol)
			return false;
	}
	const double r = seqc_ringY(newest) - seqc_sumsAt(&f->lng, seqc_ringX(newest), f->slope);
	const double rn = r < 0.0 ? -r : r;
	if (r0 > tol && rn > tol)
		return false;
	uint8_t i = 1;
	if (rn > r0)
	{
		seqc_fitDropNewest();	/* the newest point was the spurious clock */
		i = 0;
	}
	f->extraClocks++;
	for (; i < f->rowCount; i++)
	{
		f->row[i].clock--;
		seqc_fitAdd(f->row[i]);
	}
	f->prev = f->row[f->rowCount - 1u];
	f->rowCount = 0;
	f->step = f->stepBeforeRow * (1.0 - SEQC_TEMPO_STEP_DECAY) * (1.0 - SEQC_TEMPO_STEP_DECAY);
	f->haveLastOff = false;
	f->slope = seqc_fitSwitch(0.0);
	return true;
}
//------------------------------------------------------------------------------
/** the jack: a double trigger (E1.19), a second pulse between two of the
 * master's, from a bouncing contact or a noisy cable. It splits an interval of
 * the slope into two short ones. The first is an outlier if the second pulse
 * came in the first half, the second if it came in the second half; within
 * about the jitter of half a pulse, both or neither may be. So the pulse
 * between the interval into p and the one before it (f->split, tested against
 * f->splitSlope) is left out when:
 * - the two add up to that slope within a sixteenth of its band, and p's is
 *   short against it (the second may have moved the fit's slope);
 * - the interval before them was steady, within a quarter band of the slope.
 * The fit then counts one clock fewer, and p's interval, *dev, becomes the
 * merged one. The jack decides at p, where MIDI decides at the end of a row
 * (seqc_fitExtraClock()), and the first two intervals after a jump to two to
 * three times the tempo (the straddling one and the first new one) can look the
 * same. So the merge is tentative: the fit before it is kept, and the next
 * pulse takes it back if it comes about half the slope after p, or earlier
 * (seqc_fitUndoMerge()).
 * The second pulse is the one of the two that is further from the line at
 * their common clock, as on MIDI (seqc_fitExtraClock()): the pulse between,
 * unless it lay nearer than p, as when p is a contact bounce just after a real
 * pulse. Then p is left out instead, and the fit stays as it was. Returns what
 * it did. */
static seqc_split_t seqc_fitDoubleTrigger(seqc_point_t *p, double *dev, double step)
{
	seqc_fit_t *f = &seqc_sl.fit;
	const double band = seqc_fitBand(f->splitSlope, step);
	const double tol = band / 16.0;
	const double merged = f->split + *dev + f->slope;
	const double second = *dev + f->slope - f->splitSlope;	/* p's interval less the slope of the first */
	const bool leftOut = f->rowCount == 1;	/* the pulse between was an outlier */
	if (merged > tol || -merged > tol || second > 0.0
			|| (!leftOut && f->tailL == seqc_ringPrev(f->head)))
		return SEQC_SPLIT_NONE;
	if (-f->split <= (merged < 0.0 ? -merged : merged))	/* never so if the pulse between was an outlier */
	{
		f->extraClocks++;	/* p was the second pulse */
		seqc.stats.intervalsExcluded++;
		return SEQC_SPLIT_BOUNCE;
	}
	/* for an undo: the fit before the merge, and the ring slot p goes into */
	const uint8_t slot = leftOut ? f->head : seqc_ringPrev(f->head);
	seqc_sl.fitBefore = *f;
	seqc_sl.dropSlot = slot;
	seqc_sl.dropClock = seqc_sl.ringClock[slot];
	seqc_sl.dropStamp = seqc_sl.ringStamp[slot];
	seqc_sl.mergeTentative = true;
	seqc_sl.mergePoint = (seqc_point_t){ p->stamp, p->clock + f->extraClocks };
	seqc_sl.mergeCounted = !leftOut;	/* an outlier was counted already */
	if (leftOut)
		f->phase -= (int64_t)(f->split - 0.5);	/* the phase its interval added (seqc_fitPoint()) */
	else
	{
		seqc_fitDropNewest();	/* it was in the fit, and its offset was no step of the stamps */
		f->haveLastOff = false;
		f->drift = (f->drift - SEQC_TEMPO_DRIFT_GAIN * f->split) / (1.0 - SEQC_TEMPO_DRIFT_GAIN);	/* nor part of the drift */
		seqc.stats.intervalsExcluded++;
	}
	f->extraClocks++;
	p->clock--;
	*dev = merged;
	return SEQC_SPLIT_MERGED;
}
//------------------------------------------------------------------------------
/** the point of a complete transfer goes into the fit, is left out as an
 * outlier, or restarts the fit. On the jack it may complete a double trigger
 * (seqc_fitDoubleTrigger()) if mayMerge. */
static seqc_pointFate_t seqc_fitPoint(seqc_point_t p, bool mayMerge)
{
	seqc_fit_t *f = &seqc_sl.fit;
	const bool jack = seqc.mode == SEQC_SYNC_ANALOG;
	p.clock -= f->extraClocks;	/* the fit's own count */
	const bool tested = f->slope > 0.0 && seqc_fitSpan() >= (double)(seqc_shortWindow() / 2u);
	/* Steps of the stamps. How far an interval is from the slope, less the drift
	 * (the recent mean of that, which a ramp moves slowly), is its offset.
	 * Stamps quantized to buffers, or with jitter, stay near the true times: the
	 * next offset turns back or stops (opposite sign, or under half), and the
	 * offset was a step of the stamps. A tempo change makes the offsets after it
	 * go on to the same side, falling only as the drift follows. */
	double step = f->step * (1.0 - SEQC_TEMPO_STEP_DECAY);
	double dev = 0.0, off = 0.0;
	bool haveDev = false, merged = false;
	if (f->havePrev && f->slope > 0.0)
	{
		/* signed: a MIDI clock may be stamped before the newest point (DIN and
		 * USB clocks at once) */
		dev = (double)(int64_t)(p.stamp - f->prev.stamp) - f->slope * (double)(p.clock - f->prev.clock);
		const seqc_split_t dt = jack && mayMerge && tested && f->split < 0.0
				? seqc_fitDoubleTrigger(&p, &dev, step) : SEQC_SPLIT_NONE;
		if (dt == SEQC_SPLIT_BOUNCE)
			return SEQC_POINT_LEFT_OUT;	/* the fit stays as it was */
		merged = dt == SEQC_SPLIT_MERGED;
		off = dev - f->drift;
		if (f->haveLastOff)
		{
			const double a = off < 0.0 ? -off : off;
			const double b = f->lastOff < 0.0 ? -f->lastOff : f->lastOff;
			if (((off < 0.0) != (f->lastOff < 0.0) || a < 0.5 * b) && b > step)
				step = b;
		}
		haveDev = true;
	}
	f->step = step;
	f->split = 0.0;
	const bool steady = f->steady;	/* a double trigger splits an interval after a steady one */
	f->steady = false;
	if (tested)
	{
		/* MIDI: how far the point is from the long window's line. The jack: how
		 * far its interval, one pulse, is from the slope; its stamps are exact,
		 * so a point that is off the line after a good interval came after a
		 * lost or an extra pulse, and the line goes on from it. */
		double r = dev;
		if (!jack)
		{
			const double x = (double)(uint32_t)(p.clock - f->baseClock);
			/* signed: a stale MIDI clock may be stamped before the base */
			r = (double)(int64_t)(p.stamp - f->baseStamp) - seqc_sumsAt(&f->lng, x, f->slope);
		}
		const double band = seqc_fitBand(f->slope, f->step);
		if (r > band || -r > band)
		{
			const bool late = r > 0.0;
			if (f->rowCount == 0 || late != f->rowLate)
			{
				f->rowCount = 0;
				f->rowLate = late;
				f->rowResidual = r;
				f->stepBeforeRow = f->step;
			}
			f->row[f->rowCount++] = p;
			f->prev = p;
			f->lastOff = off;
			f->haveLastOff = !jack;		/* a jack outlier is no step of the stamps */
			if (f->rowCount < (seqc_jack4() ? SEQC_TEMPO_RESTART_4PPQ : SEQC_TEMPO_RESTART))
			{
				if (jack)	/* left out: the line goes on as if the interval had the slope */
					f->phase += (int64_t)(dev < 0.0 ? dev - 0.5 : dev + 0.5);
				if (jack && !late && f->rowCount == 1 && steady)
				{
					f->split = dev;	/* a short interval may be the first part of a double trigger */
					f->splitSlope = f->slope;
				}
				seqc.stats.intervalsExcluded++;
				return SEQC_POINT_LEFT_OUT;
			}
			if (!jack && seqc_fitExtraClock())
				return SEQC_POINT_USED;
			/* a tempo jump: the fit restarts from the row alone */
			const uint8_t count = f->rowCount;
			seqc_fitClearWindows();
			for (uint8_t i = 0; i < count; i++)
				seqc_fitAdd(f->row[i]);
			f->rowCount = 0;
			f->phase = 0;
			f->drift = 0.0;
			f->haveLastOff = false;
			f->slope = seqc_sumsSlope(&f->lng);
			seqc.stats.tempoRestarts++;
			return SEQC_POINT_RESTARTED;
		}
		f->steady = jack && !merged && r <= 0.25 * band && -r <= 0.25 * band;
		const double rr = f->rowResidual < 0.0 ? -f->rowResidual : f->rowResidual;
		if (f->rowCount > 0 && (r < 0.0 ? -r : r) < 0.5 * rr)
		{
			/* back near the line: the outliers before were a glitch, not a step of
			 * the stamps */
			f->step = f->stepBeforeRow * (1.0 - SEQC_TEMPO_STEP_DECAY) * (1.0 - SEQC_TEMPO_STEP_DECAY);
			haveDev = false;
		}
	}
	if (jack && tested && haveDev && dev < 0.0 && !merged && steady)
	{
		f->split = dev;		/* a short interval may be the first part of a double trigger; a merged one is not */
		f->splitSlope = f->slope;
	}
	f->lastOff = off;
	f->haveLastOff = haveDev;
	if (haveDev)
		f->drift += (dev - f->drift) * SEQC_TEMPO_DRIFT_GAIN;
	f->rowCount = 0;
	seqc_fitAdd((seqc_point_t){ p.stamp - (uint64_t)f->phase, p.clock });
	f->slope = seqc_fitSwitch(haveDev ? (off < 0.0 ? -off : off) : 0.0);
	f->havePrev = true;
	f->prev = p;
	return SEQC_POINT_USED;
}
//------------------------------------------------------------------------------
/** the jack: the pulse p after one that merged a double trigger
 * (seqc_fitDoubleTrigger()). After a double trigger p comes about one slope
 * after that pulse. If it comes more than half a band earlier than that (about
 * half a slope after it, or less), the two short intervals were the start of a
 * tempo jump: the fit and the ring slot that pulse wrote go back to before
 * the merge, intervalsExcluded takes back the merge's own count (so a
 * seqc_resetStats() in between stays a reset), and the pulse goes in again
 * without one. The jump then goes through the fit (N16) as it would
 * have without the merge, one pulse later. */
static void seqc_fitUndoMerge(seqc_point_t p)
{
	if (!seqc_sl.mergeTentative)
		return;
	seqc_sl.mergeTentative = false;
	const seqc_fit_t *b = &seqc_sl.fitBefore;
	const seqc_point_t m = seqc_sl.mergePoint;
	const double d = (double)(int64_t)(p.stamp - m.stamp) - b->splitSlope * (double)(uint32_t)(p.clock - m.clock);
	if (d >= -0.5 * seqc_fitBand(b->splitSlope, b->step))
		return;
	seqc_sl.fit = seqc_sl.fitBefore;
	seqc_sl.ringClock[seqc_sl.dropSlot] = seqc_sl.dropClock;
	seqc_sl.ringStamp[seqc_sl.dropSlot] = seqc_sl.dropStamp;
	if (seqc_sl.mergeCounted && seqc.stats.intervalsExcluded > 0)
		seqc.stats.intervalsExcluded--;
	(void)seqc_fitPoint(m, false);
}
//------------------------------------------------------------------------------
/** forget the fit and the transfer being collected (the last known tempo stays) */
static void seqc_clearEstimate(void)
{
	seqc_fit_t *f = &seqc_sl.fit;
	seqc_fitClearWindows();
	f->havePrev = false;
	f->rowCount = 0;
	f->phase = 0;
	f->step = 0.0;
	f->drift = 0.0;
	f->haveLastOff = false;
	f->slope = 0.0;
	f->split = 0.0;
	f->steady = false;
	f->extraClocks = 0;
	seqc_sl.mergeTentative = false;
	seqc_sl.transferOpen = false;
	seqc_sl.joinable = false;
}
//------------------------------------------------------------------------------
/** the transfer being collected is complete: its point goes into the fit, and
 * the estimate follows the slope. A MIDI transfer stays joinable: the fit before
 * it is kept, see seqc_tempoClock(). */
static void seqc_transferDone(void)
{
	const bool midi = seqc.mode == SEQC_SYNC_MIDI;
	seqc_sl.transferOpen = false;
	if (midi)
	{
		seqc_sl.fitBefore = seqc_sl.fit;
		seqc_sl.joinDropped = false;
	}
	seqc_fitUndoMerge(seqc_sl.transfer);
	const seqc_pointFate_t fate = seqc_fitPoint(seqc_sl.transfer, true);
	seqc_sl.joinable = midi;
	seqc_sl.joinLeftOut = fate == SEQC_POINT_LEFT_OUT;
	seqc_sl.joinRestarted = fate == SEQC_POINT_RESTARTED;
	if (seqc_sl.fit.slope > 0.0)
		seqc_setSlaveBpm(seqc_ticksPerClock() / seqc_sl.fit.slope * (double)seqc.cyclesPerSecond * 60.0
				/ SEQC_TICKS_PER_BEAT);
}
//------------------------------------------------------------------------------
/** true if a clock stamped at stamp belongs to the last transfer: not stamped
 * later than it, or, for MIDI clock, less than SEQC_TEMPO_JOIN_MS later (a
 * burst of clocks forwarded back to back) */
static bool seqc_inTransfer(seqc_time_t stamp)
{
	const seqc_time_t t = seqc_sl.transfer.stamp;
	return stamp <= t || (seqc.mode == SEQC_SYNC_MIDI
			&& stamp - t < (seqc_time_t)seqc.cyclesPerSecond * SEQC_TEMPO_JOIN_MS / 1000u);
}
//------------------------------------------------------------------------------
/** true if a sync event can be one more clock of the last transfer: a clock of
 * the sync mode that seqc_inTransfer() takes. It joins it only while that
 * transfer is open or joinable (seqc_tempoClock()). */
static bool seqc_sameTransfer(seqc_sync_ev_t ev, seqc_time_t stamp)
{
	const bool clock = (ev == SEQC_EV_CLOCK && seqc.mode == SEQC_SYNC_MIDI)
			|| (ev == SEQC_EV_PULSE && seqc.mode == SEQC_SYNC_ANALOG);
	return clock && seqc_inTransfer(stamp);
}
//------------------------------------------------------------------------------
/** the tempo part of a clock (N9, N15, N21). A clock with the stamp of the
 * transfer being collected, or an earlier one, is one more clock of it, and so
 * is a MIDI clock less than SEQC_TEMPO_JOIN_MS after it; any other clock begins
 * the next transfer. Such a clock also joins the last transfer after it was
 * evaluated, while it is joinable (see seqc_transferDone()): the fit then goes
 * back to before that transfer. After a dropout the fit starts again, and the
 * gap is not used. */
static void seqc_tempoClock(seqc_time_t stamp)
{
	if (seqc_sl.haveStamp)
	{
		const seqc_time_t dt = stamp > seqc_sl.lastStamp ? stamp - seqc_sl.lastStamp : 0u;
		if (seqc_sl.droppedOut || dt > seqc_dropoutCycles())
		{
			if (!seqc_sl.droppedOut)
				seqc.stats.dropouts++;
			seqc_clearEstimate();
		}
	}
	seqc_sl.haveStamp = true;
	seqc_sl.lastStamp = stamp;
	seqc_sl.droppedOut = false;

	const uint32_t clock = ++seqc_sl.fitClock;
	if (seqc_sl.joinable && seqc_inTransfer(stamp))
	{
		/* A burst: DIN interfaces forward a late buffer as back-to-back clocks,
		 * 0.32 ms apart, each in its own seq_tick(). The last transfer was its
		 * head: left out as an outlier, in the fit (untested or inside the
		 * band), or the end of a tempo jump that restarted the fit. The fit goes
		 * back to before it (the head wrote only ring slots that the fit before
		 * it does not use, but for the slot of a point it took out, which is
		 * put back), and the transfer takes this clock too. */
		seqc_sl.fit = seqc_sl.fitBefore;
		if (seqc_sl.joinDropped)
		{
			seqc_sl.ringClock[seqc_sl.dropSlot] = seqc_sl.dropClock;
			seqc_sl.ringStamp[seqc_sl.dropSlot] = seqc_sl.dropStamp;
		}
		if (seqc_sl.joinLeftOut && seqc.stats.intervalsExcluded > 0)
			seqc.stats.intervalsExcluded--;
		if (seqc_sl.joinRestarted && seqc.stats.tempoRestarts > 0)
			seqc.stats.tempoRestarts--;
		seqc_sl.transferOpen = true;
	}
	seqc_sl.joinable = false;
	if (seqc_sl.transferOpen)
	{
		/* one more clock of the transfer: seqc_syncEvent() completed it
		 * before this clock otherwise. Its stamp is that of its latest clock. */
		seqc_sl.transfer.clock = clock;
		if (stamp > seqc_sl.transfer.stamp)
			seqc_sl.transfer.stamp = stamp;
		return;
	}
	seqc_sl.transferOpen = true;
	seqc_sl.transfer = (seqc_point_t){ stamp, clock };
}

//------------------------------------------------------------------------------
// Processing
//------------------------------------------------------------------------------
/** the next item of the timeline: its kind, tick and track (note-offs) */
static seqc_item_t seqc_nextItem(seqc_tick_t *tick, uint8_t *track)
{
	/* v0.13: every kind's tick, then the earliest, at equal ticks the lower item; the tracks' in one
	 * loop where a track asks for it. Small: at a 16th this runs from a cache that has lost it */
	seqc_tick_t at[SEQC_ITEM_MIDI_CLOCK + 1];
	for (uint32_t i = SEQC_ITEM_NONE; i <= SEQC_ITEM_MIDI_CLOCK; i++)
		at[i] = SEQC_NO_TICK;
	*track = 0;
	if (seqc.mode == SEQC_SYNC_INTERNAL)
	{
		at[SEQC_ITEM_TEMPO_STEP] = seqc_out.nextTempoStep;
		at[SEQC_ITEM_MIDI_CLOCK] = seqc_out.nextMidiClock;
	}
	if (seqc.state == SEQC_RUNNING && !seqc.startPending)
	{
		at[SEQC_ITEM_BOUNDARY] = (seqc_tick_t)seqc_nextBoundaryStep() * SEQC_TICKS_PER_STEP;
		for (uint8_t t = 0, w = seqc_trk.own; w != 0; t++, w >>= 1)
			if ((w & 1u) && seqc_trk.next[t] < at[SEQC_ITEM_TRACK])
			{
				at[SEQC_ITEM_TRACK] = seqc_trk.next[t];	/* v0.2 */
				*track = t;
			}
		if (seqc_fire.off != 0)
			at[SEQC_ITEM_NOTE_OFF] = seqc_fire.offAt;
		const seqc_event_t *ev = seqc_queueFront();
		if (ev != NULL)
			at[SEQC_ITEM_EVENT] = ev->tick;
		at[SEQC_ITEM_PULSE] = seqc_out.nextPulse;
	}
	uint32_t best = SEQC_ITEM_NONE;
	for (uint32_t i = SEQC_ITEM_NONE + 1; i <= SEQC_ITEM_MIDI_CLOCK; i++)
		if (at[i] < at[best])
			best = i;
	*tick = at[best];
	if (best == SEQC_ITEM_NOTE_OFF)
		*track = seqc_fire.offTrack;
	return (seqc_item_t)best;
}
//------------------------------------------------------------------------------
/** The last tick that counts as due at target, the timeline at the call.
 * Rounding can leave the target a few ULPs short of the tick of an item that is
 * due at the call, a step boundary whose ideal time is the time of the call for
 * example; that tick still counts as due. The tolerance, 1e-12 x (1 + |target|)
 * ticks, is far above the rounding of a double. */
static inline double seqc_dueLimit(double target)
{
	return target + 1e-12 * (1.0 + (target > 0.0 ? target : -target));
}
//------------------------------------------------------------------------------
/** v0.5: how seqc_runTo() times its items for seqc_itemTime() (spec S7) */
typedef enum
{
	SEQC_TIMING_INTERNAL = 0,	/**< the internal timeline: seqc_internalTime(tick) */
	SEQC_TIMING_SLAVE,		/**< the interpolation from the last clock */
	SEQC_TIMING_CLOCK,		/**< a clock's jump: the clock's stamp */
} seqc_timing_t;

/** the time an item at tick was due, at most limit (the call's time, the dropout limit,
 * or the stamp of the clock that jumps past it) */
static seqc_time_t seqc_dueTime(seqc_timing_t how, seqc_tick_t tick, seqc_time_t limit)
{
	seqc_time_t t = limit;
	if (how == SEQC_TIMING_INTERNAL)
		t = seqc_internalTime(tick);
	else if (how == SEQC_TIMING_SLAVE)
	{
		const double cycles = (seqc_t2d(tick) - seqc_sl.lastClockPos) * seqc_sl.cyclesPerTick;
		t = seqc_sl.lastClockTime + (cycles > 0.0 ? seqc_d2u(cycles) : 0u);
	}
	return t < limit ? t : limit;
}
//------------------------------------------------------------------------------
/** handle every item due at or before target, earliest first (spec 6.3); v0.5: each
 * item's due time for seqc_itemTime(), as how says, at most limit */
static void seqc_runTo(double target, seqc_timing_t how, seqc_time_t limit)
{
	const seqc_tick_t last = seqc_floor(seqc_dueLimit(target));	/* v0.13: a whole tick is due up to it */
	seqc_tick_t timed = SEQC_NO_TICK;	/* v0.13: the items of a 16th share a tick and its time */
	for (;;)
	{
		seqc_tick_t tick;
		uint8_t track;
		const seqc_item_t item = seqc_nextItem(&tick, &track);
		const bool due = item != SEQC_ITEM_NONE && tick <= last;
		if (seqc_ahead.wait && (last >= seqc_ahead.first || (due && (tick > seqc_ahead.tick || item == SEQC_ITEM_TRACK))))
		{	/* v0.13: the early parts that wait come first: they may have an event that is due, or one before this item */
			seqc_catchUp();
			continue;
		}
		if (!due)
			break;
		if (tick != timed)
			seqc.itemTime = seqc_dueTime(how, tick, limit);
		timed = tick;
		switch (item)
		{
		case SEQC_ITEM_TEMPO_STEP:
			if (seqc.state == SEQC_RUNNING)
				seqc.pos = seqc_t2d(tick);
			seqc_out.nextTempoStep += SEQC_TICKS_PER_STEP;
			seqc.host.tempoStep(seqc.host.ctx);
			break;
		case SEQC_ITEM_BOUNDARY:
			seqc_boundary(tick);
			break;
		case SEQC_ITEM_TRACK:
			seqc_trackBoundary(track, tick);
			break;
		/* v0.13: the note-offs and the hits of one tick in a row: at that tick nothing of a lower
		 * order is left, and none of them adds to it */
		case SEQC_ITEM_NOTE_OFF:
			do
				seqc_noteOffDue(seqc_fire.offTrack);
			while (seqc_fire.offAt == tick);
			break;
		case SEQC_ITEM_EVENT:
		{
			const seqc_event_t *ev;
			do
				seqc_fireNext();
			while ((ev = seqc_queueFront()) != NULL && ev->tick == tick);
			break;
		}
		case SEQC_ITEM_PULSE:
			seqc.pos = seqc_t2d(tick);
			seqc_out.nextPulse += SEQC_TICKS_PER_PULSE;
			seqc.host.clockOutPulse(seqc.host.ctx,
					(uint8_t)((tick % SEQC_TICKS_PER_STEP) / SEQC_TICKS_PER_PULSE));
			break;
		case SEQC_ITEM_MIDI_CLOCK:
			if (seqc.state == SEQC_RUNNING)
				seqc.pos = seqc_t2d(tick);
			seqc_out.nextMidiClock += SEQC_TICKS_PER_MIDI_CLOCK;
			seqc.host.midiClockOut(seqc.host.ctx);
			break;
		default:
			return;
		}
	}
	if (seqc.state == SEQC_RUNNING && target > seqc.pos)
		seqc.pos = target;
}
//------------------------------------------------------------------------------
/** internal sync: a pending start begins here, then the timeline runs to now */
static void seqc_runInternal(void)
{
	if (seqc.startPending)
	{
		/* step 0 now; the MIDI clock out and the tempo steps are re-phased (N8) */
		seqc.startPending = false;
		seqc.anchorTime = seqc.now;
		seqc.anchorTick = 0.0;
		seqc.pos = 0.0;
		seqc_out.nextMidiClock = 0;
		seqc_out.nextTempoStep = 0;
		seqc_out.nextPulse = 0;
	}
	seqc_runTo(seqc_internalTick(seqc.now), SEQC_TIMING_INTERNAL, seqc.now);
}
//------------------------------------------------------------------------------
/** slave modes: while running, the position follows the interpolation (N9).
 * After the dropout time (N15) without a clock it holds, the estimate is
 * cleared and the pending note-offs are sent (N17). */
static void seqc_runSlave(void)
{
	if (seqc.state != SEQC_RUNNING)
		return;
	const seqc_time_t limit = seqc_sl.lastClockTime + seqc_dropoutCycles();
	if (!seqc_sl.droppedOut && seqc.now > limit)
	{
		seqc_runTo(seqc_slaveTarget(limit), SEQC_TIMING_SLAVE, limit);
		seqc_sl.droppedOut = true;
		seqc_clearEstimate();
		seqc.stats.dropouts++;
		seqc_flushNoteOffs();
		return;
	}
	seqc_runTo(seqc_slaveTarget(seqc.now), SEQC_TIMING_SLAVE, seqc.now);
}
//------------------------------------------------------------------------------
/** move the core's time to t (never back) and handle everything due up to it */
static void seqc_advance(seqc_time_t t)
{
	if (!seqc.haveTime)
	{
		/* the first time: the internal timeline starts here */
		seqc.haveTime = true;
		seqc.now = t;
		seqc.anchorTime = t;
		seqc_sl.lastClockTime = t;
	}
	else if (t > seqc.now)
		seqc.now = t;
	seqc.itemTime = seqc.now;	/* v0.5: a callback before the first item */
	if (seqc.mode == SEQC_SYNC_INTERNAL)
		seqc_runInternal();
	else
		seqc_runSlave();
	if (seqc_ahead.wait && seqc.now >= seqc_ahead.at)
		seqc_catchUp();
}
//------------------------------------------------------------------------------
/** slave modes: the time at which the next item falls due, capped at the clamp
 * time and the dropout timeout (N10) */
static seqc_time_t seqc_slaveDue(seqc_item_t item, seqc_tick_t tick)
{
	if (seqc.state != SEQC_RUNNING || seqc_sl.droppedOut)
		return SEQC_NEVER;
	seqc_time_t due = seqc_sl.lastClockTime + seqc_dropoutCycles();
	double until = seqc_sl.lastClockPos + seqc_ticksPerClock();
	if (item != SEQC_ITEM_NONE && seqc_t2d(tick) < until)
		until = seqc_t2d(tick);
	if (until > seqc.pos)
	{
		const double cycles = (until - seqc_sl.lastClockPos) * seqc_sl.cyclesPerTick;
		const seqc_time_t t = seqc_sl.lastClockTime + (cycles > 0.0 ? seqc_d2u(cycles) : 0u);
		if (t < due)
			due = t;
	}
	return due;
}
//------------------------------------------------------------------------------
/** work out nextDue (N10). While a transfer is being collected, the next
 * seqc_process() evaluates it (N21). */
static void seqc_schedule(void)
{
	if (!seqc.haveTime || seqc.startPending || seqc_sl.transferOpen)
	{
		seqc.nextDue = 0;
		return;
	}
	seqc_tick_t tick;
	uint8_t track;
	seqc_item_t item = seqc_nextItem(&tick, &track);
	if (seqc_ahead.wait && (item == SEQC_ITEM_NONE || tick > seqc_ahead.first))
	{	/* v0.13: the early parts that wait may have an event there */
		item = SEQC_ITEM_EVENT;
		tick = seqc_ahead.first;
	}
	if (seqc.mode != SEQC_SYNC_INTERNAL)
		seqc.nextDue = seqc_slaveDue(item, tick);
	else if (item == SEQC_ITEM_NONE)
		seqc.nextDue = SEQC_NEVER;
	else
		seqc.nextDue = seqc_internalTime(tick);
	if (seqc_ahead.wait && seqc_ahead.at < seqc.nextDue)
		seqc.nextDue = seqc_ahead.at;		/* v0.13 */
}

//------------------------------------------------------------------------------
// Slave clocks
//------------------------------------------------------------------------------
/** a MIDI clock or a jack pulse in its sync mode (seq_core.h, "Slave position") */
static void seqc_slaveClock(seqc_time_t stamp)
{
	if (seqc.state == SEQC_ARMED && seqc_sl.arm == SEQC_ARM_NEXT_CLOCK)
	{
		/* a Start or Continue resumes with this clock: the count takes the step
		 * phase of the position the clock reaches, as the master's song
		 * position does, so that tempoStep() and a later local start follow
		 * the steps that play (a Start and a song position give 0 anyway) */
		const double p = seqc_sl.lastClockPos + seqc_ticksPerClock();
		const seqc_tick_t k = seqc_floor(p / seqc_ticksPerClock());
		const seqc_tick_t cps = (seqc_tick_t)seqc_clocksPerStep();
		seqc_sl.clockCount = (uint32_t)(((k % cps) + cps) % cps);
	}
	const bool stepClock = seqc_sl.clockCount % seqc_clocksPerStep() == 0;

	seqc_sl.clockCount++;
	seqc_tempoClock(stamp);
	if (seqc.state == SEQC_ARMED && (stepClock || seqc_sl.arm == SEQC_ARM_NEXT_CLOCK))
	{
		seqc.state = SEQC_RUNNING;
		seqc.host.transport(seqc.host.ctx, seqc.atStart ? SEQC_TRANSPORT_START : SEQC_TRANSPORT_CONTINUE);
	}
	if (stepClock)
		seqc.host.tempoStep(seqc.host.ctx);
	if (seqc.state == SEQC_RUNNING)
	{
		/* the position jumps to the clock, and everything due on the way is handled */
		seqc_sl.lastClockPos += seqc_ticksPerClock();
		seqc_sl.lastClockTime = stamp;
		seqc_runTo(seqc_sl.lastClockPos, SEQC_TIMING_CLOCK, stamp);
	}
}
//------------------------------------------------------------------------------
/** MIDI Start, or the clock jack reset input: stop, rewind and reset the count */
static void seqc_syncReset(void)
{
	if (seqc.state != SEQC_STOPPED)
		seqc_stopTransport();
	seqc_rewindTransport();
	seqc_sl.clockCount = 0;
}

//------------------------------------------------------------------------------
// Interface
//------------------------------------------------------------------------------
/** Start of a seqc_ call that changes the state. A call from inside a callback
 * is ignored and counted (seq_core.h, "Execution context"). */
static bool seqc_enter(void)
{
	if (seqc.busy)
	{
		seqc.stats.reentries++;
		return false;
	}
	seqc.busy = true;
	seqc.nextDue = 0;	/* so that a nested seqc_process() reaches seqc_enter() */
	return true;
}
//------------------------------------------------------------------------------
/** v0.13: the same for a call that is not about time passing: the early parts that wait are generated
 * before it changes anything (seqc_setSpread()) */
static bool seqc_enterNow(void)
{
	if (!seqc_enter())
		return false;
	seqc_catchUp();
	return true;
}
//------------------------------------------------------------------------------
/** end of such a call: the choked events leave the queue (seqc_queueChoke()) */
static void seqc_leave(void)
{
	seqc_queueCompact();
	seqc_schedule();
	seqc.busy = false;
}
//------------------------------------------------------------------------------
void seqc_init(const seqc_host_t *host, uint32_t cyclesPerSecond)
{
	if (seqc.busy)
	{
		seqc.stats.reentries++;	/* from a callback: ignored (N13.9) */
		return;
	}
	memset(&seqc, 0, sizeof seqc);
	memset(&seqc_trk, 0, sizeof seqc_trk);
	memset(&seqc_gen, 0, sizeof seqc_gen);
	memset(&seqc_queue, 0, sizeof seqc_queue);
	memset(&seqc_stage, 0, sizeof seqc_stage);
	memset(&seqc_fire, 0, sizeof seqc_fire);
	memset(&seqc_out, 0, sizeof seqc_out);
	memset(&seqc_skip, 0, sizeof seqc_skip);
	memset(&seqc_sl, 0, sizeof seqc_sl);
	memset(&seqc_scat, 0, sizeof seqc_scat);	/* v0.11 */
	memset(&seqc_rollRamp, 0, sizeof seqc_rollRamp);
	memset(&seqc_ahead, 0, sizeof seqc_ahead);	/* v0.13 */
	memset(&seqc_view, 0, sizeof seqc_view);
	seqc_fire.offAt = SEQC_NO_TICK;
	memset(&seqc_kick, 0, sizeof seqc_kick);	/* v0.13 */

	seqc.host = *host;
	seqc.cyclesPerSecond = cyclesPerSecond != 0 ? cyclesPerSecond : SEQC_CPU_HZ;
	seqc.mode = SEQC_SYNC_INTERNAL;
	seqc.masterBpm = SEQC_DEFAULT_BPM;
	seqc.ticksPerCycle = seqc_ticksPerCycle(seqc.masterBpm);
	seqc.cyclesPerTick = 1.0 / seqc.ticksPerCycle;
	seqc.state = SEQC_STOPPED;
	seqc.atStart = true;
	seqc.absStep = -1;
	seqc_resetTracks();
	seqc_sl.ppq = 4;
	seqc_setSlaveBpm(seqc.masterBpm);
}
//------------------------------------------------------------------------------
void seqc_setSpread(uint32_t cycles)
{
	if (!seqc_enterNow())
		return;
	seqc_ahead.spread = cycles;
	seqc_leave();
}
//------------------------------------------------------------------------------
void seqc_setSyncMode(seqc_sync_t mode)
{
	if (!seqc_enterNow())
		return;
	if (mode != seqc.mode && (mode == SEQC_SYNC_INTERNAL || mode == SEQC_SYNC_ANALOG || mode == SEQC_SYNC_MIDI))
	{
		const bool pendingStart = seqc.startPending;
		seqc.pos = seqc_positionAt(seqc.now);
		seqc.startPending = false;
		seqc.mode = mode;
		seqc_clearEstimate();
		seqc_sl.clockCount = 0;
		seqc_sl.haveStamp = false;
		seqc_sl.droppedOut = false;
		seqc_setSlaveBpm(seqc.masterBpm);
		seqc_placeWaitingPosition();
		if (mode == SEQC_SYNC_INTERNAL)
		{
			/* the position continues at the master tempo; an armed transport starts */
			seqc.anchorTime = seqc.now;
			seqc.anchorTick = seqc.pos;
			seqc_out.nextMidiClock = seqc_nextMultiple(seqc.pos, SEQC_TICKS_PER_MIDI_CLOCK);
			seqc_out.nextTempoStep = seqc_nextMultiple(seqc.pos, SEQC_TICKS_PER_STEP);
			if (seqc.state == SEQC_ARMED)
			{
				if (seqc_trk.seeked)
				{
					/* at the located step (seqc_placeWaitingPosition()): its
					 * MIDI clock and tempo step go out with it, as a start
					 * re-phases them to step 0 (N8) */
					seqc_out.nextMidiClock = (seqc_tick_t)seqc.absStep * SEQC_TICKS_PER_STEP;
					seqc_out.nextTempoStep = seqc_out.nextMidiClock;
				}
				seqc.state = SEQC_RUNNING;
				seqc.startPending = seqc.atStart;
				seqc.host.transport(seqc.host.ctx, seqc.atStart ? SEQC_TRANSPORT_START : SEQC_TRANSPORT_CONTINUE);
			}
		}
		else
		{
			/* the next clock adds one clock to the position */
			seqc_sl.lastClockPos = seqc.pos;
			seqc_sl.lastClockTime = seqc.now;
			/* an internal start that has not begun is a local start of a slave:
			 * its START was reported, so it stops (STOP) and is armed until the
			 * clock that begins a step, which reports START again */
			if (pendingStart)
			{
				seqc_stopTransport();
				seqc_arm(SEQC_ARM_STEP_CLOCK);
			}
		}
	}
	seqc_leave();
}
//------------------------------------------------------------------------------
void seqc_setTempo(float bpm)
{
	if (!seqc_enterNow())
		return;
	double b = bpm;
	if (b < SEQC_MASTER_BPM_MIN)
		b = SEQC_MASTER_BPM_MIN;
	if (b > SEQC_MASTER_BPM_MAX)
		b = SEQC_MASTER_BPM_MAX;
	if (seqc.haveTime)
	{
		/* re-anchor, so that the timeline and the position stay continuous */
		seqc.anchorTick = seqc_internalTick(seqc.now);
		seqc.anchorTime = seqc.now;
	}
	if (seqc.mode != SEQC_SYNC_INTERNAL)
		seqc.pos = seqc_positionAt(seqc.now);	/* the slave rate may change: keep the position reached */
	seqc.masterBpm = b;
	seqc.ticksPerCycle = seqc_ticksPerCycle(b);
	seqc.cyclesPerTick = 1.0 / seqc.ticksPerCycle;
	if (seqc_sl.fit.slope <= 0.0)
		seqc_setSlaveBpm(b);	/* the first estimate while nothing is measured */
	seqc_leave();
}
//------------------------------------------------------------------------------
void seqc_setAnalogPpq(uint8_t ppq)
{
	if (!seqc_enterNow())
		return;
	if (seqc.mode == SEQC_SYNC_ANALOG)
		seqc.pos = seqc_positionAt(seqc.now);	/* the clamp may shrink: keep the position reached */
	seqc_sl.ppq = ppq == 24 ? 24 : 4;
	if (seqc.mode == SEQC_SYNC_ANALOG)
	{
		/* only the jack's count and estimate depend on the PPQ; in the other
		 * modes it is kept, and the switch to analog sync clears both */
		seqc_clearEstimate();
		seqc_sl.clockCount = 0;
		seqc_sl.haveStamp = false;
		seqc_placeWaitingPosition();
	}
	seqc_leave();
}
//------------------------------------------------------------------------------
void seqc_start(void)
{
	if (!seqc_enterNow())
		return;
	if (seqc.state == SEQC_STOPPED)
		seqc_localStart();
	seqc_leave();
}
//------------------------------------------------------------------------------
void seqc_stop(void)
{
	if (!seqc_enterNow())
		return;
	if (seqc.state != SEQC_STOPPED)
	{
		seqc.pos = seqc_positionAt(seqc.now);
		seqc_stopTransport();
	}
	seqc_leave();
}
//------------------------------------------------------------------------------
void seqc_rewind(void)
{
	if (!seqc_enterNow())
		return;
	if (seqc.state != SEQC_RUNNING)
		seqc_rewindTransport();
	seqc_leave();
}
//------------------------------------------------------------------------------
void seqc_syncEvent(seqc_sync_ev_t ev, seqc_time_t stamp)
{
	if (!seqc_enter())
		return;
	if (!seqc_sameTransfer(ev, stamp))
	{
		if (seqc_sl.transferOpen)
			seqc_transferDone();	/* the transfer being collected is complete (N21) */
		seqc_sl.joinable = false;	/* and the last one takes no more clocks */
	}
	seqc_advance(stamp);
	if (ev != SEQC_EV_CLOCK && ev != SEQC_EV_PULSE)
		seqc_catchUp();		/* v0.13: before a change of the transport */

	const bool midi = seqc.mode == SEQC_SYNC_MIDI;
	const bool analog = seqc.mode == SEQC_SYNC_ANALOG;
	bool used = false;
	switch (ev)
	{
	case SEQC_EV_CLOCK:
	case SEQC_EV_PULSE:
		used = ev == SEQC_EV_CLOCK ? midi : analog;
		if (used)
			seqc_slaveClock(stamp);
		break;
	case SEQC_EV_START:
		used = midi || analog;
		if (used)
		{
			seqc_syncReset();
			seqc_arm(SEQC_ARM_NEXT_CLOCK);
		}
		break;
	case SEQC_EV_CONTINUE:
		used = (midi || analog) && seqc.state == SEQC_STOPPED;
		if (used)
			seqc_arm(SEQC_ARM_NEXT_CLOCK);
		break;
	case SEQC_EV_STOP:
		used = (midi || analog) && seqc.state != SEQC_STOPPED;
		if (used)
		{
			seqc.pos = seqc_positionAt(seqc.now);
			seqc_stopTransport();
		}
		break;
	case SEQC_EV_RESET_ON:
		used = analog;
		if (used)
			seqc_syncReset();
		break;
	case SEQC_EV_RESET_OFF:
		used = analog && seqc.state == SEQC_STOPPED;
		if (used)
			seqc_localStart();
		break;
	default:
		break;
	}
	if (!used)
		seqc.stats.syncIgnored++;
	seqc_leave();
}
//------------------------------------------------------------------------------
void seqc_songPosition(uint16_t sixteenths)
{
	if (!seqc_enterNow())
		return;
	if (seqc.mode == SEQC_SYNC_INTERNAL || seqc.state == SEQC_RUNNING)
		seqc.stats.syncIgnored++;
	else
		seqc_seek(sixteenths);
	seqc_leave();
}
//------------------------------------------------------------------------------
bool seqc_idle(seqc_time_t now)
{
	if (now >= seqc.nextDue)
		return false;
	/* N10: nothing is due; the time is kept for the queries */
	if (now > seqc.now)
		seqc.now = now;
	return true;
}
//------------------------------------------------------------------------------
void seqc_process(seqc_time_t now)
{
	if (seqc_idle(now))
		return;
	if (!seqc_enter())
		return;
	if (seqc_sl.transferOpen)
		seqc_transferDone();	/* seq_tick() drains every clock stamped up to now first (N21) */
	seqc_advance(now);
	seqc_leave();
}
//------------------------------------------------------------------------------
void seqc_skipOnce(uint8_t track, uint8_t step)
{
	if (seqc.state == SEQC_STOPPED || track >= SEQC_NUM_TRACKS || step >= SEQC_NUM_STEPS)
		return;
	seqc_catchUp();			/* v0.13: the hits to take back may still wait */
	const uint8_t pattern = seqc.host.activePattern(seqc.host.ctx);
	/* the track's next occurrence: on the master grid the next master boundary's (also
	 * after a song position), on its own grid its own next (v0.2) */
	const uint32_t n = (uint32_t)(seqc_trk.abs[track] +
			((seqc_trackOnMasterGrid(track) && seqc_trk.seeked) ? 0 : 1));
	seqc_skip_t *m = &seqc_skip[track];	/* N18.1: only this track's marker */

	m->valid = true;
	m->pattern = pattern;
	m->step = step;
	m->absStep = n;
	seqc_queueRemoveStep(track, n, pattern, step);
}
//------------------------------------------------------------------------------
void seqc_setFill(bool on)
{
	if (!seqc_enterNow())
		return;
	seqc_gen.fill = on;
	seqc_leave();
}
//------------------------------------------------------------------------------
void seqc_setScatter(const uint8_t amount[SEQC_SCAT_KNOBS])
{
	if (!seqc_enterNow())
		return;
	for (uint8_t i = 0; i < SEQC_SCAT_KNOBS; i++)
		seqc_scat.amount[i] = (amount[i] > 127u) ? 127u : amount[i];
	seqc_leave();
}
//------------------------------------------------------------------------------
void seqc_landHold(void)
{
	if (!seqc_enterNow())
		return;
	const uint32_t next = (uint32_t)(seqc.absStep + 1);
	seqc_scat.from = next + ((4u - (next + seqc_scat.phase) % 4u) % 4u);
	seqc_scat.tight = 1;
	seqc_scat.land = SEQC_LAND_HELD;
	seqc_leave();
}
//------------------------------------------------------------------------------
void seqc_landAt(uint32_t absStep, uint8_t hole)
{
	if (!seqc_enterNow())
		return;
	if (seqc_scat.land != SEQC_LAND_HELD)
		seqc_scat.tight = 0;
	seqc_scat.at = absStep;
	seqc_scat.hole = hole;
	seqc_scat.land = SEQC_LAND_SET;
	seqc_leave();
}
//------------------------------------------------------------------------------
uint32_t seqc_nextLine(uint8_t unit, uint8_t least)
{
	const uint32_t n = (uint32_t)seqc.absStep;
	uint32_t s = n + ((least > 0) ? least : 1u);
	const uint8_t pattern = seqc.host.activePattern(seqc.host.ctx), m = seqc_trk.master;
	if (!seqc_wholeBars(pattern) && seqc_trk.bar[m] >= 0)
	{	/* no bar lines to count on: the pattern's own start */
		const uint32_t len = seqc_trackLength(pattern, m);
		uint32_t at = n + len - (uint32_t)seqc_trk.bar[m] % len;
		while ((int32_t)(at - s) < 0)
			at += len;
		return at;
	}
	while ((s + seqc_scat.phase) % unit != 0)
		s++;
	return s;
}
//------------------------------------------------------------------------------
void seqc_landOff(void)
{
	if (!seqc_enterNow())
		return;
	seqc_scat.land = SEQC_LAND_OFF;
	seqc_leave();
}
//------------------------------------------------------------------------------
uint8_t seqc_landings(void)
{
	return seqc_scat.landings;
}
//------------------------------------------------------------------------------
void seqc_kickHold(void)
{
	if (!seqc_enter())
		return;
	if (seqc.state != SEQC_STOPPED)
	{
		if (seqc_kick.state == SEQC_KICK_IN)	/* else it is out already and stays so */
			seqc_kick.from = (uint32_t)(seqc.absStep + 1);
		seqc_kick.until = (uint32_t)(seqc.absStep + 2);
		seqc_kick.state = SEQC_KICK_HELD;
	}
	seqc_leave();
}
//------------------------------------------------------------------------------
void seqc_kickBack(void)
{
	if (!seqc_enter())
		return;
	if (seqc_kick.state == SEQC_KICK_HELD)
	{
		seqc_kick.state = SEQC_KICK_BACK;
		seqc_kick.unit = (seqc_kickBeat() == 2) ? 4 : 16;
		seqc_kick.until = seqc_kickLine((uint32_t)seqc.absStep, seqc.host.activePattern(seqc.host.ctx));
		if (seqc.state == SEQC_STOPPED)
			seqc_kickCut(false);
	}
	seqc_leave();
}
//------------------------------------------------------------------------------
uint8_t seqc_kickBeat(void)
{
	const uint8_t m = seqc_trk.master, bar = (uint8_t)seqc_trk.bar[m];
	return (bar % 16u == 0 && bar + 4u < seqc_trackLength(seqc.host.activePattern(seqc.host.ctx), m)) ? 2 : 1;
}
//------------------------------------------------------------------------------
uint8_t seqc_trackStep(uint8_t track)
{
	if (track >= SEQC_NUM_TRACKS || seqc_trk.index[track] < 0)
		return SEQC_NO_STEP;
	return (uint8_t)seqc_trk.index[track];
}
//------------------------------------------------------------------------------
int32_t seqc_absStep(void)
{
	return seqc.absStep;
}
//------------------------------------------------------------------------------
uint8_t seqc_masterTrack(void)
{
	return seqc_trk.master;
}
//------------------------------------------------------------------------------
uint8_t seqc_barStep(void)
{
	const int8_t b = seqc_trk.bar[seqc_trk.master];
	return b < 0 ? SEQC_NO_STEP : (uint8_t)b;
}
//------------------------------------------------------------------------------
bool seqc_trackOnMasterGrid(uint8_t track)
{
	return track >= SEQC_NUM_TRACKS || (seqc_trk.own & SEQC_BIT(track)) == 0;
}
//------------------------------------------------------------------------------
seqc_time_t seqc_itemTime(void)
{
	return seqc.busy ? seqc.itemTime : seqc.now;
}
//------------------------------------------------------------------------------
double seqc_position(void)
{
	return seqc.busy ? seqc.pos : seqc_positionAt(seqc.now);
}
//------------------------------------------------------------------------------
float seqc_stepPhase(void)
{
	if (seqc.state != SEQC_RUNNING || seqc.absStep < 0)
		return 0.0f;
	const double x = seqc_position() - (double)seqc.absStep * SEQC_TICKS_PER_STEP;
	if (x <= 0.0)
		return 0.0f;
	/* 0.5 halfway between the swung grid times of steps n and n+1 (spec 6.7) */
	const double half = (SEQC_TICKS_PER_STEP + seqc_gen.swing) / 2.0;
	const double phase = x < half ? 0.5 * x / half
			: 0.5 + 0.5 * (x - half) / (SEQC_TICKS_PER_STEP - half);
	/* clamped after the conversion: a phase within 2^-25 of 1 rounds to 1.0f */
	const float f = (float)phase;
	return f < 1.0f ? f : 0.99999994f;
}
//------------------------------------------------------------------------------
float seqc_trackPhase(uint8_t track)
{
	if (seqc_trackOnMasterGrid(track))
		return seqc_stepPhase();
	if (seqc.state != SEQC_RUNNING || seqc_trk.index[track] < 0)
		return 0.0f;
	const double len = (double)seqc_trk.len[track];
	const double x = seqc_position() - ((double)seqc_trk.next[track] - len);
	if (x <= 0.0)
		return 0.0f;
	const double half = (len + (double)seqc_swingFor(seqc_gen.shuffle, seqc_trk.len[track])) / 2.0;
	const double phase = x < half ? 0.5 * x / half : 0.5 + 0.5 * (x - half) / (len - half);
	const float f = (float)phase;
	return f < 1.0f ? f : 0.99999994f;
}
//------------------------------------------------------------------------------
/** v0.6: the position at time t for recording: the internal timeline, or the slave
 * interpolation from the last clock at most to the next clock, neither held at seqc.pos */
static double seqc_recordPos(seqc_time_t t)
{
	if (seqc.mode == SEQC_SYNC_INTERNAL)
		return seqc.anchorTick + (double)(int64_t)(t - seqc.anchorTime) * seqc.ticksPerCycle;
	if (seqc_sl.droppedOut)
		return seqc.pos;
	const double limit = seqc_sl.lastClockPos + seqc_ticksPerClock();
	const double p = seqc_sl.lastClockPos + (double)(int64_t)(t - seqc_sl.lastClockTime) * seqc_sl.ticksPerCycle;
	return p < limit ? p : limit;
}
//------------------------------------------------------------------------------
/** v0.6 (spec v0.6 7.1): the reference tick of track's occurrence abs of track step s in
 * loop, at grid tick base in a track step of len ticks: 4.1 with the swing, the template
 * and the delay, and neither shift, fine part nor humanize */
static seqc_tick_t seqc_recordRef(uint8_t track, uint8_t pattern, uint8_t step, uint32_t abs, uint32_t loop,
		seqc_tick_t base, uint16_t len, const TrackGroove *g)
{
	static const seqc_draw_t still;			/* jitter 0 */
	const seqc_place_t pl = seqc_place(base, base, len, loop, false);
	const int pos = seqc_stepPos(0, 0, seqc_templateTicks(pattern, track, step, &pl), len);
	return base + seqc_offset(&still, g, pos, abs, &pl);
}
//------------------------------------------------------------------------------
bool seqc_recordPlace(uint8_t track, seqc_time_t t, seqc_recPlace_t *out)
{
	if (track >= SEQC_NUM_TRACKS || out == NULL || seqc.busy || seqc.state != SEQC_RUNNING
			|| seqc_trk.index[track] < 0)
		return false;
	const uint8_t pattern = seqc.host.activePattern(seqc.host.ctx);
	const uint16_t len = seqc_trk.len[track];
	const uint8_t c = (uint8_t)seqc_trk.index[track];
	const uint8_t n = (uint8_t)seqc_nextIndex(seqc_trk.index[track], seqc_trackLength(pattern, track));
	/* a known limit: right after a track returns to x1 off the master grid, one step's base is
	 * taken as absStep * 96, the simplification v0.5's seqc_trackPhase() makes too */
	const seqc_tick_t base = seqc_trackOnMasterGrid(track) ? (seqc_tick_t)seqc.absStep * SEQC_TICKS_PER_STEP
			: seqc_trk.next[track] - (seqc_tick_t)len;
	const uint32_t abs = (uint32_t)seqc_trk.abs[track];
	const TrackGroove g = seqc_groove(pattern, track);
	seqc_gen.bpm = seqc_tempoNow();
	const double x = seqc_recordPos(t);
	const double r0 = (double)seqc_recordRef(track, pattern, c, abs, seqc_trk.loop[track], base, len, &g);
	const double r1 = (double)seqc_recordRef(track, pattern, n, abs + 1u, seqc_nextLoop(track, n),
			base + (seqc_tick_t)len, len, &g);
	const bool ahead = x - r0 >= r1 - x;		/* a tie goes to the next step (M20) */
	const double d = (x - (ahead ? r1 : r0)) * (double)SEQC_TICKS_PER_STEP / (double)len;
	/* M19: mu + G within the reach, as playback clamps P (seqc_stepPos()), so mic shows what
	 * plays: G of the target step in 1/96 of the track's step, mu in [-84 - G, 84 - G] and in
	 * +-84. Clamped before the conversion: a stamp far from the core's time gives any d */
	const seqc_place_t pl96 = seqc_place(0, 0, SEQC_TICKS_PER_STEP, ahead ? seqc_nextLoop(track, n)
			: seqc_trk.loop[track], false);
	const int g96 = seqc_templateTicks(pattern, track, ahead ? n : c, &pl96);
	const int hi = STEP_MICRO_MAX - (g96 > 0 ? g96 : 0), lo = -STEP_MICRO_MAX - (g96 < 0 ? g96 : 0);
	const int micro = d >= hi ? hi : (d <= lo ? lo : (d >= 0.0 ? (int)(d + 0.5) : -(int)(0.5 - d)));
	out->step = ahead ? n : c;
	out->ahead = ahead;
	out->micro = (int8_t)micro;
	return true;
}
//------------------------------------------------------------------------------
uint32_t seqc_stepSerial(void)
{
	return seqc_trk.serial;
}
//------------------------------------------------------------------------------
float seqc_currentBpm(void)
{
	return (float)(seqc.mode == SEQC_SYNC_INTERNAL ? seqc.masterBpm : seqc_sl.bpm);
}
//------------------------------------------------------------------------------
seqc_state_t seqc_state(void)
{
	return seqc.state;
}
//------------------------------------------------------------------------------
bool seqc_isRunning(void)
{
	return seqc.state != SEQC_STOPPED;
}
//------------------------------------------------------------------------------
void seqc_stats(seqc_stats_t *out)
{
	*out = seqc.stats;
	out->queueDepth = (uint16_t)(seqc_queue.count + seqc_stage.count);
}
//------------------------------------------------------------------------------
void seqc_resetStats(void)
{
	if (seqc.busy)
	{
		seqc.stats.reentries++;
		return;
	}
	memset(&seqc.stats, 0, sizeof seqc.stats);
}
