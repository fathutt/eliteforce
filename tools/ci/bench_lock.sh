# One run at a time on a shared machine. SOURCED, not run.
#
#   . "$HERE/bench_lock.sh"
#   df3_bench_lock "full lane sweep" || exit 2
#   # released on exit, including a crash or a Ctrl-C
#
# WHY THIS EXISTS AND WHY IT IS NOT xvfb_own.sh. xvfb_own.sh already stops two
# runs drawing on the same display, and it does it properly - a flock per
# number, so "in use" is a fact rather than a guess about process trees. This
# is a different question. Two runs on two different displays do not collide
# on the screen; they collide on the machine. They share the CPU that decides
# how long a frame took, the disk that decides how long a load took, and the
# memory that decides whether a lane got to finish. Two such runs do not fail
# loudly. They fail AS LANES, with timings and frames that differ from the
# reference - and the difference is then read as a defect in the code.
#
# WHAT HAPPENED ON 13 SEPTEMBER 2026, which is why this file exists. The other
# project on this machine ran its sweep with the log, the screenshots and the
# run directories under /tmp. Some hours later /tmp was empty - the WSL image
# had not restarted, uptime said six hours - and the sweep had to be run again:
# an hour of machine time and two of waiting. Nobody did anything wrong. Tidying
# a shared directory is useful work, and a run that keeps its property in /tmp
# on a shared machine is asking for it. What was missing was the mechanism, and
# the first half of the mechanism is knowing that somebody else is running.
# See claude/DF-Shared-Bench-Lock.md.
#
# THE FILE IS SHARED WITH THE OTHER PROJECT, so its shape is not ours to change
# alone: one line, in the agreed order.
#
#     df3 pid=12345 host=mainframe started=2026-09-13T22:09:11 note=full sweep
#
# HOW IT IS TAKEN. set -o noclobber and a redirect, which is open(O_CREAT|
# O_EXCL) and therefore atomic. "test -f then touch" is not atomic and loses
# exactly when two runs start together, which is the only time it matters.
#
# HOW IT IS GIVEN BACK. A trap on EXIT, INT and TERM. A lock released only on
# the happy path is a lock that blocks the machine the first time a lane dies,
# and lanes die - that is what they are for.
#
# WHEN IT IS TAKEN FROM SOMEBODY ELSE. When the pid in it is dead AND the host
# is this one. A dead pid on another host proves nothing, because pid numbers
# are not comparable across machines, so that case waits rather than steals. A
# stolen lock is announced; silently taking somebody's lock would reproduce the
# very failure this file is here to prevent.

# Where the lock lives. Not /tmp: /tmp is the thing that gets tidied, and that
# is not a hypothetical here - it is what cost the other project its evening.
DF3_BENCH_LOCK="${DF3_BENCH_LOCK:-/mnt/f/df_remake/temp/bench.lock}"

df3_bench_lock_release() {
    if [ -n "${DF3_BENCH_LOCK_HELD:-}" ]; then
        rm -f "$DF3_BENCH_LOCK" 2>/dev/null || true
        DF3_BENCH_LOCK_HELD=""
    fi
}

# Is the holder still alive? Answers yes, no, or unknown - and unknown is not
# no. Only a pid on THIS host can be checked.
df3_bench_lock_holder_state() {
    local line="$1"
    local pid host
    # [0-9][0-9]* and not [0-9]*, and this is not style. A capture that can
    # match the empty string SUCCEEDS on a line that has pid= followed by
    # nothing, or by letters, and hands back an empty answer that is
    # indistinguishable from "there was no pid field at all". check_capture.py
    # exists to find exactly that shape and it was finding this one.
    pid="$( printf '%s' "$line" | sed -n 's/.*pid=\([0-9][0-9]*\).*/\1/p' )"
    host="$( printf '%s' "$line" | sed -n 's/.*host=\([^ ][^ ]*\).*/\1/p' )"

    if [ -z "$pid" ]; then
        echo "unknown"
        return
    fi
    # AN UNREADABLE HOST IS AN UNKNOWN HOST, NOT THIS ONE. The rule at the top
    # of this file is that a lock is stolen only when the pid is dead AND the
    # host is ours, because pid numbers do not compare across machines. The
    # test used to be skipped entirely when host came back empty, which let a
    # lock line with no readable host fall through to kill -0 against THIS
    # machine's process table - so somebody else's live lock, whose pid happens
    # to be dead here, would read as dead and be stolen. That is the evening
    # the other project lost, arrived at from the other end.
    if [ -z "$host" ] || [ "$host" != "$( hostname )" ]; then
        echo "unknown"
        return
    fi
    if kill -0 "$pid" 2>/dev/null; then
        echo "alive"
    else
        echo "dead"
    fi
}

