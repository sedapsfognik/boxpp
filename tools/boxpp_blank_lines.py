#!/usr/bin/env python3
"""An empty line after every control block, bare scope and multi-line braced statement, and around every
multi-line declaration or assignment: the step of tools/boxpp-format that clang-format 21 has no option for (.claude/rules/cpp-code.md, "Formatting is clang-format's").

    tools/boxpp_blank_lines.py <file>...          insert the missing empty lines in place
    tools/boxpp_blank_lines.py --check <file>...  list the files that would change, exit 1
                                                  (2: a file can't be read)

It reads clang-format's output (Allman braces, a `{` and a `}` on their own lines), so a block is
found by indentation: a line holding only `}` closes the block opened by the nearest previous line
at its indentation, which must hold only `{`; the block's head is the nearest code line before that
`{` at the same indentation (the first line of a multi-line condition). The block is a control
block when its head starts with if, else, for, while, switch, do, try or catch. It is a bare scope
when the code line right before its `{` ends a statement (`;`, `{`, `}`, or the `:` of a label or
an access specifier), or is the enclosing block's `{` or a `case`/`default:` label the scope sits
under. A lambda, a braced initialiser, a function, a class, struct, enum or namespace, and a case
block (`case X:` then `{`) are neither. A do-while closes with `} while (...);`.

A multi-line braced statement is one whose last line starts with `}` and ends the statement with `;`
(`});`, `};`, `}, flags);`): a braced initialiser, a call taking a braced list or a lambda. A class,
struct, union or enum definition (its `{` alone under a head that starts with one of them) is not.

A multi-line declaration or assignment is a statement whose first line has an `=` outside brackets (not a
comparison or a compound assignment, not an if, for, while, return…) and doesn't end it: it gets an empty
line before it (above the comments that lead to it) unless the line there is empty, opens a block or is a
label, and one after it as below, so clang-format never aligns its `=` with its neighbours'.

After such a block or statement one empty line goes in, unless the next line is already empty, closes a block
(`}`), continues the statement (`else`, `catch`, the `while` of a do-while), is a `case` or
`default:` label, or is `#else`/`#elif`/`#endif`. A comment after the block is judged by the code
line after it. Comments, string and character literals (raw strings included) are masked first;
preprocessor lines and macro continuation lines are never read as code nor changed.
"""

from __future__ import annotations

import re
import sys
from pathlib import Path

SCOPE = "scope"  # a bare `{ ... }` scope
STATEMENT_END = re.compile(r"(?:[;{}]|^(?!default\b)[A-Za-z_]\w*\s*:)$")
CASE_LABEL = re.compile(r"(case\b.*|default\s*):$")
CONTROL_HEAD = re.compile(r"(if|else|for|while|switch|do|try|catch)\b")
NO_LINE_BEFORE = re.compile(r"(\}|else\b|catch\b|case\b|default\s*:)")
DO_WHILE_CLOSER = re.compile(r"\}\s*while\b.*;$")
BRACED_STATEMENT_END = re.compile(r"\}.*;$")
TYPE_HEAD = re.compile(r"(template\b.*>\s*)?(class|struct|union|enum)\b")
ACCESS_SPECIFIER = re.compile(r"(public|protected|private)\s*:$")
STATEMENT = "statement"  # a statement whose braces span lines
NOT_AN_ASSIGNMENT = re.compile(r"(if|else|for|while|switch|do|try|catch|return|case|default|throw)\b")
LABEL = re.compile(r"(case\b.*|default\s*|public|protected|private)\s*:$")
PREPROCESSOR_CONTINUING = re.compile(r"#\s*(else|elif|elifdef|elifndef|endif)\b")
RAW_STRING = re.compile(r'(?:u8|u|U|L)?R"([^()\\\s]{0,16})\(')

# What a line is, for this step.
CODE, BLANK, COMMENT, PREPROCESSOR = "code", "blank", "comment", "preprocessor"


class Line:
    def __init__(self, text: str, kind: str, code: str):
        self.text = text  # as written, without the newline
        self.kind = kind
        self.code = code  # comments and literal contents masked, stripped
        self.indent = len(text) - len(text.lstrip(" \t"))


