#!/usr/bin/env python3
"""The lanes as one queue on one machine, the longest first (BENCH-TIME, rule 2).

local.sh --jobs N used to deal the lanes out to N shards in advance, round
robin, and each shard walked its list alone. The first sweep with it on the
24-core machine (23.09) took 59 minutes; the shards finished between 40 and 58
minutes, because whichever one was dealt the long lanes held the wall. A queue
has no such shard: a free worker takes the next lane, and the lanes are ordered
by what they cost last time, so the long ones start first and the short ones
fill the gaps at the end.

WHAT A LANE IS HERE. One call of local.sh with that stage, exactly as a person
would run it, under the parent's bench lock (DF3_BENCH_LOCK_PARENT) and without
the build (the parent has built). A lane is judged by local.sh as it always
was; this only decides when it starts and writes down what it cost.

STAGES THAT DEPEND ON EACH OTHER ARE ONE JOB. internallibs builds the engine
that internalpak and internalimages run, so the three go to one worker in that
order - the same card --shard deals them as.

THE PRICE LIST. lane_times.tsv beside the build: seconds and stage, rewritten
after every run with what each lane took. The order comes from it; a lane that
is not in it yet is treated as the longest, because guessing short is the
guess that costs the wall.

THE BUDGET IS A GATE (rule 1). A run whose wall is over DF3_LANE_BUDGET seconds
(default 900, the "theme" level of BENCH-TIME) fails with the reason "budget",
even with every lane green. Otherwise the budget spreads one lane at a time,
the way the sweep did.

WHAT THE LANES MEASURED, for comparing runs. Every "margin:" line a lane prints
goes to margins.tsv (lane, label, measured). compare mode sets two runs side by
side and names every measurement that moved: a lane that measures something
different with fifteen neighbours than with none depends on time rather than on
frames, and that is a defect of the lane (rule 2 of BENCH-TIME).

WHAT A LEAN LANE STILL MEASURES. Since BENCH-TIME step 2 a lane skips the
base (DF3_SMOKE_LEAN in smoke_headless.sh); covers mode proves that it lost
only the base. For every lane in both runs, each measurement the full run
took that the base lanes do not also take must be in the lean run too. A
lane whose own check vanished with the base - because it was reading one of
the base's frames without saying so - is named, and the mode fails.

WHICH LANES A CHANGE REACHES (BENCH-TIME rule 3, tools/ci/lane_map.py). With
--map DIR, run gives every lane its own GCOV_PREFIX under DIR/cov/<lane> and
preloads tools/verify/openlog.c into its engine, and when the queue is done
writes DIR/lane_map.json. It means something only on a coverage build - the
recipe is in lane_map.py. affected mode reads a map against the working tree
and says which lanes the change can reach, and why.

    lane_queue.py run --jobs N --local <local.sh> --log-dir <dir> --times <tsv> [--map DIR] stage...
    lane_queue.py compare <run dir A> <run dir B>
    lane_queue.py covers <full run dir> <lean run dir> [--base smoke,smokejo]
    lane_queue.py affected --map <lane_map.json> [--base REV]
"""
import argparse
import collections
import os
import re
import subprocess
import sys
import threading
import time

GROUPS = {"internallibs": ["internallibs", "internalpak", "internalimages"]}
REPO = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
VERDICT = re.compile(r"^=== ([a-z0-9]+) ===$")
RESULT = re.compile(r"^  (ok|FAILED) \((\d+)s\)$")
NOT_RUN = re.compile(r"^  NOT RUN")
MARGIN = re.compile(r"^margin: label=(\S+) measured=(\S+)")


def read_times(path):
    times = {}
    try:
        with open(path) as handle:
            for line in handle:
                parts = line.split()
                if len(parts) == 2 and parts[0].isdigit():
                    times[parts[1]] = int(parts[0])
    except OSError:
        pass
    return times


def write_times(path, times):
    tmp = path + ".tmp"
    with open(tmp, "w") as handle:
        for name, secs in sorted(times.items(), key=lambda kv: (-kv[1], kv[0])):
            handle.write("%d\t%s\n" % (secs, name))
    os.replace(tmp, path)


