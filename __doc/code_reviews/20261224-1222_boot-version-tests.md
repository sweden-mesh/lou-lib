# Tests for the boot screen's version text (L24-89)

`forkBootVersion` picks "v1.19.0 lou-24" out of a build's version text, or "lou-24" alone for a narrow screen. A stock
build's text is left as it was.

## Cycle 1

[QA Architect] Four tests in `test_fork_seams`: both versions named, the narrow form, twelve texts that name no lou
version (plus two NULL cases), and the buffer's limit at exactly enough and one too few. Thirteen lines were broken on
purpose, one at a time. Three survived: the check that the core version starts with v, the check that a digit follows,
and a check that only the first such part counts.

[Senior Test Engineer] Two texts were added, one with a chip name and one with a word on v in front, and both checks are
now guarded. The third check could never matter, because the search ends at the lou part, so it was removed.

## Cycle 2

[QA Architect] All twelve breaks are caught. gcov on the function: every line runs and every branch is taken. The suite
also passes with the address and undefined behaviour checkers on, which matters here because the text is copied into a
fixed buffer. All 21 tests in the file pass.

Not measured here: the look on a real screen. The six boot screens in the core base and the seven in the Observer base
call the function in one line each, and one build per screen shows that they compile.

**Verdict:** approved. The code and its tests went in as one commit.