def _mask(lines: list[str]) -> list[Line]:
    """Classifies each line and masks its comments and literals, carrying a block comment, a raw
    string, a line comment or a macro continued with `\\` across lines."""
    result = []
    in_block_comment = False
    raw_end = None  # the `)delim"` that closes the raw string the line starts in
    continued = None  # PREPROCESSOR or COMMENT when the previous line ended with `\`
    for text in lines:
        started_inside = in_block_comment or raw_end is not None
        if continued is not None:
            kind = continued
            continued = None
            if text.rstrip().endswith("\\"):
                continued = kind
            result.append(Line(text, kind, ""))
            continue
        out = []
        i = 0
        n = len(text)
        line_comment = False
        while i < n:
            if in_block_comment:
                end = text.find("*/", i)
                if end < 0:
                    i = n
                    break
                in_block_comment = False
                i = end + 2
                out.append(" ")
                continue
            if raw_end is not None:
                end = text.find(raw_end, i)
                if end < 0:
                    i = n
                    break
                i = end + len(raw_end)
                raw_end = None
                out.append('""')
                continue
            c = text[i]
            if text.startswith("//", i):
                line_comment = True
                break
            if text.startswith("/*", i):
                in_block_comment = True
                i += 2
                continue
            raw = RAW_STRING.match(text, i)
            if raw and (i == 0 or not (text[i - 1].isalnum() or text[i - 1] == "_")):
                raw_end = ")" + raw.group(1) + '"'
                i = raw.end()
                continue
            if c == '"' or (c == "'" and not _is_digit_separator(text, i)):
                j = i + 1
                while j < n and text[j] != c:
                    j += 2 if text[j] == "\\" else 1
                out.append(c + c)
                i = j + 1
                continue
            out.append(c)
            i += 1
        code = "".join(out).strip()
        if line_comment and text.rstrip().endswith("\\"):
            continued = COMMENT
        if started_inside and not code:
            kind = COMMENT
        elif code.startswith("#"):
            kind = PREPROCESSOR
            if text.rstrip().endswith("\\"):
                continued = PREPROCESSOR
        elif code:
            kind = CODE
        elif text.strip():
            kind = COMMENT
        else:
            kind = BLANK
        result.append(Line(text, kind, code))
    return result


def _is_digit_separator(text: str, i: int) -> bool:
    """A `'` inside a number (`1'000'000`), not a character literal."""
    j = i
    while j > 0 and (text[j - 1].isalnum() or text[j - 1] in "_."):
        j -= 1
    return j < i and text[j].isdigit()


def _previous_at_indent(lines: list[Line], start: int, indent: int) -> int | None:
    """The nearest code line before `start` at `indent`, over deeper lines; None past a shallower one."""
    for k in range(start - 1, -1, -1):
        line = lines[k]
        if line.kind != CODE:
            continue
        if line.indent == indent:
            return k
        if line.indent < indent:
            return None
    return None


def _block_head(lines: list[Line], close: int) -> str | None:
    """The keyword heading the block that line `close` ends, SCOPE for a bare scope, or None when
    the block is neither."""
    indent = lines[close].indent
    open_ = _previous_at_indent(lines, close, indent)
    if open_ is None or lines[open_].code != "{":
        return None
    head = _previous_at_indent(lines, open_, indent)
    if head is not None:
        match = CONTROL_HEAD.match(lines[head].code)
        if match:
            return match.group(1)
    before = next((k for k in range(open_ - 1, -1, -1) if lines[k].kind == CODE), None)
    if before is None:
        return None
    code = lines[before].code
    if lines[before].indent < indent:
        # The scope opens its enclosing block, or a case's statements.
        return SCOPE if code == "{" or CASE_LABEL.match(code) else None
    return SCOPE if STATEMENT_END.search(code) else None


def _ends_braced_statement(lines: list[Line], close: int) -> bool:
    """Whether line `close` (a `}` that ends a statement with `;`) ends a multi-line braced statement,
    not a class, struct, union or enum definition."""
    code = lines[close].code
    if not BRACED_STATEMENT_END.match(code) or DO_WHILE_CLOSER.match(code):
        return False
    indent = lines[close].indent
    open_ = _previous_at_indent(lines, close, indent)
    while open_ is not None and ACCESS_SPECIFIER.match(lines[open_].code):
        open_ = _previous_at_indent(lines, open_, indent)
    if open_ is None or lines[open_].code != "{":
        return True
    head = _previous_at_indent(lines, open_, indent)
    return head is None or not TYPE_HEAD.match(lines[head].code)


