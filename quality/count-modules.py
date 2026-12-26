#!/usr/bin/env python3
"""Counts the sound modules (F8) in the tracks of one agent.

    python3 quality/count-modules.py quality/results-16/<name> prompts-modules.tsv

For each prompt, it uses the repair if results.tsv says that only the repair passed, or else the first answer. It
prints one line for each track and a summary, and writes modules.tsv into the result folder."""
import collections
import csv
import json
import pathlib
import re
import sys

MODULE = re.compile(r"\b(?:syn|res|fx)_[a-z]+\b|\blpgate\b")


def modules_of(code):
    code = re.sub(r";.*|//.*", "", re.sub(r"/\*.*?\*/", "", code, flags=re.S))
    return sorted(set(MODULE.findall(code)))


def main():
    folder = pathlib.Path(sys.argv[1])
    prompts = pathlib.Path(__file__).parent / (sys.argv[2] if len(sys.argv) > 2 else "prompts.tsv")
    results = folder / "results.tsv"
    states = {}
    if results.exists():
        states = {row["number"]: row for row in csv.DictReader(results.open(), delimiter="\t")}
    rows, uses = [], collections.Counter()
    for prompt in csv.DictReader(prompts.open(), delimiter="\t"):
        number = prompt["number"]
        state = states.get(number, {})
        attempt = "repair" if state.get("first") != "pass" and state.get("repair") == "pass" else "first"
        file = folder / attempt / f"{number}.json"
        if not file.exists():
            continue
        track = json.loads(file.read_text())
        voice, fx = modules_of(track.get("voice", "")), modules_of(track.get("fx", ""))
        uses.update(set(voice + fx))
        rows.append((number, prompt["group"], state.get("result", "-"), voice, fx, prompt["prompt"]))
    with (folder / "modules.tsv").open("w") as out:
        out.write("number\tgroup\tresult\tvoice\tfx\n")
        for number, group, result, voice, fx, text in rows:
            out.write(f"{number}\t{group}\t{result}\t{' '.join(voice) or '-'}\t{' '.join(fx) or '-'}\n")
            print(f"{number} {group:10} {result:4} {' '.join(voice) or '-':34} | {' '.join(fx) or '-':24} | {text[:60]}")
    source = sum(any(m.startswith("syn_") for m in row[3]) for row in rows)
    every = sum(bool(row[3] or row[4]) for row in rows)
    print(f"\nTracks: {len(rows)}. With a module: {every}. With a module as the sound source: {source}. "
          f"With a module in the effect: {sum(bool(row[4]) for row in rows)}. Without: {len(rows) - every}.")
    for name, count in uses.most_common():
        print(f"  {name:14} {count}")


if __name__ == "__main__":
    main()
