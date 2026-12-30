#!/usr/bin/env python3
"""
End-to-end job completion benchmark for the C++ HTTP Server.
Submits POST /jobs requests and polls GET /jobs/<id> until finished.
"""

import argparse
import csv
import http.client
import json
import random
import socket
import statistics
import time


def expected_fib(n: int) -> int:
    a, b = 0, 1
    for _ in range(n):
        a, b = b, a + b
    return a


def percentile(sorted_vals: list[float], p: float) -> float:
    if not sorted_vals:
        return 0.0
    k = (len(sorted_vals) - 1) * (p / 100.0)
    f = int(k)
    c = min(f + 1, len(sorted_vals) - 1)
    return sorted_vals[f] + (k - f) * (sorted_vals[c] - sorted_vals[f])


def run_benchmark(
    host: str,
    port: int,
    num_jobs: int,
    fixed_n: int | None,
    timeout: float,
    poll_interval_ms: float,
    csv_path: str | None,
) -> None:
    latencies_ms: list[float] = []
    poll_counts: list[int] = []
    timeouts = 0
    errors = 0
    mismatches = 0

    conn = http.client.HTTPConnection(host, port, timeout=timeout)

    for i in range(num_jobs):
        n = fixed_n if fixed_n is not None else random.randint(1, 46)
        body = json.dumps({"n": n})
        headers = {"Content-Type": "application/json"}

        start = time.perf_counter()
        polls = 0

        try:
            # 1. Submit job
            conn.request("POST", "/jobs", body=body, headers=headers)
            resp = conn.getresponse()
            raw = resp.read()

            if resp.status != 201:
                errors += 1
                conn.close()
                conn = http.client.HTTPConnection(host, port, timeout=timeout)
                continue

            job_id = json.loads(raw)["id"]

            # 2. Poll until finished
            while True:
                polls += 1
                conn.request("GET", f"/jobs/{job_id}")
                poll_resp = conn.getresponse()
                poll_raw = poll_resp.read()

                if poll_resp.status != 200:
                    errors += 1
                    break

                data = json.loads(poll_raw)
                if data.get("status") == "finished":
                    elapsed_ms = (time.perf_counter() - start) * 1000.0
                    latencies_ms.append(elapsed_ms)
                    poll_counts.append(polls)

                    if data.get("result") != expected_fib(n):
                        mismatches += 1
                    break

                if (time.perf_counter() - start) > timeout:
                    timeouts += 1
                    conn.close()
                    conn = http.client.HTTPConnection(host, port, timeout=timeout)
                    break

                if poll_interval_ms > 0:
                    time.sleep(poll_interval_ms / 1000.0)

        except (socket.timeout, TimeoutError):
            timeouts += 1
            conn.close()
            conn = http.client.HTTPConnection(host, port, timeout=timeout)
        except (http.client.HTTPException, OSError, json.JSONDecodeError) as exc:
            errors += 1
            print(f"[job {i}] error: {exc}")
            conn.close()
            conn = http.client.HTTPConnection(host, port, timeout=timeout)

    conn.close()

    latencies_ms.sort()
    print("\n=== End-to-End Job Benchmark Results ===")
    print(f"Attempted jobs : {num_jobs}")
    print(f"Completed jobs : {len(latencies_ms)}")
    print(f"Timeouts       : {timeouts}")
    print(f"Errors         : {errors}")
    print(f"Fib mismatches : {mismatches}")

    if latencies_ms:
        print(f"Avg polls/job  : {statistics.mean(poll_counts):.2f}")
        print(f"Min latency    : {latencies_ms[0]:.3f} ms")
        print(f"p50 latency    : {percentile(latencies_ms, 50):.3f} ms")
        print(f"p95 latency    : {percentile(latencies_ms, 95):.3f} ms")
        print(f"p99 latency    : {percentile(latencies_ms, 99):.3f} ms")
        print(f"Max latency    : {latencies_ms[-1]:.3f} ms")

    if csv_path and latencies_ms:
        with open(csv_path, "w", newline="") as f:
            writer = csv.writer(f)
            writer.writerow(["latency_ms", "polls"])
            for lat, p in zip(latencies_ms, poll_counts):
                writer.writerow([f"{lat:.4f}", p])
        print(f"Saved raw latencies to {csv_path}")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description="Benchmark C++ HTTP server job completion.")
    parser.add_argument("--host", default="127.0.0.1")
    parser.add_argument("--port", type=int, default=8080)
    parser.add_argument("--jobs", type=int, default=500, help="Number of jobs to submit")
    parser.add_argument("--n", type=int, default=None, help="Fixed Fibonacci n (default: random 1-46)")
    parser.add_argument("--timeout", type=float, default=2.0, help="Socket/job timeout in seconds")
    parser.add_argument("--poll-ms", type=float, default=0.0, help="Sleep between GET polls in ms")
    parser.add_argument("--csv", default=None, help="Optional CSV output path for Matplotlib")
    args = parser.parse_args()

    run_benchmark(
        host=args.host,
        port=args.port,
        num_jobs=args.jobs,
        fixed_n=args.n,
        timeout=args.timeout,
        poll_interval_ms=args.poll_ms,
        csv_path=args.csv,
    )