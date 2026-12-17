#!/usr/bin/env bash
# SPDX-License-Identifier: MIT
#
# The online handbook on GitHub Pages (https://element54.github.io/firmware-osc/,
# from the branch gh-pages): the handbook of main at dev/, of each release at
# v<major>.<minor>/ and of the newest release at latest/. The pages workflow
# (.github/workflows/pages.yml) runs it; all of it also runs by hand.
#
#   tools/pages.sh build <dev|vX.Y.Z> <out-dir>
#     Builds the folders to publish into <out-dir>: dev/, or for a tag
#     vX.Y/ and, unless it is a pre-release (v1.0.0-rc.1), latest/. Each
#     holds the handbook, built with its own site-url and the files of
#     docs/user/online/ (dev/ also with the notice of the development
#     version). A tag's folders also hold version.txt.
#   tools/pages.sh install <out-dir> <site-dir>
#     Puts those folders into <site-dir> (the files of gh-pages), each
#     replacing the one there, and leaves the others alone; latest/ only if
#     its version is not older than the one there. Then writes the root's
#     index.html, which leads to latest/ (dev/ while there is no release),
#     its 404.html and .nojekyll.
#   tools/pages.sh publish <out-dir> <message>
#     Installs them into the files of gh-pages on the remote origin (made
#     anew while there is none) and pushes the result as gh-pages' only
#     commit, so the branch does not grow with every push to main. Tries
#     again when someone else pushed meanwhile. Needs a Git identity.
#
# PAGES_BASE is the path the site is served at, by default /firmware-osc/;
# PAGES_REMOTE the remote to publish to, by default origin.
#
# Needs mdbook 0.5.4 (the version CI installs).
set -euo pipefail

usage() {
  echo "usage: tools/pages.sh build <dev|vX.Y.Z> <out-dir>" >&2
  echo "       tools/pages.sh install <out-dir> <site-dir>" >&2
  echo "       tools/pages.sh publish <out-dir> <message>" >&2
  exit 2
}

# An absolute path of a folder, made if missing.
absolute() { mkdir -p "$1" && (cd "$1" && pwd); }

repo=$(cd "$(dirname "$0")/.." && pwd)
base=${PAGES_BASE:-/firmware-osc/}

# One folder: the handbook with its site-url.
build_folder() {
  local folder=$1 version=$2 dest=$out/$1
  local js='[]'
  [ "$folder" = dev ] && js='["online/dev-notice.js"]'
  rm -rf "${dest:?}"
  MDBOOK_OUTPUT__HTML__SITE_URL="$base$folder/" \
    MDBOOK_OUTPUT__HTML__ADDITIONAL_CSS='["online/online.css"]' \
    MDBOOK_OUTPUT__HTML__ADDITIONAL_JS="$js" \
    mdbook build "$repo/docs/user" -d "$dest"
  if [ -n "$version" ]; then echo "$version" > "$dest/version.txt"; fi
}

build() {
  local target=$1
  if [ "$target" = dev ]; then
    build_folder dev ""
  elif [[ $target =~ ^v([0-9]+)\.([0-9]+)\.[0-9]+(-.+)?$ ]]; then
    local minor=v${BASH_REMATCH[1]}.${BASH_REMATCH[2]} pre=${BASH_REMATCH[3]}
    build_folder "$minor" "${target#v}"
    # A pre-release never becomes latest/.
    if [ -z "$pre" ]; then build_folder latest "${target#v}"; fi
  else
    usage
  fi
}

install_into() {
  local site=$1 dir folder new old home
  for dir in "$out"/*/; do
    folder=$(basename "$dir")
    [[ $folder =~ ^(dev|latest|v[0-9]+\.[0-9]+)$ ]] || {
      echo "$folder is not a folder to publish" >&2
      exit 1
    }
    if [ "$folder" = latest ] && [ -f "$site/latest/version.txt" ]; then
      new=$(cat "$dir/version.txt") old=$(cat "$site/latest/version.txt")
      if [ "$(printf '%s\n%s\n' "$old" "$new" | sort -V | tail -n 1)" != "$new" ]; then
        echo "latest/ stays at $old, newer than $new"
        continue
      fi
    fi
    rm -rf "${site:?}/${folder:?}"
    cp -R "$dir" "$site/$folder"
  done

  home=dev
  if [ -f "$site/latest/index.html" ]; then home=latest; fi
  cat > "$site/index.html" << EOF
<!DOCTYPE html>
<html lang="en">
<head>
<meta charset="utf-8">
<title>OSC Handbook</title>
<meta http-equiv="refresh" content="0; url=$home/">
<link rel="canonical" href="$home/">
</head>
<body>
<p>The OSC Handbook is at <a href="$home/">$home/</a>.</p>
</body>
</html>
EOF
  # Its links go to that folder (the base address it was built with).
  cp "$site/$home/404.html" "$site/404.html"
  # Served as they are, also folders and files that start with "_".
  touch "$site/.nojekyll"
}

publish() {
  local message=$1 remote=${PAGES_REMOTE:-origin} git_dir site old tree commit attempt status
  git_dir=$(git -C "$repo" rev-parse --absolute-git-dir)
  site=$tmp/site
  # The files of gh-pages in a folder of their own, with an index of their
  # own: the checkout this runs in stays as it is.
  pages_git() {
    GIT_INDEX_FILE=$tmp/index git --git-dir="$git_dir" --work-tree="$site" -C "$site" "$@"
  }
  for attempt in 1 2 3 4 5; do
    rm -rf "${site:?}" "$tmp/index"
    mkdir -p "$site"
    old=
    status=0
    git -C "$repo" ls-remote --exit-code --heads "$remote" gh-pages > /dev/null || status=$?
    case "$status" in
      0)
        git -C "$repo" fetch -q --depth 1 "$remote" refs/heads/gh-pages
        old=$(git -C "$repo" rev-parse FETCH_HEAD)
        pages_git checkout -q "$old" -- .
        ;;
      2) echo "no gh-pages on $remote yet: making it" ;;
      *) exit "$status" ;;
    esac
    install_into "$site"
    pages_git add -A
    tree=$(pages_git write-tree)
    if [ -n "$old" ] && [ "$tree" = "$(git -C "$repo" rev-parse "$old^{tree}")" ]; then
      echo "gh-pages has all of it already"
      return
    fi
    commit=$(git -C "$repo" commit-tree "$tree" -m "$message")
    # Only over the commit this started from (none: only if still none).
    if git -C "$repo" push -q --force-with-lease="refs/heads/gh-pages:$old" \
      "$remote" "$commit:refs/heads/gh-pages"; then
      echo "published $commit to gh-pages"
      return
    fi
    echo "gh-pages changed meanwhile: trying again ($attempt)" >&2
    sleep $((attempt * 5))
  done
  echo "could not publish to gh-pages" >&2
  exit 1
}

[ $# -eq 3 ] || usage
command=$1
tmp=$(mktemp -d)
trap 'rm -rf "${tmp:?}"' EXIT
case "$command" in
  build)
    out=$(absolute "$3")
    build "$2"
    ;;
  install)
    out=$(absolute "$2")
    install_into "$(absolute "$3")"
    ;;
  publish)
    out=$(absolute "$2")
    publish "$3"
    ;;
  *) usage ;;
esac
