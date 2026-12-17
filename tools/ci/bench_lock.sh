# One run at a time on a shared machine. SOURCED, not run.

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