def jobs_of(stages):
    """The stages as jobs: dependent stages ride together, in list order."""
    wanted = list(stages)
    taken = set()
    jobs = []
    for stage in wanted:
        if stage in taken:
            continue
        members = [stage]
        if stage in GROUPS:
            members = [s for s in GROUPS[stage] if s in wanted]
        else:
            # a follower whose producer is in the list waits for it
            if any(stage in group and producer in wanted and producer != stage
                   for producer, group in GROUPS.items()):
                continue
        taken.update(members)
        jobs.append(members)
    return jobs


def parse_log(path):
    """Per stage: verdict and seconds, from local.sh's own lines."""
    results = collections.OrderedDict()
    margins = []
    current = None
    with open(path, errors="replace") as handle:
        for line in handle:
            line = line.rstrip("\n")
            match = VERDICT.match(line)
            if match:
                current = match.group(1)
                continue
            if current is None:
                continue
            match = RESULT.match(line)
            if match:
                results[current] = (match.group(1), int(match.group(2)))
                continue
            if NOT_RUN.match(line):
                results[current] = ("NOT RUN", 0)
                continue
            match = MARGIN.match(line)
            if match:
                margins.append((current, match.group(1), match.group(2)))
    return results, margins


def run(args):
    os.makedirs(args.log_dir, exist_ok=True)
    for name in os.listdir(args.log_dir):
        if name.startswith("lane-") and name.endswith(".log"):
            os.remove(os.path.join(args.log_dir, name))

    times = read_times(args.times)
    jobs = jobs_of(args.stages)

    def cost(job):
        # unknown is the longest: guessing short is the guess that costs the wall
        return sum(times.get(s, 10 ** 6) for s in job)

    pending = sorted(jobs, key=lambda job: -cost(job))
    lock = threading.Lock()
    results = collections.OrderedDict()
    margins = []
    done = [0]
    started = time.time()

    env = dict(os.environ)
    env["DF3_LOCAL_NO_BUILD"] = "1"
    if args.image_threads is not None:
        env["DF3_SMOKE_IMAGE_THREADS"] = str(args.image_threads)

    preload = None
    if args.map:
        os.makedirs(os.path.join(args.map, "cov"), exist_ok=True)
        preload = os.path.join(args.map, "openlog.so")
        subprocess.run(["cc", "-shared", "-fPIC", "-O2", "-o", preload,
                        os.path.join(REPO, "tools", "verify", "openlog.c"), "-ldl"], check=True)

    def env_of(job):
        """The lane's environment: its own coverage directory and open log when mapping."""
        if not args.map:
            return env
        top = os.path.join(args.map, "cov", job[0])
        if os.path.isdir(top):
            subprocess.run(["rm", "-rf", top], check=False)
        os.makedirs(top, exist_ok=True)
        mine = dict(env)
        mine["GCOV_PREFIX"] = top
        mine["GCOV_PREFIX_STRIP"] = "0"
        # On the engine alone, through the wrapper smoke_headless.sh already
        # has. A lane that sets DF3_SMOKE_WRAP itself (the replays) keeps its
        # own and is mapped by its functions only.
        mine["DF3_SMOKE_WRAP"] = "env LD_PRELOAD=%s DF3_OPENLOG=%s" % (
            preload, os.path.join(top, "opened.txt"))
        return mine

    def worker():
        while True:
            with lock:
                if not pending:
                    return
                job = pending.pop(0)
            if args.map and len(job) > 1:
                # Keep dependent stages serial on one worker, but give each stage
                # its own GCOV_PREFIX / openlog directory so every stage gets its
                # own entry in lane_map.json.
                for stage in job:
                    log = os.path.join(args.log_dir, "lane-%s.log" % stage)
                    t0 = time.time()
                    with open(log, "w") as handle:
                        proc = subprocess.run(["bash", args.local, stage], env=env_of([stage]),
                                              stdout=handle, stderr=subprocess.STDOUT)
                    secs = int(round(time.time() - t0))
                    found, found_margins = parse_log(log)
                    with lock:
                        if stage in found:
                            results[stage] = found[stage]
                        else:
                            results[stage] = ("FAILED", secs)
                        if proc.returncode != 0 and results[stage][0] == "ok":
                            results[stage] = ("FAILED", results[stage][1])
                        margins.extend(found_margins)
                        done[0] += 1
                        verdict, s = results[stage]
                        print("[%3d/%d] %4ds  %-7s %s" % (done[0], len(args.stages), s, verdict, stage),
                              flush=True)
                continue
            log = os.path.join(args.log_dir, "lane-%s.log" % job[0])
            t0 = time.time()
            with open(log, "w") as handle:
                proc = subprocess.run(["bash", args.local] + job, env=env_of(job),
                                      stdout=handle, stderr=subprocess.STDOUT)
            secs = int(round(time.time() - t0))
            found, found_margins = parse_log(log)
            with lock:
                for stage in job:
                    if stage in found:
                        results[stage] = found[stage]
                    else:
                        # local.sh stopped before the stage said anything:
                        # a failure, and the log says why
                        results[stage] = ("FAILED", secs if len(job) == 1 else 0)
                    if proc.returncode != 0 and results[stage][0] == "ok" and len(job) == 1:
                        results[stage] = ("FAILED", results[stage][1])
                margins.extend(found_margins)
                done[0] += len(job)
                for stage in job:
                    verdict, s = results[stage]
                    print("[%3d/%d] %4ds  %-7s %s" % (done[0], len(args.stages), s, verdict, stage),
                          flush=True)

    threads = [threading.Thread(target=worker) for _ in range(max(1, args.jobs))]
    for thread in threads:
        thread.start()
    for thread in threads:
        thread.join()
    wall = int(round(time.time() - started))

    for stage, (verdict, secs) in results.items():
        if verdict in ("ok", "FAILED") and secs > 0:
            times[stage] = secs
    write_times(args.times, times)

    with open(os.path.join(args.log_dir, "margins.tsv"), "w") as handle:
        for lane, label, measured in sorted(margins):
            handle.write("%s\t%s\t%s\n" % (lane, label, measured))
    with open(os.path.join(args.log_dir, "lanes.tsv"), "w") as handle:
        for stage, (verdict, secs) in sorted(results.items(), key=lambda kv: -kv[1][1]):
            handle.write("%d\t%s\t%s\n" % (secs, verdict, stage))

    total = sum(secs for _, secs in results.values())
    print()
    print("=== the queue: where the time went ===")
    for stage, (verdict, secs) in sorted(results.items(), key=lambda kv: -kv[1][1])[:15]:
        print("  %5ds  %s%s" % (secs, stage, "" if verdict == "ok" else "  (" + verdict + ")"))
    if len(results) > 15:
        print("  ... %d more in %s" % (len(results) - 15, os.path.join(args.log_dir, "lanes.tsv")))
    print("  %5ds  sum of the lanes" % total)
    print("  %5ds  WALL, %d workers, %.1f lanes at a time on average"
          % (wall, args.jobs, total / wall if wall else 0))

    if args.map:
        import lane_map
        lanes = [s for job in jobs for s in job]
        build = os.path.join(os.environ.get("DF3_LOCAL_BUILD_ROOT", ""), "release")
        doc = lane_map.build_map(lanes, os.path.join(args.map, "cov"), REPO, build,
                                 os.path.join(args.map, "lane_map.json"))
        print("lane map: %d functions, %d lanes -> %s" % (
            len(doc["functions"]), len(doc["lanes"]), os.path.join(args.map, "lane_map.json")))

    failed = [s for s, (v, _) in results.items() if v != "ok"]
    status = 0
    if failed:
        print("FAILED: %s" % " ".join(failed))
        print("  logs: %s/lane-<stage>.log" % args.log_dir)
        status = 1
    if args.budget > 0 and wall > args.budget:
        print("FAILED: budget - the wall was %ds and the budget is %ds (DF3_LANE_BUDGET)"
              % (wall, args.budget))
        status = 1
    if status == 0:
        print("all %d lanes passed, in %ds of a %ds budget" % (len(results), wall, args.budget))
    return status


