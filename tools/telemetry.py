#!/usr/bin/env python3
"""Record the telemetry of one or more cubes and print what happened.

    tools/telemetry.py 60 cube1.local cube2.local

Polls GET /telemetry of every cube for the given number of seconds, writes
each cube's frames to <out>/<cube>.csv with the PC's clock in an extra
first column, then prints a timeline of events on all cubes.
"""

import argparse
import csv
import pathlib
import threading
import time
import urllib.request

FLAGS = ["imu", "moving", "still", "knock", "heard", "double_tap", "leader", "sorting"]
STATES = ["apart", "open", "closing"]
FACES = ["Left", "Right", "Back", "Front", "Bottom", "Top"]


def record(host, seconds, rows, problems):
    after, offset, best = 0, None, 1e9
    end = time.time() + seconds
    while time.time() < end:
        start = time.time()
        try:
            url = f"http://{host}/telemetry?after={after}"
            with urllib.request.urlopen(url, timeout=3) as reply:
                head = reply.readline().decode()
                got = time.time()
                lines = reply.read().decode().splitlines()
        except OSError as error:
            problems.append((start, host, f"no answer: {error}"))
            time.sleep(1)
            continue
        now = int(head.split("=")[1]) / 1000
        new = [{k: int(v) for k, v in row.items()} for row in csv.DictReader(lines)]
        if rows and now < rows[-1]["ms"] / 1000:
            problems.append((start, host, f"restarted, up {now:.1f} s"))
            after, best = 0, 1e9
        # The quickest answer gives the best match of the two clocks.
        if got - start < best:
            best, offset = got - start, (start + got) / 2 - now
        if new:
            if after and new[0]["seq"] > after + 1:
                problems.append((start, host, f"missed {new[0]['seq'] - after - 1} frames"))
            after = new[-1]["seq"]
            rows.extend({"time": offset + row["ms"] / 1000, **row} for row in new)
        time.sleep(1)


def events(host, rows):
    last = None
    for row in rows:
        t = row["time"]
        on = {name for bit, name in enumerate(FLAGS) if row["flags"] >> bit & 1}
        if "knock" in on:
            jolt = ", ".join(f"{row[k] / 1000:.2f}" for k in ("jx_mg", "jy_mg", "jz_mg"))
            yield t, host, f"knock ({jolt}) g, jump {row['jump_mg'] / 1000:.2f} g"
        if "double_tap" in on:
            yield t, host, "double tap"
        if last:
            was = {name for bit, name in enumerate(FLAGS) if last["flags"] >> bit & 1}
            for name in ("imu", "sorting"):
                if (name in on) != (name in was):
                    yield t, host, f"{name} {'on' if name in on else 'off'}"
            if row["state"] != last["state"]:
                text = f"{STATES[last['state']]} -> {STATES[row['state']]}"
                if row["state"]:
                    text += f", {FACES[row['face']]}, agree {row['agree_pct']} %"
                motion = " ".join(sorted(on & {"moving", "still", "leader"}))
                yield t, host, f"{text}; {row['particles']} particles, {row['guests']} guests; {motion}"
        last = row


def main():
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument("seconds", type=float)
    parser.add_argument("hosts", nargs="+")
    parser.add_argument("--out", type=pathlib.Path, default=pathlib.Path("telemetry"))
    args = parser.parse_args()
    args.out.mkdir(parents=True, exist_ok=True)

    data = {host: [] for host in args.hosts}
    timeline = []
    threads = [
        threading.Thread(target=record, args=(host, args.seconds, rows, timeline))
        for host, rows in data.items()
    ]
    for thread in threads:
        thread.start()
    for thread in threads:
        thread.join()

    for host, rows in data.items():
        if not rows:
            print(f"{host}: nothing recorded")
            continue
        with open(args.out / f"{host}.csv", "w", newline="") as file:
            writer = csv.DictWriter(file, rows[0].keys())
            writer.writeheader()
            writer.writerows(rows)
        timeline.extend(events(host, rows))
        frame = sorted(row["frame_us"] for row in rows)
        span = rows[-1]["time"] - rows[0]["time"]
        print(
            f"{host}: {len(rows)} frames, {len(rows) / max(span, 0.001):.1f} fps, "
            f"frame {frame[len(frame) // 2] / 1000:.1f} ms median, {frame[-1] / 1000:.1f} ms worst"
        )
    timeline.sort()
    if timeline:
        zero = timeline[0][0]
        for t, host, text in timeline:
            print(f"{t - zero:8.2f}  {host:<16} {text}")


if __name__ == "__main__":
    main()
