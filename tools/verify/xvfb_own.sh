# Own a display number, then start a server on it. SOURCED, not run.
#
#   . "$HERE/xvfb_own.sh"
#   df3_xvfb_own ":99" "1280x720" || exit 2
#   # sets DISPLAY_NUM to the number it got and XVFB_PID to the server
#
# WHY THIS IS ONE FILE AND NOT FIVE COPIES. It was five copies - well, two that
# mattered and three more waiting to - and on 30 August that cost a sweep.
# smoke_headless.sh learned to take a lock on the number before starting a
# server, and to treat any Xvfb sitting on a number whose lock it just took as
# stale and clear it. bad_bsp.sh had the older copy of the same loop, took no
# lock, and defaulted to :89 - inside the range the smoke lanes search. So a
# smoke lane took :89's lock, saw bad_bsp's perfectly live server, correctly
# concluded that nothing owned the number, and killed it. Fourteen corrupted
# maps that had been refused with a message the run before came back as
# "crashed, died on status 3, in the collision loader", which reads like a
# robustness regression in the loader and is nothing of the kind.
#
# A rule that half the callers know is worse than no rule: the ones that follow
# it break the ones that do not, and the damage lands somewhere else entirely.
#
# WHAT IT DOES, and every step is there because the alternative was seen to
# fail:
#
#   1. flock the number. That, and only that, is what "somebody is using this
#      display" means. No process tree is inspected and nothing of anybody
#      else's is touched. A lock we cannot take belongs to a live run, so we
#      move to the next number.
#   2. Having taken the lock, any Xvfb still on that number belongs to a run
#      that is gone - by proof rather than by inference - so it is cleared.
#   3. Start the server, and check the process is still alive two seconds
#      later. Xvfb exits immediately when the number is taken, and a run that
#      does not notice attaches to somebody else's server at somebody else's
#      size and comes back with frames of the right content at the wrong
#      geometry: every check that asks where something is fails and every check
#      that asks whether it is there passes.
#   4. Ask the server its size. The pid says our Xvfb is alive; the geometry
#      says the display we are about to draw on is the one it made. Both are
#      needed and neither replaces the other - measured by the other project,
#      whose two runs differed only in which server answered and whose logs
#      were byte-identical.
#
# The lock lives on fd 8 and is deliberately never closed: the shell holds it
# until the caller exits, which is exactly as long as the display is in use.
#
# SIXTY IS THE FLOOR. This machine runs two projects and the other one uses
# numbers of its own; the agreed split is DF3 :60..:119 and DFX :200..:279. A
# search that walked below sixty could reach them, and what that produces is not
# an error - it is the wrong-geometry case above, in somebody else's session.

df3_xvfb_own() {
    local wanted="${1:-:99}"
    local screen="${2:-1280x720}"
    local base="${wanted#:}"
    local try candidate stale geom

    DISPLAY_NUM="$wanted"
    XVFB_PID=""

    for try in $( seq 0 39 ); do
        candidate=":$(( base - try ))"

        if [ "$(( base - try ))" -lt 60 ]; then
            break
        fi

        exec 8>"${TMPDIR:-/tmp}/df3-display-${candidate#:}.lock"
        if ! flock -n 8; then
            exec 8>&-
            continue
        fi

        for stale in $( pgrep -f "Xvfb $candidate " 2>/dev/null || true ); do
            echo "clearing an Xvfb left on $candidate by a run that is gone" >&2
            kill "$stale" 2>/dev/null || true
            sleep 1
        done

        Xvfb "$candidate" -screen 0 "${screen}x24" >/dev/null 2>&1 &
        XVFB_PID=$!
        sleep 2

        if ! kill -0 "$XVFB_PID" 2>/dev/null; then
            XVFB_PID=""
            exec 8>&-
            continue
        fi

        # xdpyinfo is not everywhere - it is not in this project's sandbox - and
        # a missing tool must not be a failed run. Asked for by name rather than
        # by exit code, because a command substitution that cannot find its
        # command returns 127 into an assignment, and under set -e that ends the
        # script with no output at all. Found exactly that way, in one run.
        geom=""
        if command -v xdpyinfo >/dev/null 2>&1; then
            geom=$( xdpyinfo -display "$candidate" 2>/dev/null \
                    | sed -n 's/^  dimensions: *\([0-9]*x[0-9]*\).*/\1/p' ) || geom=""
        fi
        if [ -n "$geom" ] && [ "$geom" != "$screen" ]; then
            echo "$candidate answers at $geom, not the $screen we asked for" >&2
            kill "$XVFB_PID" 2>/dev/null || true
            XVFB_PID=""
            exec 8>&-
            continue
        fi

        if [ "$candidate" != "$wanted" ]; then
            echo "$wanted was taken, this run is on $candidate" >&2
        fi
        DISPLAY_NUM="$candidate"
        return 0
    done

    echo "Xvfb did not start on $wanted or on any display down to :60" >&2
    return 1
}
