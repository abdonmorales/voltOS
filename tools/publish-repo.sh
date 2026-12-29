#!/bin/bash
#
# Publish a package repository made by build-packages.sh as the files of a
# GitHub release, which is where installed systems' pacman downloads OpenSun OS
# updates from:
#
#   [opensun]
#   Server = https://github.com/abdonmorales/voltOS/releases/download/repo-$arch
#
#   tools/publish-repo.sh all     DIR TAG    # every step below, in order
#   tools/publish-repo.sh list    DIR TAG    # needs gh (GH_TOKEN, GH_REPO)
#   tools/publish-repo.sh prepare DIR TAG    # needs repo-add, gpg, curl and
#                                            # VOLTOS_REPO_KEY_FILE
#   tools/publish-repo.sh upload  DIR TAG    # needs gh
#
# The steps are separate so that "prepare" can run where repo-add is (the
# Arch Linux ARM build root) and the others where gh is.
#
# A package file that is already published is never replaced: prepare
# downloads the published file and its signature in place of the fresh
# build of the same version, and the database is rebuilt over those.  So
# files keep their checksums, pacman caches stay valid, and nothing is ever
# out of step with the database.  New packages are uploaded first, the
# signed database last, and then packages the database no longer lists are
# deleted.
#
# CI runs do not finish in the order they started.  So the release's notes
# record the commit the repository was published from, and a run of an older
# commit (an ancestor of that one) publishes nothing: it would put the old
# packages back.  To go back on purpose, revert on main, which is a newer
# commit.  Publishing the same commit again is fine.
#
set -euo pipefail

[ "$#" -eq 3 ] || { echo "usage: $0 all|list|prepare|upload DIR TAG" >&2; exit 2; }
cmd=$1 dir=${2%/} tag=$3
top=$(cd "$(dirname "$0")/.." && pwd)
gh_repo=${GH_REPO:-abdonmorales/voltOS}
base=https://github.com/$gh_repo/releases/download/$tag
assets=$dir/.published-assets
superseded=$dir/.superseded	# made by "list": the other steps do nothing
# "prepare" does not need it, and may run where git is not.
commit=${GITHUB_SHA:-$(git -C "$top" rev-parse HEAD 2>/dev/null || true)}

die() { echo "publish-repo.sh: $*" >&2; exit 1; }

packages()
{
	local f
	for f in "$dir"/*.pkg.tar.zst; do
		[ -e "$f" ] && echo "${f##*/}"
	done
}

published() { grep -qxF "$1" "$assets"; }

release_notes() { gh release view "$tag" --repo "$gh_repo" --json body -q .body; }

# Whether the repository was already published from a newer commit than ours.
# Failing to find out stops the script rather than risk going backwards.
is_superseded()
{
	local notes last status
	[ -n "$commit" ] || die "set GITHUB_SHA to the commit that was built"
	notes=$(release_notes) || die "cannot read the notes of $tag"
	last=$(sed -n 's/^Published from commit \([0-9a-f]\{40\}\).*/\1/p' <<<"$notes" | tail -n 1)
	[ -n "$last" ] || return 1
	status=$(gh api "repos/$gh_repo/compare/$last...$commit" --jq .status) ||
	    die "cannot compare $commit with $last, the commit $tag was published from (if that commit is gone, remove it from the release's notes)"
	[ "$status" = behind ] || return 1
	echo "==> $tag was already published from $last, which is newer than $commit: not publishing"
}

# Record our commit before changing any file, so that an older run that is
# publishing at the same time sees it.
claim()
{
	local notes
	notes=$(release_notes) || die "cannot read the notes of $tag"
	notes=$(sed '/^Published from commit /d' <<<"$notes")
	gh release edit "$tag" --repo "$gh_repo" \
	    --notes "$notes"$'\n'"Published from commit $commit" >/dev/null
}

do_list()
{
	rm -f "$superseded"
	if ! gh release view "$tag" --repo "$gh_repo" >/dev/null 2>&1; then
		echo "==> Creating release $tag"
		gh release create "$tag" --repo "$gh_repo" --prerelease --latest=false \
		    --title "OpenSun OS packages (${tag#repo-})" \
		    --notes "The OpenSun OS package repository for ${tag#repo-}, published by CI. pacman reads it through the [opensun] section of /etc/pacman.conf; the files here are not meant to be downloaded by hand."
	fi
	if is_superseded; then
		touch "$superseded"
		return
	fi
	gh release view "$tag" --repo "$gh_repo" --json assets -q '.assets[].name' >"$assets"
	echo "==> $tag has $(wc -l <"$assets") files"
}

