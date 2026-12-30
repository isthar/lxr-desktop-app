/*
 * test_rhythm.c
 *
 * LICHOMAT v0.11: the claves and the even spread (rhythm.c). RH1 every clave is a rhythm of its own
 * and is found again at any length; RH2 the spread; RH3 anything else is no clave; the page: RH4 a
 * clave and its length, RH5 hits and their length, RH6 the rotation, RH7 back to the track's own,
 * RH8 the bars past the length are not written over.
 *
 * Copyright (C) 2026 Tomasz Krzywicki
 * SPDX-License-Identifier: GPL-3.0-only
 *
 * Licensed under the GNU General Public License version 3, with the additional
 * permission and terms in NOTICE.md. See LICENSE and NOTICE.md in the root of
 * the repository.
 */
#include "seqc_test.h"
#include "Soundengine/Sequencer/rhythm.h"

static uint64_t bits(const char *s)
{
	uint64_t b = 0;
	for (int i = 0; s[i]; i++)
		if (s[i] == 'x')
			b |= (uint64_t)1 << i;
	return b;
}

TEST(RH1_every_clave_is_found_again)
{
	ASSERT_TRUE(RHYTHM_COUNT - 1 >= 10 && RHYTHM_COUNT - 1 <= 20);
	ASSERT_EQ(rhythm_clave(RHYTHM_NONE) == 0, 1);
	ASSERT_EQ(rhythm_clave(RHYTHM_COUNT) == 0, 1);
	for (uint8_t id = 1; id < RHYTHM_COUNT; id++)
	{
		const uint64_t c = rhythm_clave(id);
		ASSERT_EQ((c & 0xFFFFu) == (c >> 48), 1);	/* the same bar four times */
		ASSERT_TRUE(rhythm_hits(c, 16) >= 2 && rhythm_hits(c, 16) <= 12);
		for (uint8_t len = 1; len <= 64; len++)		/* the length only cuts it */
			ASSERT_EQ(rhythm_find(c, len), id);
		/* a file of fw 1.7 has the first bar only */
		ASSERT_EQ(rhythm_find(c & 0xFFFFu, 16), id);
	}
	ASSERT_EQ((rhythm_clave(RHYTHM_SON32) & 0xFFFFu) == bits("x..x..x...x.x..."), 1);
	ASSERT_EQ((rhythm_clave(RHYTHM_SON23) & 0xFFFFu) == bits("..x.x...x..x..x."), 1);
}

TEST(RH2_the_spread_is_even)
{
	ASSERT_EQ(rhythm_spread(3, 8) == bits("x..x..x."), 1);
	ASSERT_EQ(rhythm_spread(4, 16) == bits("x...x...x...x..."), 1);
	ASSERT_EQ(rhythm_spread(5, 16) == bits("x...x..x..x..x.."), 1);
	ASSERT_EQ(rhythm_spread(0, 16) == 0, 1);
	ASSERT_EQ(rhythm_spread(4, 0) == 0, 1);
	ASSERT_EQ(rhythm_spread(64, 64) == ~(uint64_t)0, 1);
	for (uint8_t len = 1; len <= 64; len++)
		for (uint8_t n = 1; n <= len; n++)
		{
			const uint64_t s = rhythm_spread(n, len);
			ASSERT_EQ(rhythm_hits(s, len), n);
			ASSERT_EQ(rhythm_hits(s, 64), n);
			ASSERT_EQ((int)(s & 1u), 1);
			int last = 0, least = 64, most = 0;	/* the gaps differ by one 16th at most */
			for (int i = 1; i <= len; i++)
				if (i == len || ((s >> i) & 1u))
				{
					const int gap = i - last;
					last = i;
					least = gap < least ? gap : least;
					most = gap > most ? gap : most;
				}
			ASSERT_TRUE(most - least <= 1);
		}
}

