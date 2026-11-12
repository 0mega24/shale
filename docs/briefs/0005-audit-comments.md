# 0005 audit-0005: poorly placed comments
Goal: list every poorly placed comment in the C code. Main target: comments that break up variable definitions.
Files to read: src/*.c, src/*.h, src/ipc/*, shalec/*.c, test/*.c in /home/omega24/projects/shale. Style rules: .wiki/reference/STYLE_GUIDE.md.
Find:
1. A comment between consecutive variable declarations that splits one declaration group (e.g. "int a;" / comment / "int b;"), or between a declaration and the first statement that only belongs to one of them.
2. A comment inside one declaration or initializer: between the type and the name, inside a multi-line initializer list (struct x = { ... /* ... */ ... }), or between "=" and the value.
3. A comment that sits in the middle of a run of declarations but describes code further down.
4. A comment separated from the code it describes (by blank lines or unrelated statements), or left behind after the code moved (stale position).
5. A trailing comment that makes a line exceed the style limit or hides the declaration.
Do not report: normal block comments above a function, a struct, or a whole declaration group; field comments inside struct definitions that document one field; license headers.
Output, REPORT = /tmp/claude-1000/-home-omega24-projects-shale/52103d40-1c90-4c6a-bb50-e192291273b9/scratchpad/briefs/0005.report.md:
- Table: file:line | category (1-5) | the comment (first 60 chars) | what it breaks up or describes | proposed new place (e.g. "above the declaration group at :120", "merge into the function comment").
- Counts per category and per file. Sort by file.
Constraints: read-only. Do not edit, format or revert any repo file; the working tree has uncommitted user changes. Do not build. ASD-STE100 style. If you cannot write the report file, put the full report in your last message.
Done when: every .c/.h file in the listed folders is scanned (list the file count scanned), and every table row has a file:line that you checked.