do_prepare()
{
	local n r
	[ -f "$assets" ] || die "run 'list' first"
	# shellcheck source=tools/repo-key.sh
	. "$top/tools/repo-key.sh"
	repo_key_import
	trap repo_key_cleanup EXIT
	[ -n "$REPO_KEY" ] || die "prepare needs VOLTOS_REPO_KEY_FILE (the signing key)"

	for n in $(packages); do
		# GitHub renames assets with other characters, and pacman would
		# then not find them.
		[[ $n =~ ^[A-Za-z0-9._-]+$ ]] || die "$n: name GitHub would change"
		if published "$n" && published "$n.sig"; then
			echo "==> $n: already published, keeping that file"
			curl -fsSL --retry 3 -o "$dir/$n" "$base/$n"
			curl -fsSL --retry 3 -o "$dir/$n.sig" "$base/$n.sig"
		elif [ ! -f "$dir/$n.sig" ]; then
			repo_sign "$dir/$n"
		fi
	done

	rm -f "$dir"/{opensun,voltos}.{db,files}*
	repo-add -q -n --sign --key "$REPO_KEY" "$dir/opensun.db.tar.gz" "$dir"/*.pkg.tar.zst
	# pacman asks for opensun.db and opensun.files, which repo-add makes as
	# symbolic links; release files have to be real ones.  And the same as
	# voltos.db and voltos.files: installations made before the system was
	# renamed have a [voltos] section until they update (opensun-convert),
	# and released installers always will.  Do not stop publishing those.
	for n in db files; do
		rm -f "$dir/opensun.$n" "$dir/opensun.$n.sig"
		for r in opensun voltos; do
			cp "$dir/opensun.$n.tar.gz" "$dir/$r.$n"
			cp "$dir/opensun.$n.tar.gz.sig" "$dir/$r.$n.sig"
		done
	done
	# The public key, for adding the repository to a system by hand.
	gpg --batch --armor --export "$REPO_KEY" >"$dir/voltos-repo.asc"
}

do_upload()
{
	local n new=() keep a
	[ -f "$assets" ] || die "run 'list' first"
	[ -f "$dir/opensun.db.sig" ] || die "run 'prepare' first"
	for n in $(packages); do
		if published "$n" && published "$n.sig"; then continue; fi
		# Half of one, left by a publish that was cut off.
		for a in "$n" "$n.sig"; do
			if published "$a"; then
				gh release delete-asset "$tag" "$a" --repo "$gh_repo" --yes
			fi
		done
		new+=("$dir/$n" "$dir/$n.sig")
	done
	if [ "${#new[@]}" -gt 0 ]; then
		echo "==> Uploading $((${#new[@]} / 2)) new packages"
		gh release upload "$tag" --repo "$gh_repo" "${new[@]}"
		# A newer run may have started publishing meanwhile.  The
		# files just added are then unused until a publish removes them.
		if is_superseded; then return; fi
	else
		echo "==> No new packages"
	fi
	gh release upload "$tag" --repo "$gh_repo" --clobber "$dir/voltos-repo.asc" \
	    "$dir"/{opensun,voltos}.{db,files}{,.sig}

	keep=$(packages; packages | sed 's/$/.sig/'
	    printf '%s\n' {opensun,voltos}.{db,files}{,.sig} voltos-repo.asc)
	while IFS= read -r a; do
		[ -n "$a" ] || continue
		grep -qxF "$a" <<<"$keep" && continue
		echo "==> Removing $a (no longer in the database)"
		gh release delete-asset "$tag" "$a" --repo "$gh_repo" --yes
	done <"$assets"
	echo "==> Published $(packages | wc -l) packages to $base"
}

prepare() { [ -e "$superseded" ] || do_prepare; }

upload()
{
	[ ! -e "$superseded" ] || return 0
	# A newer run may have published while "prepare" ran.
	if is_superseded; then return; fi
	claim
	do_upload
}

case $cmd in
list) do_list ;;
prepare) prepare ;;
upload) upload ;;
all) do_list; prepare; upload ;;
*) die "unknown step $cmd" ;;
esac
