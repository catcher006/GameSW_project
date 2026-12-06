"""Summarize existing game frame-profile CSVs without filtering long frames."""
import argparse
import csv
import json
import math
import statistics
from pathlib import Path


def distribution(values):
    values = sorted(values)
    if not values:
        raise ValueError("No samples")
    return dict(n=len(values), minimum=values[0], median=statistics.median(values),
                maximum=values[-1], stdev=statistics.pstdev(values))


def frame_stats(rows):
    starts = [float(row["seconds"]) for row in rows]
    times = sorted(1000*(b-a) for a,b in zip(starts,starts[1:]))
    if not times or times[0] <= 0:
        raise ValueError("Frame start times must be strictly increasing")
    slow_count = math.ceil(len(times)/100)
    result = distribution(times)
    result.update(fps=1000/statistics.mean(times), low1_fps=1000/statistics.mean(times[-slow_count:]),
                  p95_ms=times[math.ceil(.95*len(times))-1], p99_ms=times[math.ceil(.99*len(times))-1],
                  over_ms={str(t):sum(v>t for v in times) for t in (16.67,33.33,50,100,250)})
    if "events_ms" in rows[0]:
        worst = max(rows,key=lambda r:float(r["events_ms"]))
        result["worst_event"] = {k:float(worst[k]) for k in
            ("seconds","events_ms","event_glfw_poll_ms","event_wndproc_ms","event_max_message_ms",
             "event_max_msg","event_max_window","event_queue_messages") if k in worst}
    return result


if __name__=="__main__":
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument("profiles",nargs="+",type=Path)
    parser.add_argument("--from-seconds",type=float,default=2)
    parser.add_argument("--to-seconds",type=float,default=12)
    args=parser.parse_args()
    trials=[]
    for path in args.profiles:
        with path.open() as stream:
            rows=[r for r in csv.DictReader(stream) if args.from_seconds<=float(r["seconds"])<args.to_seconds]
        trials.append(dict(profile=str(path),**frame_stats(rows)))
    aggregate={k:distribution(t[k] for t in trials) for k in ("fps","low1_fps","p95_ms","p99_ms","maximum")}
    print(json.dumps(dict(trials=trials,aggregate=aggregate),indent=2))
