#!/bin/bash
# Usage: rebase_s6.sh [--move-refs]
# Replays the 10 S6 commits (6a613171..prod/s6-round3; the first two are prod/s6-contract-2570-round3) onto
# prod/stack4-2570-on-xfer in $R/wt-s6-split (detached), one cherry-pick per commit: same message, author, committer and
# both dates as the original. Stops at the first conflict. Prints old -> new ids; with --move-refs it then moves
# prod/s6-contract-2570 and prod/s6 and resets $R/wt-s6 (which has prod/s6 checked out) to the new head.
R=/opt/dlami/nvme/dfperf; W=$R/wt-s6-split; OLDBASE=6a613171be5f24a3f3c78ae0ead59a63fb6a44a6
cd $W || exit 2
[ -z "$(git status --porcelain --ignore-submodules=all)" ] || { echo "wt-s6-split is not clean"; exit 2; }
[ "$(git rev-parse prod/s6-contract-2570-round3)" = "$(git rev-list --reverse $OLDBASE..prod/s6-round3 | sed -n 2p)" ] || exit 2
git checkout -q --detach prod/stack4-2570-on-xfer || exit 3
n=0
for c in $(git rev-list --reverse $OLDBASE..prod/s6-round3); do
  n=$((n+1))
  IFS=$'\t' read -r an ae ad cn ce cd <<< "$(git log -1 --format='%an%x09%ae%x09%aI%x09%cn%x09%ce%x09%cI' $c)"
  GIT_AUTHOR_NAME=$an GIT_AUTHOR_EMAIL=$ae GIT_AUTHOR_DATE=$ad GIT_COMMITTER_NAME=$cn GIT_COMMITTER_EMAIL=$ce GIT_COMMITTER_DATE=$cd \
    git cherry-pick --allow-empty --keep-redundant-commits $c > /dev/null 2>&1 || { echo "$n $c: conflict"; git status --short | grep -v '^??' | head; exit 1; }
  echo "$n $(git rev-parse --short=8 $c) -> $(git rev-parse --short=8 HEAD) | $(git log -1 --format=%s)"
  [ $n = 2 ] && contract=$(git rev-parse HEAD)
done
head=$(git rev-parse HEAD)
echo "contract=$contract s6=$head"
if [ "$1" = "--move-refs" ]; then
  [ -z "$(git -C $R/wt-s6 status --porcelain --ignore-submodules=all)" ] || { echo "wt-s6 is not clean"; exit 2; }
  git update-ref refs/heads/prod/s6-contract-2570 $contract && git update-ref refs/heads/prod/s6 $head && git -C $R/wt-s6 reset -q --hard prod/s6
  echo "refs moved; wt-s6 at $(git -C $R/wt-s6 rev-parse --short=8 HEAD)"
fi
