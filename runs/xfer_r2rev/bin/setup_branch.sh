#!/bin/bash
# Put the review-only commits on review/xfer-r2 (worktree wt-review-xfer-r2): clang workaround, LSan hook, probes, mutations.
. /opt/dlami/nvme/dfperf/runs/xfer_r2rev/bin/env.sh
set -e
cd $W; git checkout -q review/xfer-r2
git cherry-pick 27ab169c d178022b > /dev/null
cp $D/probes/test_review_xfer_r2.cpp test/cpp/operator/
python3 - <<'PY'
p='cmake/sirius-test-sources.cmake'; s=open(p).read(); old='    test/cpp/operator/test_dynamic_filter_unite.cpp\n'
assert s.count(old)==1; open(p,'w').write(s.replace(old, old+'    test/cpp/operator/test_review_xfer_r2.cpp\n'))
PY
git add -A test/cpp/operator/test_review_xfer_r2.cpp cmake/sirius-test-sources.cmake
git -c user.name=reviewer -c user.email=reviewer@localhost commit -q -m "test(review): round-2 probes G1-G6 for the transfer stack (not for the PR)"
python3 $D/probes/apply_mut.py $W
git add -A src
git -c user.name=reviewer -c user.email=reviewer@localhost commit -q -m "test(review): env-selected mutations REVIEW_MUT for mutation testing (not for the PR)"
git log --oneline -5
