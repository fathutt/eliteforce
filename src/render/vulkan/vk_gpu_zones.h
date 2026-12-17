/*
===========================================================================
Copyright (C) 2026 the DF3 contributors

This file is part of the DF3 source code.

DF3 is free software; you can redistribute it and/or modify it under the terms
of the GNU General Public License version 2 as published by the Free Software
Foundation.
===========================================================================
*/

#ifndef VK_GPU_ZONES_H
#define VK_GPU_ZONES_H

/*
WHICH PASS THE CARD SPENT THE FRAME IN.

WHAT CAME BEFORE. 9d4e0ce put two timestamps on each command buffer - one at the
top of the pipe, one at the bottom - so the card's own time for a whole
submission could be compared against the processor's frame. That answered the
question it was written for, and the note beside it said the next step was worth
doing AGAINST AN ANSWER RATHER THAN BEFORE ONE:

    on the bench, gpu comes back within half a millisecond of present

which is what being GPU-bound looks like. So 98% of the frame is on the card,
and one number for the whole of it cannot say WHICH PASS. That is the question
this file is the arithmetic for.

WHAT IS HERE AND WHAT IS NOT. This header holds the two things that can be wrong
without a device saying so: where a (command buffer, zone, entry) lands in the
query pool, and the rules about when a zone may be opened. Both are decided
here, both are checked by tests/gpu_zones_test.cpp with no Vulkan at all, and
the file that talks to the driver does none of the deciding.

A ZONE IS ENTERED MORE THAN ONCE PER FRAME and that is the ordinary case rather
than the exception: the shadow pass runs once per light, the main pass runs
again for every portal and for every cubemap face. So a zone gets SLOTS pairs
per submission and the durations are summed, and the number of entries is what
the profile's calls column already counts.

AND RUNNING OUT OF SLOTS IS SAID OUT LOUD. A zone entered a ninth time in one
submission with eight slots has nowhere to write, and the honest answer is to
refuse the pair and count the refusal - not to write over the first one, which
would report a number smaller than the truth and look like a fast pass. The
coding standard has this as a rule: a limit is handled or logged, never silent.

BOTH ENDS OF A ZONE ARE WRITTEN AT THE BOTTOM OF THE PIPE, which is not what the
whole-submission pair does and the difference is the point. The frame pair asks
"how long from the card starting this buffer to it finishing", so its begin
belongs at the top. A pass asks "how long after everything before it had
finished", and a begin at the top of the pipe would be written while the
previous pass was still running - so the zone would start counting early and
report the tail of its predecessor as its own.
*/

/* Eight, and the number is a measurement waiting to happen rather than a
   principle: the fixture's main pass runs twice per frame and the shadow pass
   twice per light. If the overflow count is ever non-zero on real content this
   is the number to raise. */
#define VK_GPU_ZONE_SLOTS	8

/*
The zones, as one list, so the enum, the name and the profile row it feeds all
come from one place - the same shape as DF3_PROFILE_ZONES and for the same
reason.

Each one is a render pass with a begin and an end that are already function
calls, so instrumenting it is two lines and no new structure.
*/
#define VK_GPU_ZONE_LIST(X) \
	X( VKZ_SHADOW,	JP_GPU_SHADOW ) \
	X( VKZ_MAIN,	JP_GPU_MAIN ) \
	X( VKZ_AO,		JP_GPU_AO ) \
	X( VKZ_BLOOM,	JP_GPU_BLOOM ) \
	X( VKZ_POST,	JP_GPU_POST )

typedef enum {
#define VK_GPU_ZONE_ENUM(id, row) id,
	VK_GPU_ZONE_LIST( VK_GPU_ZONE_ENUM )
#undef VK_GPU_ZONE_ENUM
	VK_GPU_ZONE_COUNT
} vkGpuZone_t;

/* Which row of the frame profile each zone feeds. One table rather than a
   switch, out of the same list, so a zone added above cannot be missing here. */
static const int vk_gpu_zone_row[VK_GPU_ZONE_COUNT] = {
#define VK_GPU_ZONE_ROW(id, row) row,
	VK_GPU_ZONE_LIST( VK_GPU_ZONE_ROW )
#undef VK_GPU_ZONE_ROW
};