# Take the bench. Returns 0 with the lock held, 1 without it.
#
# DF3_BENCH_LOCK_WAIT is how many seconds to wait for a lock somebody else
# holds. Zero - the default - means say who has it and give up, because a lane
# sweep that queues silently for an hour looks exactly like a lane sweep that
# hung. DF3_BENCH_LOCK=none turns the whole thing off for a machine that is
# not shared.
df3_bench_lock() {
    local note="${1:-lanes}"
    local waited=0
    local limit="${DF3_BENCH_LOCK_WAIT:-0}"
    local dir line state nap

    if [ "$DF3_BENCH_LOCK" = "none" ]; then
        return 0
    fi

    dir="$( dirname "$DF3_BENCH_LOCK" )"
    if [ ! -d "$dir" ]; then
        # No shared directory means no shared machine to be polite on. This is
        # the CI case and the sandbox case, and refusing to run there would be
        # a rule that fires everywhere except where it is needed.
        return 0
    fi

    while : ; do
        if ( set -o noclobber
             printf 'df3 pid=%s host=%s started=%s note=%s\n' \
                 "$$" "$( hostname )" "$( date -u +%Y-%m-%dT%H:%M:%S )" "$note" \
                 > "$DF3_BENCH_LOCK" ) 2>/dev/null; then
            DF3_BENCH_LOCK_HELD=1
            trap df3_bench_lock_release EXIT INT TERM
            return 0
        fi

        line="$( head -n 1 "$DF3_BENCH_LOCK" 2>/dev/null )"
        if [ -z "$line" ]; then
            # Created but not yet written, or written and then emptied. Give
            # the writer a moment rather than deciding it is rubbish.
            sleep 1
            waited=$(( waited + 1 ))
            if [ "$waited" -ge 5 ]; then
                echo "bench lock is empty after ${waited}s, taking it" >&2
                rm -f "$DF3_BENCH_LOCK"
            fi
            continue
        fi

        state="$( df3_bench_lock_holder_state "$line" )"
        if [ "$state" = "dead" ]; then
            echo "bench lock held by a process that is gone, taking it over" >&2
            echo "  was: $line" >&2
            rm -f "$DF3_BENCH_LOCK"
            continue
        fi

        if [ "$limit" -le 0 ]; then
            echo "the bench is busy, this run is not starting" >&2
            echo "  $line" >&2
            echo "  set DF3_BENCH_LOCK_WAIT=<seconds> to queue, or" >&2
            echo "  DF3_BENCH_LOCK=none if this machine is not shared" >&2
            return 1
        fi

        if [ "$waited" -ge "$limit" ]; then
            echo "waited ${waited}s for the bench and it is still busy" >&2
            echo "  $line" >&2
            return 1
        fi
        # The nap is cut to what is left of the budget. Sleeping a flat five
        # made the message say "waited 10s" against a limit of six, which is a
        # small lie in the one place a person is reading the clock.
        nap=5
        if [ "$(( limit - waited ))" -lt "$nap" ]; then
            nap="$(( limit - waited ))"
        fi
        sleep "$nap"
        waited=$(( waited + nap ))
    done
}
