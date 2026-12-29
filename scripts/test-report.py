#!/usr/bin/env python3
"""Run local test suites, retain logs, and print a compact summary."""
import argparse
import json
import re
import subprocess
import time
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
PROJECT = "Table"
SUITES = (
    ("C", "test-c-local"),
    ("C++", "test-cpp"),
    ("Go", "test-go"),
    ("Rust", "test-rust"),
    ("Python", "test-python-local"),
    ("JavaScript", "test-javascript-local"),
)


def run_suite(name, target, make, logs, verbose):
    log = logs / (target + ".log")
    start = time.monotonic()
    with log.open("w", encoding="utf-8") as output:
        try:
            with subprocess.Popen([make, "--no-print-directory", target], cwd=ROOT,
                                  stdout=subprocess.PIPE, stderr=subprocess.STDOUT,
                                  text=True, encoding="utf-8", errors="replace") as process:
                for line in process.stdout:
                    output.write(line)
                    if verbose:
                        print(line, end="", flush=True)
                status = process.wait()
        except OSError as error:
            output.write(str(error) + "\n")
            status = 1
    skipped = []
    if name in ("C", "C++"):
        for line in log.read_text(encoding="utf-8").splitlines():
            match = re.search(r"Test\s+#\d+:\s+(\S+).*\*\*\*Skipped", line)
            if match:
                skipped.append(match.group(1))
    seconds = time.monotonic() - start
    result = {"name": name, "target": target, "status": "PASS" if status == 0 else "FAIL",
              "seconds": round(seconds, 3), "exit_code": status, "skipped": skipped, "log": str(log)}
    suffix = f"  (skipped: {', '.join(skipped)})" if skipped else ""
    print(f" {name:<16} {result['status']:<5} {seconds:>7.1f}s{suffix}", flush=True)
    if status and not verbose:
        print(f"  Failure log: {log}", flush=True)
        print("\n".join(log.read_text(encoding="utf-8").splitlines()[-30:]), flush=True)
    return result


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--make", default="make")
    parser.add_argument("--verbose", action="store_true")
    args = parser.parse_args()
    logs = ROOT / "build/tests/logs"
    logs.mkdir(parents=True, exist_ok=True)
    print(f"{PROJECT} Test Suite", flush=True)
    results = [run_suite(name, target, args.make, logs, args.verbose) for name, target in SUITES]
    count = sum(len(list((ROOT / "tests/fixtures/spec" / mode / group).glob("*." + mode))) for mode in ("csv", "tsv") for group in ("valid", "invalid", "canonical", "limits"))
    passed = count > 0 and all(result["status"] == "PASS" for result in results)
    report = {"status": "PASS" if passed else "FAIL", "suites": results, "fixture_sources": count}
    (logs / "results.json").write_text(json.dumps(report, indent=2) + "\n", encoding="utf-8")
    print(f" Fixtures         {count} shared sources, {len(SUITES)} test targets")
    print(f" Result           {report['status']}\n Logs             {logs}", flush=True)
    return 0 if passed else 1


if __name__ == "__main__":
    raise SystemExit(main())
