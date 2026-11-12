# 0009 fix-0009: fix stale, redundant and missing comments
Goal: fix the comment findings of categories 1 (stale or incorrect, 6 rows), 2 (restates code, 4 rows) and 6 (missing explanation, 18 rows) in /tmp/claude-1000/-home-omega24-projects-shale/52103d40-1c90-4c6a-bb50-e192291273b9/scratchpad/briefs/0006.sol.report.md. Ignore category 5 (style) rows.
Work in: /home/omega24/projects/shale-0009 (worktree, branch fix-0009). Line numbers in the report can be a few lines off: find each place by its text.
Files to read: the report rows above, /home/omega24/projects/shale/.wiki/reference/STYLE_GUIDE.md, .clang-format, and the code around each row.
Rules:
- Category 1: reword to the report's proposed text, or better wording if the code shows the proposal is wrong. The comment must be true for the code next to it.
- Category 2: delete the comment.
- Category 6: add a short /* */ comment (1-2 lines, STYLE_GUIDE.md) above the code that states the non-obvious rule (lifetime, ownership, teardown order, or the meaning of the magic number). Read the code first; state only what the code proves. If you cannot prove the rule from the code, skip the row and say why.
- Never place a comment between declarations of one group. 80 columns, tab indent, ASD-STE100 wording.
Constraints: comments only, no code change. Do not commit (sandbox).
Done when:
1. For every changed file F: diff -w <(git show HEAD:F | gcc -fpreprocessed -dD -E -P - 2>/dev/null) <(gcc -fpreprocessed -dD -E -P F 2>/dev/null) is empty.
2. No added line is over 80 columns (tabs = 8).
3. Your last message lists each of the 28 rows: file:line, done or skipped (with reason), and the new text.