TEST(RH3_anything_else_is_no_clave)
{
	ASSERT_EQ(rhythm_find(0, 16), RHYTHM_NONE);
	ASSERT_EQ(rhythm_find(bits("x..............."), 16), RHYTHM_NONE);
	ASSERT_EQ(rhythm_find(rhythm_clave(RHYTHM_SON32) ^ 2u, 16), RHYTHM_NONE);
	ASSERT_EQ(rhythm_find(rhythm_spread(7, 16), 16), RHYTHM_NONE);
	ASSERT_EQ(rhythm_find(bits("x..x"), 4), RHYTHM_NONE);	/* too short to tell */
}

static RhythmTrack r;
static const char OWN[] = "x.....x...x....x";

static void start(const char *s, uint8_t len)
{
	memset(&r, 0, sizeof r);
	rhythm_look(&r, 0, bits(s), len);
}

TEST(RH4_a_clave_and_its_length)
{
	start(OWN, 16);
	ASSERT_EQ(r.kind, RHYTHM_OWN);
	ASSERT_EQ(r.hits, 4);
	rhythm_setClave(&r, RHYTHM_SON32);
	ASSERT_EQ(r.clave, RHYTHM_SON32);
	ASSERT_EQ(r.hits, 5);
	ASSERT_EQ(r.len, 16);
	for (int len = 64; len > 0; len--)		/* cut and let out again: the same clave */
		rhythm_setLen(&r, (uint8_t)len);
	ASSERT_EQ(r.hits, 1);
	ASSERT_EQ(r.clave, RHYTHM_SON32);
	rhythm_setLen(&r, 32);
	ASSERT_EQ(r.hits, 10);
	ASSERT_TRUE(r.steps == rhythm_clave(RHYTHM_SON32));
	rhythm_look(&r, 0, r.steps, r.len);		/* read back: nothing new */
	ASSERT_EQ(r.clave, RHYTHM_SON32);
	rhythm_setLen(&r, 0);
	ASSERT_EQ(r.len, 1);
	rhythm_setLen(&r, 200);
	ASSERT_EQ(r.len, 64);
	/* the length set on the last step page: only a length, the way back is still there */
	start(OWN, 16);
	rhythm_setClave(&r, RHYTHM_SON32);
	ASSERT_EQ(rhythm_look(&r, 0, r.steps, 12), 0);
	ASSERT_EQ(r.clave, RHYTHM_SON32);
	ASSERT_EQ(r.hits, 4);
	rhythm_setClave(&r, RHYTHM_NONE);
	ASSERT_TRUE(r.steps == bits(OWN));
	ASSERT_EQ(r.len, 12);
}

TEST(RH5_hits_take_the_clave_out_and_follow_the_length)
{
	start(OWN, 16);
	rhythm_setClave(&r, RHYTHM_TRESILLO);
	rhythm_setHits(&r, 4);				/* four on the floor by another way: still no clave */
	ASSERT_EQ(r.clave, RHYTHM_NONE);
	ASSERT_TRUE(r.steps == rhythm_spread(4, 16));
	rhythm_look(&r, 0, r.steps, r.len);
	ASSERT_EQ(r.clave, RHYTHM_NONE);
	rhythm_setLen(&r, 12);
	ASSERT_TRUE(r.steps == rhythm_spread(4, 12));
	rhythm_setLen(&r, 2);				/* fewer steps than hits, and back */
	ASSERT_EQ(rhythm_hits(r.steps, 2), 2);
	rhythm_setLen(&r, 16);
	ASSERT_EQ(rhythm_hits(r.steps, 16), 4);
	rhythm_setHits(&r, 0);
	ASSERT_TRUE(r.steps == 0);
	rhythm_setHits(&r, 60);
	ASSERT_EQ(r.hits, 16);
	/* an even rhythm the page did not make is the track's own: the length leaves its steps alone */
	memset(&r, 0, sizeof r);
	ASSERT_EQ(rhythm_look(&r, 3, rhythm_spread(2, 16), 16), 1);
	ASSERT_EQ(rhythm_look(&r, 3, rhythm_spread(2, 16), 16), 0);
	ASSERT_EQ(r.kind, RHYTHM_OWN);
	rhythm_setLen(&r, 32);
	ASSERT_TRUE(r.steps == rhythm_spread(2, 16));
}

