# 0005 fix-0005: move poorly placed comments
Goal: fix the 13 rows in the audit table, comment placement only. No code change.
Work in: /home/omega24/projects/shale-0005 (worktree, branch fix-0005). Line numbers in the table come from a checkout with extra local edits: find each comment by its text, not its line number.
Files to read: /tmp/claude-1000/-home-omega24-projects-shale/52103d40-1c90-4c6a-bb50-e192291273b9/scratchpad/briefs/0005.report.md (the second, reworked table: 13 rows), /home/omega24/projects/shale/.wiki/reference/STYLE_GUIDE.md, .clang-format (80 columns, tabs).
Rules:
- Category 1 (comment splits a declaration group): never leave a comment between declarations of one group. Move it above the whole group (merge with an existing comment there if one exists), or below the group directly above the statement it explains. Keep the declarations together.
- Category 3 (initializer comment far from its entry): put it directly above the entry it describes.
- Category 5 (trailing comment over 80 columns): move it to its own line above the field or statement.
- Keep the comment words unless a move makes a word wrong. Reflow to 80 columns, tab indent, /* */ style.
Constraints: edit only the files in the table. No code, declaration-order or whitespace changes elsewhere. Do not commit (sandbox).
Done when:
1. For every changed file F: diff <(git show HEAD:F | gcc -fpreprocessed -dD -E -P - 2>/dev/null) <(gcc -fpreprocessed -dD -E -P F 2>/dev/null) is empty when compared with "diff -w" (comment-only change).
2. No line you touched is over 80 columns (awk check on git diff added lines, tab = 8).
3. If meson is usable offline: meson setup build && meson compile -C build succeeds (skip and say so if setup needs network).
Write commands and output to your last message.
