#!/usr/bin/env python3
"""fold.py <old series tip> <final tree-ish> <new branch> : rebuild the S6 series so that the difference
<old tip>..<final> is folded into the commits that own the text it changes.

For every commit k of the old series (base..tip) and every file X that differs between the old tip and the final
tree: new_k[X] = git merge-file --ours (old_k[X], base = old_tip[X], other = final[X]), i.e. old_k[X] plus every
change of the delta that applies to text old_k already has; a change to text a later commit adds is left to that
commit. NOT_BEFORE keeps a file's delta out of commits before the named one; files new in the final tree go to
NEW_IN. From the last old commit that touches a file on, the file has its final content; the folded tip is asserted to equal the final tree. Messages, authors and
author dates are kept unless MESSAGES overrides the body; committer = env identity.
"""
import os, subprocess, sys, tempfile, json

BASE = "6a613171be5f24a3f3c78ae0ead59a63fb6a44a6"
old_tip, final, branch = sys.argv[1:4]
cfg = json.load(open(sys.argv[4]))
NOT_BEFORE, NEW_IN, MESSAGES = cfg["not_before"], cfg["new_in"], cfg.get("messages", {})


def git(*a, inp=None, check=True):
    r = subprocess.run(["git", *a], input=inp, capture_output=True)
    if check and r.returncode != 0:
        sys.exit(f"git {' '.join(a)}: {r.stderr.decode()}")
    return r.stdout


def blob(rev, path):
    r = subprocess.run(["git", "show", f"{rev}:{path}"], capture_output=True)
    return r.stdout if r.returncode == 0 else None


commits = git("rev-list", "--reverse", f"{BASE}..{old_tip}").decode().split()
subjects = [git("log", "-1", "--format=%s", c).decode().strip() for c in commits]
keys = cfg["keys"]  # short key per commit, in order
assert len(keys) == len(commits), (len(keys), len(commits))
index_of = {k: i for i, k in enumerate(keys)}
changed = git("diff", "--name-only", old_tip, final).decode().split()
parent = git("rev-parse", BASE).decode().strip()
env_index = dict(os.environ, GIT_INDEX_FILE=tempfile.mktemp(prefix="fold_index_"))
touched = [set(git("diff", "--name-only", f"{c}^", c).decode().split()) for c in commits]
# From the last old commit that touches a file on (or its NOT_BEFORE commit when none does), the file is final.
final_from = {}
for path in changed:
    owners = [i for i, files in enumerate(touched) if path in files]
    final_from[path] = max(owners[-1] if owners else 0, index_of[NOT_BEFORE.get(path, keys[0])])
    if not owners and path not in NOT_BEFORE and blob(old_tip, path) is not None:
        sys.exit(f"{path}: not touched by the series, needs a not_before entry")

for i, c in enumerate(commits):
    subprocess.run(["git", "read-tree", c], env=env_index, check=True)
    for path in changed:
        first = index_of[NOT_BEFORE.get(path, keys[0])]
        target = blob(final, path)
        tip_version = blob(old_tip, path)
        if tip_version is None:  # new file
            if i < index_of[NEW_IN[path]]:
                continue
            content = target
        elif i < first:
            continue
        elif i >= final_from[path]:
            content = target
        else:
            mine = blob(c, path)
            if mine is None:
                continue
            if target is None:
                sys.exit(f"{path}: deletions are not supported")
            with tempfile.TemporaryDirectory() as d:
                names = []
                for name, data in (("mine", mine), ("base", tip_version), ("other", target)):
                    names.append(os.path.join(d, name))
                    open(names[-1], "wb").write(data)
                r = subprocess.run(["git", "merge-file", "--ours", "-p", *names], capture_output=True)
                if r.returncode < 0 or r.returncode > 127:
                    sys.exit(f"merge-file failed for {path} at {keys[i]}")
                content = r.stdout
        override = cfg.get("override", {}).get(keys[i], {}).get(path)
        if override:
            content = open(override, "rb").read()
        if content is None:
            subprocess.run(["git", "update-index", "--force-remove", path], env=env_index, check=True)
            continue
        sha = git("hash-object", "-w", "--stdin", inp=content).decode().strip()
        mode = git("ls-tree", final, path).decode().split()[0] if target is not None else "100644"
        subprocess.run(["git", "update-index", "--add", "--cacheinfo", f"{mode},{sha},{path}"], env=env_index, check=True)
    tree = subprocess.run(["git", "write-tree"], env=env_index, capture_output=True, check=True).stdout.decode().strip()
    raw_message = git("cat-file", "commit", c).decode().split("\n\n", 1)[1]
    message = raw_message
    if keys[i] in MESSAGES:
        message = open(MESSAGES[keys[i]]).read()
    message = message.rstrip() + "\n"  # earlier folds left trailing blank lines
    # An old commit whose tree, parent and message are unchanged is kept as it is.
    if (message == raw_message and tree == git("rev-parse", f"{c}^{{tree}}").decode().strip()
            and parent == git("rev-parse", f"{c}^").decode().strip()):
        parent = c
        print(keys[i], parent[:8], "kept", subjects[i])
        continue
    env = dict(os.environ)
    env["GIT_AUTHOR_DATE"] = git("log", "-1", "--format=%aI", c).decode().strip()
    r = subprocess.run(["git", "commit-tree", tree, "-p", parent], input=message.encode(), capture_output=True, env=env, check=True)
    parent = r.stdout.decode().strip()
    print(keys[i], parent[:8], subjects[i] if keys[i] not in MESSAGES else message.splitlines()[0])

final_tree = git("rev-parse", f"{final}^{{tree}}").decode().strip()
new_tree = git("rev-parse", f"{parent}^{{tree}}").decode().strip()
if final_tree != new_tree:
    sys.exit(f"folded tip {parent} differs from the final tree:\n" + git("diff", "--stat", parent, final).decode())
git("branch", "-f", branch, parent)
print("ok", branch, parent)