/*
THE POOL LAYOUT.

One block per command buffer, because a submission's results may only be read
after ITS fence has been waited on and there are NUM_COMMAND_BUFFERS of them in
flight; shared, the frame being recorded would overwrite the frame being read.

Inside a block: the frame pair first, then every zone's slots. Kept as
arithmetic rather than as a table because the only way it can be wrong is by
two different things landing on the same query, and that is a property a test
can check by enumeration - see gpu_zones_test.cpp, which walks every index of
every block and asserts each is used exactly once.
*/
static inline int VkGpu_QueriesPerBuffer( int zones, int slots )
{
	return 2 + 2 * zones * slots;
}

static inline int VkGpu_BlockBase( int cmdIndex, int zones, int slots )
{
	return cmdIndex * VkGpu_QueriesPerBuffer( zones, slots );
}

/* The whole-submission pair: half 0 is the top of the pipe, half 1 the bottom. */
static inline int VkGpu_FrameQuery( int cmdIndex, int half, int zones, int slots )
{
	return VkGpu_BlockBase( cmdIndex, zones, slots ) + ( half ? 1 : 0 );
}

/* One end of one entry of one zone. Returns -1 for anything out of range, so a
   caller that gets its own bookkeeping wrong writes nothing rather than writing
   into another zone's slot. */
static inline int VkGpu_ZoneQuery( int cmdIndex, int zone, int slot, int half,
	int zones, int slots )
{
	if ( cmdIndex < 0 || zone < 0 || zone >= zones || slot < 0 || slot >= slots ) {
		return -1;
	}
	return VkGpu_BlockBase( cmdIndex, zones, slots )
		+ 2							/* past the frame pair */
		+ 2 * ( zone * slots + slot )
		+ ( half ? 1 : 0 );
}

/*
THE STATE MACHINE, and every one of its refusals is a defect in the caller
rather than a condition of the device.

Nesting is refused because the pool cannot express it: a pair opened inside
another pair would be closed by the inner end and the outer zone would be
credited with the inner one's time. Every pass here is sequential and the
refusal is what says so if one day one is not.
*/
typedef struct {
	int		used[16];		/* entries completed, per zone */
	int		open;			/* the zone with a pair open, or -1 */
	int		openSlot;
	int		nested;			/* begins refused because one was already open */
	int		overflow;		/* begins refused for want of a slot */
} vkGpuZoneState_t;

static inline void VkGpu_StateReset( vkGpuZoneState_t *s, int zones )
{
	int i;

	for ( i = 0; i < zones && i < 16; i++ ) {
		s->used[i] = 0;
	}
	s->open = -1;
	s->openSlot = -1;
	s->nested = 0;
	s->overflow = 0;
}

/* The slot this entry gets, or -1 when the caller must write nothing. */
static inline int VkGpu_StateBegin( vkGpuZoneState_t *s, int zone, int zones, int slots )
{
	if ( zone < 0 || zone >= zones || zone >= 16 ) {
		return -1;
	}
	if ( s->open >= 0 ) {
		s->nested++;
		return -1;
	}
	if ( s->used[zone] >= slots ) {
		s->overflow++;
		return -1;
	}

	s->open = zone;
	s->openSlot = s->used[zone];
	return s->openSlot;
}

/*
CLOSE WHATEVER IS OPEN, and it takes no zone on purpose.

The renderer's ends are one shared function - vk_end_render_pass, called for
instrumented and uninstrumented passes alike - so "which zone" is a question
only this state can answer, and asking the caller for it would be asking it to
repeat something it does not know. Nothing open is the ORDINARY case here and
not an error: most passes are not instrumented.

Writes the zone through zoneOut and returns the slot, or -1 when nothing was
open. The entry is counted HERE and not at the begin, so a pair whose end never
arrived is not read back: an unwritten query is not a small number, it is
undefined.
*/
static inline int VkGpu_StateEndOpen( vkGpuZoneState_t *s, int *zoneOut )
{
	int slot, zone = s->open;

	if ( zoneOut != nullptr ) {
		*zoneOut = zone;
	}
	if ( zone < 0 || zone >= 16 ) {
		return -1;
	}

	slot = s->openSlot;
	s->used[zone]++;
	s->open = -1;
	s->openSlot = -1;
	return slot;
}

#endif
