#!/bin/bash
# split_record.sh <old tip> <new branch>: insert a commit holding the PARTITION routing record (the three files as of the
# old "Started Consumers" commit) after the Closure Wake commit; all later trees keep their content.
set -euo pipefail
R=/opt/dlami/nvme/dfperf; cd $R/repo
BASE=6a613171be5f24a3f3c78ae0ead59a63fb6a44a6; tip=$1; branch=$2
export GIT_COMMITTER_NAME="Kevin Kristensen" GIT_COMMITTER_EMAIL="kkristensen@nvidia.com"
FILES="src/op/sirius_physical_partition.hpp src/op/sirius_physical_partition.cpp test/cpp/operator/test_physical_partition.cpp"
mapfile -t C < <(git rev-list --reverse $BASE..$tip)
[ ${#C[@]} -eq 9 ] || { echo "expected 9 commits"; exit 1; }
c5=${C[4]}
export GIT_INDEX_FILE=$(mktemp -u $R/tmp/split_index_XXXX)
recommit() { # <tree> <parent> <source commit for author/message> [message file]
  local tree=$1 parent=$2 src=$3 msg=${4:-}
  GIT_AUTHOR_NAME="Kevin Kristensen" GIT_AUTHOR_EMAIL="kkristensen@nvidia.com" GIT_AUTHOR_DATE="$(git log -1 --format=%aI $src)" \
    git commit-tree $tree -p $parent -F <(if [ -n "$msg" ]; then cat $msg; else git log -1 --format=%B $src; fi)
}
with_record() { # <commit>: its tree with the three files as of c5
  git read-tree $1
  for f in $FILES; do git update-index --add --cacheinfo 100644,$(git rev-parse $c5:$f),$f; done
  git write-tree
}
parent=$BASE
for i in 0 1 2; do parent=$(recommit $(git rev-parse ${C[$i]}^{tree}) $parent ${C[$i]}); done
parent=$(recommit $(with_record ${C[2]}) $parent $c5 $R/runs/s6r3/msg/cR.txt)
parent=$(recommit $(with_record ${C[3]}) $parent ${C[3]})
for i in 4 5 6 7 8; do parent=$(recommit $(git rev-parse ${C[$i]}^{tree}) $parent ${C[$i]}); done
[ "$(git rev-parse $parent^{tree})" = "$(git rev-parse $tip^{tree})" ] || { echo "tip tree changed"; exit 1; }
git branch -f $branch $parent
git log --format='%h %s' $BASE..$branch
