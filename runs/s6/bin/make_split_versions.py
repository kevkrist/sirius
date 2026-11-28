#!/usr/bin/env python3
"""make_split_versions.py <final worktree> <out dir>: intermediate file versions for the per-step commits of S6.
v1 = pure policy (plan step 4), v2 = + Started Consumers walk and latch (plan step 5). Everything else is taken
from the final tree. Each cut asserts its anchors, so a changed final file fails loudly."""
import sys, os
W, O = sys.argv[1], sys.argv[2]; os.makedirs(O, exist_ok=True)
def rd(p): return open(os.path.join(W, p)).read()
def wr(name, s): open(os.path.join(O, name), "w").write(s)
def cut(s, a, b, keep_b=True):
    i = s.index(a); j = s.index(b, i)
    return s[:i] + (s[j:] if keep_b else s[j + len(b):])

# ---- early_probe_activation.hpp
H = rd("src/op/early_probe_activation.hpp")
doc_a = " * `wire_early_probe_activation` runs once per query"; doc_b = " */\n\n#pragma once"
v2 = cut(H, doc_a, doc_b)
v2 = v2.replace(" * built hash table.\n *\n */", " * built hash table.\n *\n * This file holds the pure decisions (`decide_activation`, `admits_build_progress`,\n * `charge_build_batch`), the Started Consumers walk, and the latch a hash join owns.\n */", 1)
assert "This file holds the pure decisions" in v2
v2 = cut(v2, "/**\n * @brief Binds Early Probe Activation for every eligible hash join", "}  // namespace sirius::op")
wr("early_probe_activation.v2.hpp", v2)
v1 = v2.replace("the decision, its inputs, and the latch", "the decision and its Memory Admission", 1)
v1 = v1.replace(" * This file holds the pure decisions (`decide_activation`, `admits_build_progress`,\n * `charge_build_batch`), the Started Consumers walk, and the latch a hash join owns.\n", " * This file holds the pure decisions: `decide_activation`, and `admits_build_progress` with\n * `charge_build_batch` for the Memory Admission.\n", 1)
assert "This file holds the pure decisions:" in v1
v1 = cut(v1, "/**\n * @brief A Consumer that naming", "}  // namespace sirius::op")
v1 = v1.replace("#include <cucascade/data/data_repository.hpp>\n\n", "", 1)
for inc in ("#include <memory>\n", "#include <vector>\n"): assert inc in v1; v1 = v1.replace(inc, "", 1)
v1 = cut(v1, "namespace cucascade::memory {", "namespace sirius::op {")
v1 = cut(v1, "class dynamic_filter_publication_session;", "/**\n * @brief Why a join was")
wr("early_probe_activation.v1.hpp", v1)

# ---- early_probe_activation.cpp (v2: no wire pass)
C = rd("src/op/early_probe_activation.cpp")
c2 = cut(C, "void wire_early_probe_activation(", "}  // namespace sirius::op")
c2 = c2.replace('#include "op/dynamic_filter/sirius_physical_build_filter.hpp"\n', "", 1)
c2 = c2.replace('#include "op/sirius_physical_partition.hpp"\n', "", 1)
wr("early_probe_activation.v2.cpp", c2)

# ---- sirius_physical_hash_join.hpp (v2: recorded build inputs only)
J = rd("src/op/sirius_physical_hash_join.hpp")
j2 = J.replace('#include "op/early_probe_activation.hpp"\n', "", 1)
j2 = cut(j2, "  //! Which joins may use Early Probe Activation", "  //! `dynamic_filter_join_signature` of this join's type")
j2 = cut(j2, "  /**\n   * @brief Arms this join for Early Probe Activation if it is eligible.", "  static void build_join_pipelines(")
m = "\n  // Guarded by op_state_mutex once the query runs.\n  early_probe_activation _early_probe_activation;\n"
assert m in j2; j2 = j2.replace(m, "", 1)
assert "early_probe_activation" not in j2 and "note_partition_inputs" in j2
wr("sirius_physical_hash_join.v2.hpp", j2)

# ---- test file
T = rd("test/cpp/operator/test_early_probe_activation.cpp")
sec = "//===----------------------------------------------------------------------===//\n"
i_pure = T.index(sec + "// Pure decisions"); i_walk = T.index(sec + "// Started Consumers"); i_hint = T.index(sec + "// The join's hint")
i_ns = T.index("namespace {\n"); i_inc = T.index('#include "data/data_batch_utils.hpp"')
t2 = T[:i_hint].rstrip("\n") + "\n"
t2 = t2.replace(",\n                     early_probe_mode mode = early_probe_mode::all_joins)", ")", 1)
t2 = cut(t2, "  wired.join().early_probe = mode;\n", "  wired.probe_concat ")
t2 = cut(t2, "  /// Negotiates BUILD_PROBE for a small build", "};\n\n/// Wires a join whose build side")
t2 = cut(t2, "/// A one-key Publication Plan that publishes into `channel`.", "[[nodiscard]] std::vector<op::sirius_dynamic_filter_set const*> channels_of(")
for l in ("using op::TaskCreationHint;\n", '#include "op/dynamic_filter/dynamic_filter_publish_plan.hpp"\n',
          '#include "operator/dynamic_filter_replica_test_utils.hpp"\n', '#include "op/partition/partition_sizing.hpp"\n'):
    assert l in t2, l; t2 = t2.replace(l, "", 1)
t2 = t2.replace("the pure decisions, the Started Consumers walk over hand-built\n * plans, and the hint sequence of a real hash join with its PARTITION and CONCAT operators.", "the pure decisions, the Started Consumers walk over hand-built\n * plans, and the latch.", 1)
assert "and the latch.\n" in t2
wr("test_early_probe_activation.v2.cpp", t2)
head = T[:i_inc]
head = head.replace("the pure decisions, the Started Consumers walk over hand-built\n * plans, and the hint sequence of a real hash join with its PARTITION and CONCAT operators.\n *\n * The plans are wired by hand: every operator is the only member of its pipeline unless a test says\n * otherwise, and a test finishes a pipeline by setting a flag. No task runs.", "the pure decisions.", 1)
assert "the pure decisions.\n" in head
t1 = head + '''#include "op/early_probe_activation.hpp"

#include <catch.hpp>

#include <array>
#include <cstdint>
#include <limits>
#include <span>

namespace {

namespace op = sirius::op;
using op::activation_verdict;
using op::early_probe_mode;
using op::gpu_headroom;

}  // namespace

''' + T[i_pure:i_walk].rstrip("\n") + "\n"
wr("test_early_probe_activation.v1.cpp", t1)
print("ok", {n: os.path.getsize(os.path.join(O, n)) for n in sorted(os.listdir(O))})