def compare(args):
    def load(path):
        values = {}
        with open(os.path.join(path, "margins.tsv")) as handle:
            for line in handle:
                lane, label, measured = line.rstrip("\n").split("\t")
                values.setdefault((lane, label), []).append(measured)
        return values

    a, b = load(args.a), load(args.b)
    moved = [(k, a[k], b[k]) for k in sorted(set(a) & set(b)) if a[k] != b[k]]
    only = sorted(set(a) ^ set(b))
    for (lane, label), va, vb in moved:
        print("moved  %-22s %-50s %s -> %s" % (lane, label, ",".join(va), ",".join(vb)))
    for lane, label in only:
        print("one side only  %-22s %s" % (lane, label))
    print("%d measurement(s) in both, %d moved, %d on one side only"
          % (len(set(a) & set(b)), len(moved), len(only)))
    return 1 if moved else 0


def load_labels(path):
    labels = collections.defaultdict(set)
    with open(os.path.join(path, "margins.tsv")) as handle:
        for line in handle:
            lane, label, _ = line.rstrip("\n").split("\t")
            labels[lane].add(label)
    return labels


def covers(args):
    full, lean = load_labels(args.full), load_labels(args.lean)
    base = set()
    for lane in args.base.split(","):
        base |= full.get(lane, set())
    lost_any = 0
    checked = 0
    for lane in sorted(set(full) & set(lean)):
        if lane in args.base.split(","):
            continue
        own = full[lane] - base
        lost = sorted(own - lean[lane])
        checked += 1
        if lost:
            lost_any += 1
            print("LOST  %-22s %d of its own %d: %s" % (lane, len(lost), len(own), ", ".join(lost[:4])
                  + (" ..." if len(lost) > 4 else "")))
    missing = sorted(set(full) - set(lean) - set(args.base.split(",")))
    for lane in missing:
        print("NOT IN THE LEAN RUN  %s" % lane)
    print("%d lane(s) compared, %d lost a measurement of their own, %d not in the lean run"
          % (checked, lost_any, len(missing)))
    return 1 if lost_any else 0


