#!/bin/sh
# decor/jav_start.tsv: the JAV films the app knows before it has read anything (src/screens/jav.c), so that every row of
# their page is full the first time it's opened. Made anew now and then: the most watched of the studios' labels
# (Eporner's own search), and each one's page on JAV Database, read and filtered by the app's own code.
#   sh tools/jav-start.sh [HOW MANY, 930]
# Two at a time, with a rest after each: a quarter of an hour. What was read stays in the folder it names, for another go.
set -e
cd "$(dirname "$0")/.."
many=${1:-930}
dir=${JAV_DIR:-$(mktemp -d)}
echo "in $dir"
mkdir -p "$dir/lists" "$dir/pages"
${CC:-cc} -std=c11 -D_GNU_SOURCE -O2 -ffunction-sections -Wl,--gc-sections -o "$dir/tool" tools/jav-start.c src/core/jav.c src/core/shows.c src/core/logos.c \
  src/core/booru.c src/core/json.c src/core/vault.c src/core/lvcrypt.c src/core/files.c src/core/md5.c -lm
export dir
get='test -s "$1" || { code=$(curl -sS --compressed -L -m 30 -A "LewdVault/1.0 (PS Vita)" -o "$1.part" -w "%{http_code}" "$2") && case $code in 200) mv "$1.part" "$1";; 404) : > "$1";; esac; sleep 0.2; }'
"$dir/tool" lists | awk '{print NR - 1, $1}' | xargs -P 2 -L 1 sh -c 'set -- "$dir/lists/$1" "$2"; '"$get" get
"$dir/tool" codes "$dir/lists" | head -n "$many" > "$dir/codes"
while read -r c; do echo "$c $("$dir/tool" page "$c")"; done < "$dir/codes" | xargs -P 2 -L 1 sh -c 'set -- "$dir/pages/$1" "$2"; '"$get" get
"$dir/tool" made "$dir/pages" $(($(date +%s) / 86400)) < "$dir/codes" > decor/jav_start.tsv