TEST(RH6_the_rotation)
{
	start(OWN, 16);
	rhythm_setClave(&r, RHYTHM_SON32);
	rhythm_setRot(&r, 3);
	ASSERT_EQ(r.clave, RHYTHM_SON32);
	ASSERT_TRUE((r.steps & 0xFFFFu) == bits("...x..x..x...x.x"));	/* the bar wraps round */
	ASSERT_TRUE((r.steps & 0xFFFFu) == r.steps >> 48);
	rhythm_setRot(&r, 0);
	ASSERT_TRUE(r.steps == rhythm_clave(RHYTHM_SON32));
	rhythm_setLen(&r, 12);
	rhythm_setHits(&r, 5);
	rhythm_setRot(&r, 14);				/* past the length: round it */
	ASSERT_EQ(rhythm_hits(r.steps, 12), 5);
	ASSERT_TRUE(r.steps >> 12 == 0);
	start(OWN, 16);					/* your own stays where it is */
	rhythm_setRot(&r, 1);
	ASSERT_TRUE(r.steps == bits(OWN));
	ASSERT_EQ(r.rot, 0);
}

TEST(RH7_back_to_the_tracks_own)
{
	start(OWN, 16);
	for (uint8_t id = 1; id < RHYTHM_COUNT; id++)
		rhythm_setClave(&r, id);
	rhythm_setHits(&r, 9);
	rhythm_setClave(&r, RHYTHM_NONE);
	ASSERT_TRUE(r.steps == bits(OWN));
	ASSERT_EQ(r.kind, RHYTHM_OWN);
	/* a step set by hand makes it a new own rhythm, another pattern too */
	rhythm_setClave(&r, RHYTHM_FOUR);
	rhythm_look(&r, 0, r.steps | 2u, r.len);
	ASSERT_EQ(r.clave, RHYTHM_NONE);
	rhythm_setClave(&r, RHYTHM_GAHU);
	rhythm_setClave(&r, RHYTHM_NONE);
	ASSERT_TRUE(r.steps == (rhythm_clave(RHYTHM_FOUR) | 2u));
	rhythm_look(&r, 1, bits(OWN), 16);
	rhythm_setClave(&r, RHYTHM_COUNT);		/* past the list */
	ASSERT_TRUE(r.steps == bits(OWN));
	/* an own rhythm that is a clave comes back as the track's own too */
	rhythm_look(&r, 2, rhythm_clave(RHYTHM_OFF16), 16);
	ASSERT_EQ(r.clave, RHYTHM_OFF16);
	rhythm_setClave(&r, RHYTHM_SON32);
	rhythm_setClave(&r, RHYTHM_NONE);
	ASSERT_TRUE(r.steps == rhythm_clave(RHYTHM_OFF16));
	ASSERT_EQ(r.kind, RHYTHM_OWN);
	ASSERT_EQ(r.hits, 8);
}

TEST(RH8_the_bars_past_the_length_stay)
{
	/* four on the floor in bar 1, the user's variations in bars 2 to 4, which do not play yet */
	const uint64_t mine = 0xF111119155111111ull;
	memset(&r, 0, sizeof r);
	rhythm_look(&r, 0, mine, 16);
	ASSERT_EQ(r.clave, RHYTHM_FOUR);		/* what is heard */
	rhythm_setRot(&r, 1);
	ASSERT_TRUE(r.steps == mine);
	rhythm_setLen(&r, 64);
	ASSERT_TRUE(r.steps == mine);
	ASSERT_EQ(r.clave, RHYTHM_NONE);
	ASSERT_EQ(r.hits, rhythm_hits(mine, 64));
	/* one bar of a file from before: nothing to lose, the clave goes on */
	rhythm_look(&r, 1, 0x1111, 16);
	rhythm_setLen(&r, 64);
	ASSERT_TRUE(r.steps == rhythm_clave(RHYTHM_FOUR));
}

TEST_MAIN()