def affected(args):
    import json
    import lane_map
    with open(args.map) as handle:
        doc = json.load(handle)
    lanes, reasons = lane_map.affected(doc, REPO, list(doc["lanes"]), args.base)
    for why, named in reasons:
        print("%-70s %s" % (why, " ".join(named) if named else "-"))
    print("AFFECTED %d of %d: %s" % (len(lanes), len(doc["lanes"]), " ".join(lanes)))
    return 0


def main():
    parser = argparse.ArgumentParser(description=__doc__,
                                     formatter_class=argparse.RawDescriptionHelpFormatter)
    sub = parser.add_subparsers(dest="mode", required=True)
    r = sub.add_parser("run")
    r.add_argument("--jobs", type=int, required=True)
    r.add_argument("--local", required=True)
    r.add_argument("--log-dir", required=True)
    r.add_argument("--times", required=True)
    r.add_argument("--budget", type=int, default=int(os.environ.get("DF3_LANE_BUDGET", "900")))
    r.add_argument("--image-threads", type=int, default=None)
    r.add_argument("--map", default=None)
    r.add_argument("stages", nargs="+")
    c = sub.add_parser("compare")
    c.add_argument("a")
    c.add_argument("b")
    v = sub.add_parser("covers")
    v.add_argument("full")
    v.add_argument("lean")
    v.add_argument("--base", default="smoke,smokejo")
    a = sub.add_parser("affected")
    a.add_argument("--map", required=True)
    a.add_argument("--base", default=None)
    args = parser.parse_args()
    if args.mode == "affected":
        return affected(args)
    if args.mode == "run":
        return run(args)
    if args.mode == "covers":
        return covers(args)
    return compare(args)


if __name__ == "__main__":
    sys.exit(main())
