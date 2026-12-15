#!/usr/bin/env bash
# Publishes Supermodel for PS5 on GitHub after ps5/build.sh, as StubStation-PS5's tools/station/release-one.sh does for
# the Station apps: a release v<version> of JJBurtenshaw/Supermodel-PS5 with dist/Supermodel-PS5-v<version>.zip and its
# .sha256 attached, its notes from ps5/release-notes.md, made the repository's latest release. A release already
# published keeps its notes, gets this build's zip and is made the latest.
#
#   ps5/build.sh && ps5/release.sh
#
# Settings (environment variables, all optional):
#   SM_REPO   the GitHub repository  (default: JJBurtenshaw/Supermodel-PS5)
#   DELETE_OLD=1  delete the older v* releases and their tags once the new one is out (they are kept otherwise; the
#                 PS5 OpenGL SDK releases are never touched)
#
# What is published is what is on GitHub's main: this checkout must be on main, committed and pushed.
# Needs: gh, signed in (gh auth login).
set -euo pipefail
repo=$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)
SM_REPO=${SM_REPO:-JJBurtenshaw/Supermodel-PS5}
die() { printf '\n\033[31mERROR:\033[0m %s\n' "$*" >&2; exit 1; }
step() { printf '\n\033[1m==> %s\033[0m\n' "$*"; }

step "Checking"
command -v gh > /dev/null || die "gh is missing: sudo apt install gh, then gh auth login"
gh auth status > /dev/null 2>&1 || die "gh isn't signed in: gh auth login"
cd "$repo"
[[ -z ${RC:-}${BETA:-} ]] || die "RC or BETA is set: candidates and betas go on the console, not on GitHub"
[[ $(git branch --show-current) == main ]] || die "this checkout isn't on main (git switch main && git pull --ff-only)"
[[ -z $(git status --porcelain --untracked-files=no) ]] ||
  die "this checkout has uncommitted changes: commit them first (what is published is what is committed)"
git fetch --quiet origin main
[[ $(git rev-parse HEAD) == $(git rev-parse FETCH_HEAD) ]] ||
  die "this checkout's main isn't GitHub's: git pull --ff-only (or push your commits) first"

version=$(tr -d '[:space:]' < ps5/VERSION)
tag=v$version
zip=dist/Supermodel-PS5-v$version.zip
[[ -f $zip ]] || die "no $zip: build it first (ps5/build.sh)"
unzip -l "$zip" | grep -q 'PPSA99033/eboot.bin' || die "$zip doesn't hold PPSA99033/eboot.bin"
[[ -f $zip.sha256 ]] || (cd dist && sha256sum "$(basename "$zip")" > "$(basename "$zip").sha256")
# the build must be this version's, not a release candidate's left in build-vk/
[[ $(unzip -p "$zip" PPSA99033/version.txt | tr -d '[:space:]') == "$version" ]] ||
  die "$zip isn't $version's build: build it again (ps5/build.sh)"
echo "Supermodel $version, $(basename "$zip") ($(du -h "$zip" | cut -f1)) -> $SM_REPO"

# ---------------------------------------------------------------------------------------------------------------------
if gh release view "$tag" --repo "$SM_REPO" > /dev/null 2>&1; then
  step "Release $tag (already published)"
  gh release upload "$tag" "$zip" "$zip.sha256" --repo "$SM_REPO" --clobber
  gh release edit "$tag" --repo "$SM_REPO" --draft=false --prerelease=false --latest > /dev/null
  echo "$tag: its zip replaced by this build's, marked as the latest release"
else
  step "Release $tag"
  # this version's notes: ps5/release-notes.md, "## X.Y.Z" on its first line, so an older version's list never goes
  # out under the new one's name
  [[ -f ps5/release-notes.md ]] || die "no ps5/release-notes.md: write $version's notes (its first line \"## $version\")"
  noted=$(sed -n '1s/^## *\([^ ]*\) *$/\1/p' ps5/release-notes.md)
  [[ $noted == "$version" ]] ||
    die "ps5/release-notes.md is ${noted:-no version}'s: write $version's (its first line \"## $version\"), commit, push, and run again"
  notes=$(mktemp)
  trap 'rm -f "$notes"' EXIT
  tail -n +2 ps5/release-notes.md | sed '/./,$!d' > "$notes"
  gh release create "$tag" "$zip" "$zip.sha256" --repo "$SM_REPO" --target main --title "Supermodel for PS5 $version" \
    --notes-file "$notes" --latest
fi

if [[ ${DELETE_OLD:-0} == 1 ]]; then
  step "Older releases"
  gh release list --repo "$SM_REPO" --limit 100 --json tagName --jq '.[].tagName' |
    while read -r old; do
      [[ $old == v* && $old != "$tag" ]] || continue
      gh release delete "$old" --repo "$SM_REPO" --cleanup-tag --yes
      echo "deleted $old"
    done
fi

step "Done"
echo "https://github.com/$SM_REPO/releases/tag/$tag"