def _assigns_at_top_level(code: str) -> bool:
    """Whether `code` has an `=` outside parentheses, brackets and braces that isn't part of `==`, `!=`,
    `<=`, `>=` or a compound assignment."""
    depth = 0
    for i, character in enumerate(code):
        if character in "([{":
            depth += 1
        elif character in ")]}":
            depth -= 1
        elif character == "=" and depth == 0:
            before = code[i - 1] if i > 0 else ""
            after = code[i + 1] if i + 1 < len(code) else ""
            if before not in "=!<>+-*/%&|^" and after != "=":
                return True
    return False


def _multi_line_assignment_end(lines: list[Line], start: int) -> int | None:
    """The last line of the declaration or assignment that line `start` begins, when it spans several
    lines; None when `start` begins no such statement."""
    line = lines[start]
    if line.kind != CODE or line.code.endswith(";") or NOT_AN_ASSIGNMENT.match(line.code) or not _assigns_at_top_level(line.code):
        return None
    previous = next((k for k in range(start - 1, -1, -1) if lines[k].kind == CODE), None)
    if previous is not None and not (STATEMENT_END.search(lines[previous].code) or LABEL.match(lines[previous].code)):
        return None  # line `start` continues another statement
    depth = 0
    for k in range(start, min(len(lines), start + 400)):
        if lines[k].kind != CODE:
            continue
        code = lines[k].code
        depth += sum(code.count(c) for c in "([{") - sum(code.count(c) for c in ")]}")
        if depth <= 0 and code.endswith(";"):
            return k if k > start else None
    return None


def _wants_empty_line_before(lines: list[Line], start: int) -> int | None:
    """Where an empty line goes before the statement at `start`: above the comments that lead to it, unless
    the line there is empty, opens a block or is a label."""
    top = start
    while top > 0 and lines[top - 1].kind == COMMENT:
        top -= 1
    if top == 0:
        return None
    above = lines[top - 1]
    if above.kind == BLANK or above.code.endswith("{") or LABEL.match(above.code):
        return None
    if above.kind == PREPROCESSOR:
        return None
    return top


def _wants_empty_line(lines: list[Line], close: int, head: str) -> bool:
    following = close + 1
    if following >= len(lines) or lines[following].kind == BLANK:
        return False
    # A comment after the block is judged by the code line it leads to.
    k = following
    while k < len(lines) and lines[k].kind in (COMMENT, BLANK):
        k += 1
    if k >= len(lines):
        return lines[following].kind == COMMENT
    nxt = lines[k]
    if nxt.kind == PREPROCESSOR:
        return not PREPROCESSOR_CONTINUING.match(nxt.code)
    if NO_LINE_BEFORE.match(nxt.code):
        return False
    if head == "do" and nxt.code.startswith("while"):
        return False
    return True


def fix_text(text: str) -> str:
    """`text` with one empty line after every control block, bare scope and multi-line braced statement
    that another statement follows, and around every multi-line declaration or assignment."""
    raw = text.split("\n")
    lines = _mask(raw)
    before = set()
    after = set()
    for k in range(len(lines)):
        end = _multi_line_assignment_end(lines, k)
        if end is None:
            continue
        top = _wants_empty_line_before(lines, k)
        if top is not None:
            before.add(top)
        if _wants_empty_line(lines, end, STATEMENT):
            after.add(end)
    out = []
    for k, line in enumerate(lines):
        if k in before and out and out[-1] != "":
            out.append("")
        out.append(line.text)
        if k in after:
            out.append("")
            continue
        if line.kind != CODE:
            continue
        if _ends_braced_statement(lines, k):
            if _wants_empty_line(lines, k, STATEMENT):
                out.append("")
            continue
        if line.code != "}" and not DO_WHILE_CLOSER.match(line.code):
            continue
        head = _block_head(lines, k)
        if head is None or (line.code != "}" and head != "do"):
            continue
        if _wants_empty_line(lines, k, head):
            out.append("")
    return "\n".join(out)


def main(argv: list[str]) -> int:
    check = bool(argv) and argv[0] == "--check"
    paths = argv[1:] if check else argv
    changed = []
    for name in paths:
        path = Path(name)
        try:
            text = path.read_text(encoding="utf-8")
        except (OSError, UnicodeDecodeError) as error:
            print(f"boxpp_blank_lines: {name}: {error}", file=sys.stderr)
            return 2
        fixed = fix_text(text)
        if fixed == text:
            continue
        changed.append(name)
        if not check:
            path.write_text(fixed, encoding="utf-8")
    if check:
        for name in changed:
            print(name)
        return 1 if changed else 0
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
