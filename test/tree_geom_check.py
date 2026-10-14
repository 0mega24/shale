#!/usr/bin/env python3
# Geometry assertions for shale `query -T --json`... actually `query -T`
# output (already JSON, no --json flag needed per .wiki/reference/ipc.md), used by
# test/phase2_geometry_visual_smoke.sh (Phase 2 exit-test evidence: spiral
# BSP tiling, tree rebalance after a kill, and a flip's one-call layout
# change). Not a meson test target itself -- invoked as a subprocess.
import json
import sys


def leaves(node):
    if node is None:
        return
    if node.get("type") == "leaf":
        yield node
        return
    for key in ("first_child", "second_child"):
        child = node.get(key)
        if child is not None:
            yield from leaves(child)


def windowed_rects(tree):
    root = tree.get("root")
    return [n["rectangle"] for n in leaves(root) if n.get("client") is not None]


def windowed_id_rects(tree):
    root = tree.get("root")
    return {n["id"]: n["rectangle"] for n in leaves(root) if n.get("client") is not None}


def overlaps(a, b):
    ax0, ay0, ax1, ay1 = a["x"], a["y"], a["x"] + a["width"], a["y"] + a["height"]
    bx0, by0, bx1, by1 = b["x"], b["y"], b["x"] + b["width"], b["y"] + b["height"]
    return ax0 < bx1 and bx0 < ax1 and ay0 < by1 and by0 < ay1


def check_tiling(tree_json, expected_count, desktop_w, desktop_h, min_coverage):
    tree = json.loads(tree_json)
    rects = windowed_rects(tree)
    if len(rects) != expected_count:
        return False, "expected %d windowed leaves, got %d (%r)" % (
            expected_count, len(rects), rects)
    for i in range(len(rects)):
        for j in range(i + 1, len(rects)):
            if overlaps(rects[i], rects[j]):
                return False, "leaves %d and %d overlap: %r vs %r" % (
                    i, j, rects[i], rects[j])
    covered = sum(r["width"] * r["height"] for r in rects)
    fraction = covered / float(desktop_w * desktop_h)
    if fraction < min_coverage:
        return False, "covered fraction %.3f below %.3f (rects=%r)" % (
            fraction, min_coverage, rects)
    return True, "%d non-overlapping leaves, coverage=%.3f" % (len(rects), fraction)


def check_rects_changed(before_json, after_json):
    # Compared per node id, not as a bag of rectangles: a symmetric split
    # (two equal-size children) can swap which client occupies which
    # rectangle -- a real geometry change per window -- while leaving the
    # SET of rectangles on the desktop identical. A flip/rotate is only
    # meaningfully verified against the same window's own rectangle.
    before = windowed_id_rects(json.loads(before_json))
    after = windowed_id_rects(json.loads(after_json))
    common = sorted(set(before) & set(after))
    if not common:
        return False, "no common node ids between before/after (%r vs %r)" % (before, after)
    changed = [i for i in common if before[i] != after[i]]
    if not changed:
        return False, "no common node's rectangle changed: %r" % (before,)
    return True, "%d/%d windows' rectangles changed: %r -> %r" % (
        len(changed), len(common), before, after)


def check_rects_same(before_json, after_json):
    before = windowed_id_rects(json.loads(before_json))
    after = windowed_id_rects(json.loads(after_json))
    if before != after:
        return False, "rectangles changed (tree shape should be untouched): %r -> %r" % (
            before, after)
    return True, "rectangles unchanged: %r" % (before,)


def main(argv):
    mode = argv[1]
    if mode == "tiling":
        _, _, tree_file, expected_count, desktop_w, desktop_h, min_coverage = argv
        with open(tree_file) as f:
            tree_json = f.read()
        ok, msg = check_tiling(
            tree_json, int(expected_count), int(desktop_w), int(desktop_h),
            float(min_coverage))
    elif mode in ("rects_changed", "rects_same"):
        _, _, before_file, after_file = argv
        with open(before_file) as f:
            before_json = f.read()
        with open(after_file) as f:
            after_json = f.read()
        fn = check_rects_changed if mode == "rects_changed" else check_rects_same
        ok, msg = fn(before_json, after_json)
    else:
        print("unknown mode %s" % mode, file=sys.stderr)
        return 2
    print(("PASS: " if ok else "FAIL: ") + msg)
    return 0 if ok else 1


if __name__ == "__main__":
    sys.exit(main(sys.argv))
