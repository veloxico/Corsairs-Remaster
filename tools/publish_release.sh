#!/bin/bash
# Add a signed release commit on top of the current, clean branch. Pushes nothing.
# The installed updater accepts only commits signed by this key.
set -euo pipefail
repo=$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)
key="${CORSAIRS_RELEASE_KEY:-$HOME/.ssh/corsairs_release_ed25519}"
updater="$repo/experiments/native-metal/update-corsairs.sh"
cd "$repo"

fail() { echo "publish_release: $1" >&2; exit 1; }
[[ -f "$key" ]] || fail "signing key not found"
[[ -z "$(git status --porcelain)" ]] || fail "commit or discard local changes first"
[[ -z "$(git submodule status --recursive | grep -v '^ ' || true)" ]] || fail "submodules do not match the commit"
branch=$(sed -n 's/^UPDATE_BRANCH="\([^"]*\)".*/\1/p' "$updater")
grep -q "/commits/$branch\"" "$repo/experiments/native-metal/engine/src/libs/core/src/game_updater.cpp" \
    || fail "the game and the updater follow different branches"
if git rev-parse -q --verify "refs/remotes/fork/$branch" >/dev/null; then
    git merge-base --is-ancestor "refs/remotes/fork/$branch" HEAD || fail "HEAD does not contain the previous release"
fi
python3 tools/prepare_metal_inputs.py --check >/dev/null
tools/test_release_signature.sh

# Sign a detached commit object first; the branch moves only if the updater accepts it.
release=$(git -c gpg.format=ssh -c gpg.ssh.program=/usr/bin/ssh-keygen -c user.signingkey="$key" \
    commit-tree -S -p HEAD -m "release: ${1:-$(date +%Y.%m.%d)}" 'HEAD^{tree}')
bash "$updater" --verify-commit "$repo" "$release" || fail "the installed updater would reject this signature"
git merge -q --ff-only "$release"
echo "Ready: $(git rev-parse --short HEAD). Push it to $(git branch --show-current) and $branch."
