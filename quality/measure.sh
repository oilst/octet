#!/bin/bash
# Checks and renders the tracks of one agent. Each agent is measured with this script, so the results are
# comparable.
#
#     quality/measure.sh quality/results-16/<name> [prompt file]
#
# Without a prompt file, it uses prompts.tsv, or prompts-modules.tsv if the folder has the first track of that list.
#
# A track in quality/results-16 must have 16 knobs. The folder quality/results has the older tracks with 4 knobs.
# It reads first/NN.json and repair/NN.json, and writes results.tsv, messages/ and wav/. You can run it again.
set -u
here=$(cd "$(dirname "$0")" && pwd)
render=$here/../build/core/tools/octet_render
[ -x "$render" ] || { echo "Build octet_render first. See quality/README.md." >&2; exit 2; }
[ $# -ge 1 ] && [ $# -le 2 ] && [ -d "$1/first" ] ||
    { echo "Use: quality/measure.sh quality/results-16/<name> [prompt file]" >&2; exit 2; }
prompts=prompts.tsv
[ -f "$1/first/101.json" ] && prompts=prompts-modules.tsv
prompts=${2:-$prompts}
[ -f "$prompts" ] || prompts=$here/$prompts # a name without a folder is a file of this folder
[ -f "$prompts" ] || { echo "There is no file $prompts." >&2; exit 2; }
prompts=$(cd "$(dirname "$prompts")" && pwd)/$(basename "$prompts")
cd "$1" || exit 2
# The app refuses an answer with 4 knobs, so such a track must not count as good.
case $(pwd -P)/ in */quality/results-16/*) knobs="--knobs 16" ;; *) knobs= ;; esac

# The first measurement of an attempt saves its checksums. A later change is then visible. This finds mistakes. It
# cannot find an agent that removes the checksums.
freeze() { # attempt
    ls "$1"/*.json > /dev/null 2>&1 || return 0
    if [ ! -f "$1.sha256" ]; then
        shasum -a 256 "$1"/*.json > "$1.sha256"
    elif ! shasum -a 256 --check --quiet "$1.sha256" ||
            [ "$(ls "$1"/*.json | wc -l)" -ne "$(wc -l < "$1.sha256")" ]; then
        echo "The files in $1/ changed after their first measurement. Restore them. If you cannot, write it in" \
            "SUMMARY.md and tell your user." >&2
        exit 1
    fi
}
ls first/*.json > /dev/null 2>&1 || { echo "There are no files in first/." >&2; exit 1; }
freeze first
freeze repair

rm -rf messages wav
mkdir -p messages wav
printf 'number\tgroup\tfirst\trepair\tresult\n' > results.tsv

# Prints "pass", "fail" or "missing". The reason of a failure is the last line of the message file.
check() { # attempt number tempo group scale
    local message=messages/$2-$1.txt kind='(pitched|drums)'
    if [ ! -f "$1/$2.json" ]; then
        echo "There is no file $1/$2.json." > "$message"
        echo missing
        return
    fi
    if ! "$render" --check "$1/$2.json" --tempo "$3" $knobs > "$message" 2>&1; then
        echo fail
        return
    fi
    # The first line of the message is, for example, "Dub chords: pitched, 4 bars, 24 notes, C minor".
    [ "$4" = drums ] && kind=drums
    if head -1 "$message" | grep -qE ": $kind, 4 bars, [0-9]+ notes, $5\$"; then
        echo pass
    else
        echo "The track does not agree with its row. It must have 4 bars and the scale $5, and a track of the group" \
            "drums must have \"pitched\": false." >> "$message"
        echo fail
    fi
}

total=0 first_passes=0 passes=0
while IFS=$'\t' read -r number group tempo root mode prompt; do
    [ "$number" = number ] && continue
    first=$(check first "$number" "$tempo" "$group" "$root $mode")
    repair=- good=
    if [ "$first" = pass ]; then
        good=first
        first_passes=$((first_passes + 1))
    else
        repair=$(check repair "$number" "$tempo" "$group" "$root $mode")
        [ "$repair" = pass ] && good=repair
    fi
    result=fail
    if [ -n "$good" ] && "$render" --part "$good/$number.json" --tempo "$tempo" -o "wav/$number.wav" \
            > "messages/$number-render.txt" 2>&1; then
        result=pass
        passes=$((passes + 1))
    fi
    printf '%s\t%s\t%s\t%s\t%s\n' "$number" "$group" "$first" "$repair" "$result" >> results.tsv
    if [ "$first" != pass ]; then
        last=first
        [ "$repair" = missing ] || last=repair
        [ "$result" = pass ] && reason= || reason=$(tail -1 "messages/$number-$last.txt")
        echo "$number: first $first, repair $repair. $reason"
    fi
    total=$((total + 1))
done < "$prompts"
echo "First attempt: $first_passes of $total passed. After one repair: $passes of $total passed."
