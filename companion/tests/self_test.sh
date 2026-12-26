#!/bin/bash
# Runs the companion app with a fake tool and a socket in a new folder. It opens no window.
#
#     companion/tests/self_test.sh "<path>/GrooveLM Companion.app/Contents/MacOS/GrooveLM Companion"
set -u
app=$1
folder=$(mktemp -d /tmp/octet-XXXXXX) || exit 1 # short, because the path of a socket has 103 characters at most
trap 'rm -rf "$folder"' EXIT

fail() {
    echo "$1"
    exit 1
}

# Checks the exit code, the output and that the app removed its socket.
expect() { # exit code, text, options of the app
    local code=$1 text=$2 output status
    shift 2
    output=$("$app" "$@" 2>&1)
    status=$?
    echo "$output"
    [ "$status" -eq "$code" ] || fail "The exit code is $status, not $code."
    [[ "$output" == *"$text"* ]] || fail "The output does not have the text: $text"
    [ ! -S "$folder/s" ] || fail "The socket is still there."
}

cat > "$folder/agy" << 'TOOL'
#!/bin/sh
case "$1" in
models) printf 'pro-3   Pro 3 (High)\nflash  Flash\n' ;;
--version)
    sleep 30 & # for example a program that looks for updates. The app must not wait for it
    echo 'agy version v1.5.2, build 7'
    ;;
*) exit 1 ;;
esac
TOOL
cat > "$folder/signed-out" << 'TOOL'
#!/bin/sh
echo 'Error: authentication required' >&2
exit 1
TOOL
cat > "$folder/slow" << 'TOOL'
#!/bin/sh
echo $$ > "$(dirname "$0")/slow.pid"
exec sleep 30
TOOL
chmod +x "$folder/agy" "$folder/signed-out" "$folder/slow"

# The temporary folders of the app. No process has the number of the old folder.
export TMPDIR="$folder/tmp"
old="$TMPDIR/octet-companion-99999999-abcdef"
mkdir -p "$old/work" "$TMPDIR/octet-abcdef"

expect 0 "Self-test passed: Antigravity, version 1.5.2, connected, 2 models" \
    --self-test --socket "$folder/s" --tool "$folder/agy"
expect 0 "version not known, not signed in" --self-test --socket "$folder/s" --tool "$folder/signed-out"
expect 0 "version not known, not connected" --self-test --socket "$folder/s" --tool "$folder/missing"
expect 1 "Self-test failed: " --self-test --socket "$folder/$(printf 'x%.0s' {1..120})" --tool "$folder/agy"
expect 2 "need --socket and --tool" --self-test
[ ! -e "$old" ] || fail "The folder of an old companion is still there."
[ -d "$TMPDIR/octet-abcdef" ] || fail "The app removed a folder of a different program."

# A signal stops the app, its tool and its temporary folder, as Quit does.
for signal in TERM INT; do
    rm -f "$folder/slow.pid"
    set -m # without this, a shell starts a program in the background with SIGINT off
    "$app" --self-test --socket "$folder/s" --tool "$folder/slow" > /dev/null 2>&1 &
    companion=$!
    set +m
    for ((i = 0; i < 1000; ++i)); do
        [ -s "$folder/slow.pid" ] && break
        sleep 0.01
    done
    [ -s "$folder/slow.pid" ] || fail "The app did not start the slow tool."
    kill -"$signal" "$companion"
    wait "$companion"
    status=$?
    [ "$status" -eq 1 ] || fail "After SIG$signal, the exit code is $status, not 1."
    ! kill -0 "$(cat "$folder/slow.pid")" 2> /dev/null || fail "After SIG$signal, the tool still runs."
    [ ! -S "$folder/s" ] || fail "After SIG$signal, the socket is still there."
    [ -z "$(ls "$TMPDIR" | grep octet-companion-)" ] || fail "After SIG$signal, a temporary folder is still there."
done
echo "All checks passed."
