#!/bin/bash
# The updater must run code only from a release signed by the pinned key.
# Works in a temporary folder with throwaway keys and local repositories; no network.
set -euo pipefail
root=$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)
work=$(mktemp -d "${TMPDIR:-/tmp}/corsairs-release-test.XXXXXX")
trap 'rm -rf "$work"' EXIT
export GIT_CONFIG_GLOBAL="$work/gitconfig" GIT_CONFIG_NOSYSTEM=1 HOME="$work/home"
mkdir -p "$HOME"
git config --global user.name test; git config --global user.email test@example.invalid
git config --global init.defaultBranch release; git config --global advice.detachedHead false
for name in good evil; do ssh-keygen -q -t ed25519 -N '' -C "$name" -f "$work/$name"; done
fingerprint=$(ssh-keygen -lf "$work/good.pub" | awk '{print $2}')
public=$(cut -d' ' -f1,2 "$work/good.pub")

# Fake game sources: the marker file appears if anything from the checkout is executed.
src="$work/src"; git init -q "$src"
mkdir -p "$src/tools" "$src/experiments/native-metal/inputs"
echo '{}' > "$src/experiments/native-metal/inputs/manifest.json"
printf 'import os, pathlib, sys\npathlib.Path(os.environ["MARKER"]).touch()\nsys.exit(3)\n' > "$src/tools/prepare_metal_inputs.py"
git -C "$src" add -A
commit() { # DATE [git options]
    local when="$1"; shift
    GIT_AUTHOR_DATE="$when +0000" GIT_COMMITTER_DATE="$when +0000" \
        git -C "$src" -c gpg.format=ssh "$@" commit -q --allow-empty -m "$when"
}
sign() { echo -c commit.gpgsign=true -c "user.signingkey=$work/$1"; }
commit 1700000000 $(sign good); git -C "$src" branch old
commit 1800000000 $(sign good); git -C "$src" branch trusted
commit 1800000100; git -C "$src" branch unsigned
git -C "$src" checkout -q --detach trusted; commit 1800000200 $(sign evil); git -C "$src" branch other-key
# A good signature copied onto changed content.
git -C "$src" cat-file commit trusted | sed 's/^author test/author fake/' \
    | git -C "$src" hash-object -t commit -w --stdin | xargs git -C "$src" branch tampered

updater="$work/update.sh"
sed -e "s|^REPO_URL=.*|REPO_URL=\"file://$src\"|" -e "s|^RELEASE_KEY=.*|RELEASE_KEY=\"$public\"|" \
    -e "s|^RELEASE_KEY_FINGERPRINT=.*|RELEASE_KEY_FINGERPRINT=\"$fingerprint\"|" \
    -e "s|^DEFAULT_APP=.*|DEFAULT_APP=\"$work/Game.app\"|" \
    "$root/experiments/native-metal/update-corsairs.sh" > "$updater"
app="$work/Game.app"; mkdir -p "$app/Contents/Resources"
bundle=$(sed -n 's/^BUNDLE_ID="\(.*\)"/\1/p' "$updater")
/usr/libexec/PlistBuddy -c "Add :CFBundleIdentifier string $bundle" "$app/Contents/Info.plist" >/dev/null
echo '{"git_commit": "", "commit_time": 1750000000}' > "$app/Contents/Resources/build-info.json"

failures=0
check() { # NAME BRANCH EXPECTED(run|stop)
    local got=stop
    git -C "$src" branch -f release "$2"; rm -f "$work/marker"
    MARKER="$work/marker" bash "$updater" --app "$app" > "$work/log" 2>&1 < /dev/null || true
    [[ -e "$work/marker" ]] && got=run
    if [[ "$got" == "$3" ]] && { [[ "$3" == run ]] || grep -q 'СТОП' "$work/log"; }; then echo "PASS $1"
    else echo "FAIL $1 (expected $3, got $got)"; tail -5 "$work/log"; failures=$((failures + 1)); fi
}
git -C "$src" checkout -q --detach
cache="$HOME/.cache/corsairs-remaster-updater"
for state in "first download" "existing copy"; do
    for row in unsigned:stop other-key:stop tampered:stop old:stop trusted:run; do
        [[ "$state" == "first download" ]] && rm -rf "$cache"
        check "$state: ${row%%:*}" "${row%%:*}" "${row##*:}"
    done
done
exit "$failures"
