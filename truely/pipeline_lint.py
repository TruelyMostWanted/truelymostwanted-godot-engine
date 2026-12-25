#!/usr/bin/env python3
"""Finds code that builds with MSVC on Windows but fails in the GitHub Actions CI (GCC/Clang, -Werror, SCU).

Each check stands for a CI failure this fork had. See truely/PIPELINE-CONVENTIONS.md for the rules and reasons.
Usage: python truely/pipeline_lint.py [--base <ref>] <files...>
       python truely/pipeline_lint.py --set-version <x.y.z>   writes truely/version.txt and the names of the runs (P34)
  pre-commit passes the staged .cpp/.h files, workflows and truely/version.txt; --base compares new static functions against <ref>
  instead of the staged changes (for a whole branch: --base truely-godot-engine).
Exit code 1 when a finding is printed.
"""

import re
import subprocess
import sys
from pathlib import Path

VERSION_FILE = Path("truely/version.txt")
WORKFLOWS = Path(".github/workflows")
# P34: the Truely version in a workflow: Truely0.4.0-FullCI, or the default of the input `version`.
WORKFLOW_VERSION = re.compile(r"(?<=Truely)\d+\.\d+\.\d+(?=-)|(?<=inputs\.version \|\| ')\d+\.\d+\.\d+(?=')")

# P2: range-for binding `const String &` to a braced list of string literals (-Werror=range-loop-construct).
RANGE_FOR_TEMPORARIES = re.compile(r'for\s*\(\s*const\s+(String|StringName|NodePath)\s*&\s*\w+\s*:\s*\{\s*"')
# P3: names that are macros in MinGW's Windows headers.
MINGW_MACRO_NAMES = re.compile(r"\b(?:float|double|real_t|int|bool)\s+(near|far)\b")
# P12: names that are macros in system headers of some platform (Emscripten/musl limits.h, GCC/Clang predefines).
SYSTEM_MACRO_NAMES = re.compile(r"\b(PAGE_SIZE|PAGESIZE)\b|\b(?:float|double|int|bool|auto|String)\s+(linux|unix)\b")
# P4: a `static` free function; in an SCU build the .cpp files of a folder become one unit.
STATIC_FUNCTION = re.compile(r"^static\s+(?:inline\s+)?[\w:<>,\s\*&]+?\b(\w+)\s*\(", re.MULTILINE)
# P5: a local variable that is only the target of std::move (-Wunused-but-set-variable in Clang).
MOVE_TARGET = re.compile(r"^\s*(\w+)\s*=\s*std::move\(", re.MULTILINE)
# P15: range-for that copies each element of a range of the same class type (-Werror=range-loop-construct in Clang).
RANGE_FOR_COPY = re.compile(
    r"for\s*\(\s*const\s+(String|StringName|NodePath|Variant|Dictionary|Array|Packed\w+Array|(?:Ref|Vector|LocalVector)<[^>]+>)"
    r"\s+\w+\s*:\s*\{(?!\s*[\"'\d-])"
)
# P16: a static inline SafeNumeric/SafeFlag member without an initializer (GCC finds no default constructor).
STATIC_INLINE_SAFE = re.compile(r"static\s+inline\s+(Safe(?:Numeric<[^>]+>|Flag))\s+(\w+)\s*;")
# P17: a static inline array of a nested struct that has default member initializers (GCC rejects it).
STATIC_INLINE_ARRAY = re.compile(r"static\s+inline\s+(\w+)\s+\w+\s*\[")
MEMBER_INITIALIZER = re.compile(r"^\s*[\w:<>\s\*&]+\s+\w+\s*=\s*[^;()]+;", re.MULTILINE)
# P18: two string literals side by side inside a braced list (-Werror=string-concatenation in Clang).
ARRAY_INITIALIZER = re.compile(r"\[\w*\]\s*=\s*\{[^;]*\}\s*;")
SPLIT_LITERAL_IN_LIST = re.compile(r'[{,]\s*"(?:[^"\\\n]|\\.)*"\s+"(?:[^"\\\n]|\\.)*"\s*[,}]')
# P20: an enum cast of `CONSTANT + variable`; with an enum variable GCC rejects the mixed arithmetic (-Werror=enum-conversion).
ENUM_ARITHMETIC = re.compile(r"\b[A-Z]\w*(?:::[A-Z]\w*)?\(\s*((?:\w+::)*[A-Z][A-Z0-9_]+)\s*[+-]\s*([a-z_]\w*)\s*\)")
# P22: an index check of a parameter against 2, 4, 8 ...; for an enum with exactly that many values Clang calls it always false.
ENUM_INDEX_CHECK = re.compile(
    r"ERR_FAIL_INDEX(?:_V|_MSG|_V_MSG)?\(\s*(p_\w+)\s*,\s*(2|4|8|16|32|64|[A-Z][\w:]*\s*\+\s*1)\s*[,)]"
)
INTEGER_TYPES = {"int", "bool", "char", "short", "long", "unsigned", "size_t", "real_t", "float", "double"}
# P23: `condition ? FLAG : 0` with a flag of an enum whose type is wider than int (GCC -Werror=enum-conversion).
WIDE_ENUM = re.compile(r"\benum\s*(?:class\s+)?\w*\s*:\s*(?:u?int64_t|uint32_t)\s*\{([^}]*)\}")
# P19: an editor header in a test; export templates build the tests without the editor.
EDITOR_INCLUDE = re.compile(r'^#include "editor/', re.MULTILINE)
# P25: an inline thread_local member with a constructor; MinGW defines its TLS init function in every unit (ld: multiple definition).
INLINE_TLS = re.compile(
    r"\b(?:static\s+inline\s+thread_local|static\s+thread_local\s+inline|inline\s+thread_local\s+static|inline\s+static\s+thread_local|thread_local\s+static\s+inline|thread_local\s+inline\s+static)\s+"
    r"((?:String|StringName|NodePath|Variant|Array|Dictionary|Callable|Ref|Vector|LocalVector|List|HashMap|HashSet|TypedArray|Packed\w+Array)\b[\w:<>, ]*?)\s+(\w+)\s*[;={]"
)
# P24: a physics header in a test; the minimal template builds the tests with disable_physics_2d/3d=yes.
PHYSICS_INCLUDES = {
    "PHYSICS_2D_DISABLED": re.compile(r'^#include "(?:servers|scene)/physics_2d/', re.MULTILINE),
    "PHYSICS_3D_DISABLED": re.compile(r'^#include "(?:servers|scene)/physics_3d/', re.MULTILINE),
}
# P26: a YAML/TOML format in a test; the minimal template builds the tests with modules_enabled_by_default=no.
MODULE_FORMAT = re.compile(r'"\.?(?:yaml|yml|toml)"|\bFORMAT_(?:YAML|TOML)\b')
MODULE_FORMAT_MACRO = re.compile(r"MODULE_(?:YAML|TOML)_ENABLED")
# A line that only maps names (compares them, a `case` label, an extension lookup) or expects the format to be missing.
MODULE_FORMAT_NAME_ONLY = re.compile(
    r'(?:==|!=)\s*(?:[\w:]+::)?(?:"\.?(?:yaml|yml|toml)"|FORMAT_(?:YAML|TOML)\b)'
    r'|(?:"\.?(?:yaml|yml|toml)"|FORMAT_(?:YAML|TOML))\s*(?:==|!=)|^\s*case\b|^\s*CHECK_FALSE\(|\.is_(?:empty|null)\(\)\)|\w*extension\w*\(|\bERR_UNAVAILABLE\b'
)
# A block that checks the format at run time or registers its own implementation in the slot.
MODULE_FORMAT_RUNTIME = re.compile(r"\bhas_format_implementation\(|\bregister_(?:format|codec)\(")
# P28: a socket client in a test that treats every status other than CONNECTED as closed (macOS connects later).
SOCKET_NOT_CONNECTED = re.compile(r"get_status\(\)\s*!=\s*StreamPeer(?:TCP|UDS)::STATUS_CONNECTED\b")
# P29: a control that scene/register_scene_types.cpp registers only with the advanced GUI, created in a test.
ADVANCED_GUI_MACRO = re.compile(r"\bADVANCED_GUI_DISABLED\b")
# Editor code never builds without the advanced GUI.
ADVANCED_GUI_GUARDS = re.compile(r"\bADVANCED_GUI_DISABLED\b|\bTOOLS_ENABLED\b")
# P32: a `static` function in a test; with all its callers behind a guard it is unused when the guard is off.
STATIC_TEST_HELPER = re.compile(
    r"^[ \t]*static\s+(?:inline\s+)?(?:const\s+)?[\w:<>,\s\*&]+?\b(\w+)\s*\([^;{]*\)\s*(?:const\s*)?\{", re.MULTILINE
)
# P35: a std name without its own include; on Windows (MSVC, MinGW) other headers bring many along, on Linux they do not.
STD_RANGE_ACCESS = re.compile(r"\bstd::(size|ssize|data|empty|c?r?begin|c?r?end)\s*\(")
STD_INCLUDES = {
    "algorithm": "sort|stable_sort|min|max|minmax|clamp|find|find_if|fill|copy|count|reverse|lower_bound|upper_bound"
    "|all_of|any_of|none_of|unique|remove_if|min_element|max_element|transform",
    "array": "array",
    "chrono": "chrono",
    "functional": "function|hash|less|greater|invoke|bind|ref|cref",
    "limits": "numeric_limits",
    "memory": "unique_ptr|shared_ptr|weak_ptr|make_unique|make_shared|addressof",
    "mutex": "mutex|lock_guard|unique_lock|scoped_lock|once_flag|call_once",
    "numeric": "accumulate|iota|gcd|lcm",
    "optional": "optional|nullopt|make_optional",
    "string": "string|wstring|u16string|u32string|to_string|stoi|stol|stod",
    "string_view": "string_view",
    "thread": "thread|this_thread",
    "tuple": "tuple|make_tuple|tie",
    "vector": "vector",
}
STD_HEADERS = {name: header for header, names in STD_INCLUDES.items() for name in names.split("|")}
STD_NAME = re.compile(rf"\bstd::({'|'.join(sorted(STD_HEADERS, key=len, reverse=True))})\b")
SYSTEM_INCLUDE = re.compile(r"^\s*#\s*include\s*<([^>]+)>", re.MULTILINE)
THREADS_MACRO = re.compile(r"\bTHREADS_ENABLED\b")
# P36: a test that needs more than a release template has: the editor hint (else `is_editor_hint()` stays false) and the
# argument names of methods (else `arg1`, `arg2`). `TOOLS_ENABLED` includes `DEBUG_ENABLED`.
TEST_NEEDS = [
    (
        re.compile(r"\bset_editor_hint\(\s*true\s*\)"),
        re.compile(r"\bTOOLS_ENABLED\b"),
        "`set_editor_hint(true)` outside `#ifdef TOOLS_ENABLED`; in an export template the hint stays false",
    ),
    (
        re.compile(r"\bget_builtin_method_argument_name\(|\barguments\[\d+\]\.name\b"),
        re.compile(r"\b(?:DEBUG|TOOLS)_ENABLED\b"),
        "argument name checked outside `#ifdef DEBUG_ENABLED`; a release template calls every argument `arg1`, `arg2`",
    ),
]
BLOCK_TOKEN = re.compile(r'"(?:[^"\\\n]|\\.)*"|\'(?:[^\'\\\n]|\\.)*\'|[{}]')
RAW_STRING = re.compile(r'R"([^(\s]*)\((.*?)\)\1"', re.DOTALL)

# P30: a local, range-for variable or lambda parameter named like a field of its class or a base class (-Werror=shadow).
CLASS_HEAD = re.compile(r"^class\s+(?:\w+\s+)?(\w+)\s*(?:final\s*)?:\s*public\s+([\w:]+)", re.MULTILINE)
FIELD = re.compile(
    r"^\s+(?:mutable\s+|const\s+)*[\w:<>\*&,\s]+?[\s\*&]+(?!operator\b)(\w+)\s*(?:=[^;]*|\{[^;]*\}|\[[^\]]*\])?;\s*$"
)
NESTED_FIELD = re.compile(r"^\s*\}\s*(\w+)\s*;")
STATIC_MEMBER = re.compile(r"^\s+static\s+[^;(]*?\b(\w+)\s*\(")
MEMBER_FUNCTION = re.compile(r"^[\w:<>\*&,\s]*?\b(\w+)::(~?\w+)\s*\(")
LOCAL_DECL = re.compile(r"^\s+(?:const\s+)*[\w:]+(?:<[^;=()]*>)?[\s\*&]+(\w+)\s*(?:=|\{|;)")
RANGE_FOR_NAME = re.compile(r"for\s*\((?:const\s+)?[\w:<>\*&\s]+?[\s\*&]+(\w+)\s*:(?!:)")
LAMBDA_PARAMS = re.compile(r"\]\s*\(([^)]*)\)")
LOCAL_TYPE = re.compile(r"^\s*(?:struct|class|union)\s+\w*[^;]*\{")
NOT_A_TYPE = {"return", "delete", "else", "case", "goto", "throw", "using", "typedef", "new"}
_CLASS_INDEX: dict[str, tuple[str, set[str], set[str]]] = {}

BASE = "HEAD"


def _strip_comments(text: str) -> str:
    text = re.sub(r"/\*.*?\*/", lambda m: "\n" * m.group(0).count("\n"), text, flags=re.DOTALL)
    return re.sub(r"//[^\n]*", "", text)


def _blank_raw_strings(text: str) -> str:
    # Raw strings may span lines on purpose: keep their line breaks, drop the rest.
    return RAW_STRING.sub(lambda m: 'R""' + "\n" * m.group(0).count("\n"), text)


def _open_string_lines(text: str) -> list[int]:
    """P1: lines where a string literal is still open at the end (a tool wrote a real line break for \\n)."""
    found = []
    carried = None  # A string continued by a backslash line splice (valid C++) stays open on the next line.
    for number, line in enumerate(_blank_raw_strings(text).split("\n"), 1):
        in_string, carried = carried, None
        i = 0
        while i < len(line):
            c = line[i]
            if in_string:
                if c == "\\":
                    i += 1
                elif c == in_string:
                    in_string = None
            elif line.startswith("//", i):
                break
            elif c in "\"'":
                if c == "'" and i > 0 and line[i - 1].isdigit():
                    i += 1  # Digit separator: 1'000.
                    continue
                in_string = c
            i += 1
        if in_string == '"' and line.rstrip().endswith("\\"):
            carried = in_string
        elif in_string == '"':
            found.append(number)
    return found


NAMED_NAMESPACE = re.compile(r"^namespace\s+\w+\s*\{", re.MULTILINE)


def _static_functions(text: str) -> set[str]:
    code = _strip_comments(text)
    # Functions inside a named namespace (e.g. `namespace TestX {` in tests) don't clash across files.
    namespace = NAMED_NAMESPACE.search(code)
    if namespace:
        code = code[: namespace.start()]
    return {m.group(1) for m in STATIC_FUNCTION.finditer(code)}


def _added_text(path: Path) -> str:
    # Only what this change adds: upstream folders already build in SCU with their own duplicates.
    commands = [["git", "diff", "-U0", BASE, "--", str(path)]]
    if BASE == "HEAD":
        commands.insert(0, ["git", "diff", "--cached", "-U0", "--", str(path)])
    for command in commands:
        result = subprocess.run(command, capture_output=True, text=True, encoding="utf-8", errors="replace")
        added = "\n".join(
            line[1:] for line in result.stdout.split("\n") if line.startswith("+") and not line.startswith("+++")
        )
        if added:
            return added
    return ""


def _top_level_blocks(code: str) -> list[tuple[int, int]]:
    """Spans of the top-level `{...}` blocks (functions, TEST_CASEs); namespace braces do not count."""
    spans, depth, start = [], 0, 0
    for m in BLOCK_TOKEN.finditer(code):
        token = m.group(0)
        if token == "{":
            before = code[max(0, m.start() - 80) : m.start()]
            if depth == 0 and re.search(r'(?:namespace\s*\w*|extern\s+"C")\s*$', before):
                continue
            if depth == 0:
                start = m.start()
            depth += 1
        elif token == "}" and depth > 0:
            depth -= 1
            if depth == 0:
                spans.append((start, m.end()))
    return spans


def _conditional_lines(lines: list[str]) -> list[bool]:
    """Per line: whether any `#if`/`#ifdef`/`#ifndef` encloses it."""
    depth, inside = 0, []
    for line in lines:
        directive = re.match(r"\s*#\s*(if|ifdef|ifndef|endif)\b", line)
        if directive and directive.group(1) == "endif":
            depth = max(0, depth - 1)
        inside.append(depth > 0)
        if directive and directive.group(1) != "endif":
            depth += 1
    return inside


def _unguarded_helper_findings(path: Path, code: str, macro: re.Pattern[str] | None = None) -> list[str]:
    """P32: a `static` helper outside every `#if` whose uses are all inside one (-Werror=unused-function when off).
    With `macro` only the branches that need it count, so a use in the `#else` branch is fine."""
    lines = code.split("\n")
    inside = _guarded_lines(lines, macro) if macro else _conditional_lines(lines)
    findings = []
    for m in STATIC_TEST_HELPER.finditer(code):
        line = code.count("\n", 0, m.start(1))
        if inside[line]:
            continue
        uses = [n for n, text in enumerate(lines) if n != line and re.search(rf"\b{re.escape(m.group(1))}\b", text)]
        if not uses or not all(inside[n] for n in uses):
            continue  # Class members and unused helpers are not this rule.
        findings.append(
            f"{path}:{line + 1}: P32 `static {m.group(1)}()` is only used behind a preprocessor guard; move it inside the same `#if` (GCC/Clang -Werror=unused-function when the guard is off)"
        )
    return findings


def _guarded_lines(lines: list[str], macro: re.Pattern[str]) -> list[bool]:
    """Per line: whether an enclosing branch has `macro` in the sense that makes the code safe: defined for an
    `_ENABLED` macro (`#ifdef`, `#if defined()`), not defined for a `_DISABLED` one (`#ifndef`, `#if !defined()`).
    `#else` turns the conditions of its `#if`/`#elif` around; `#elif` turns around the ones before it."""
    guarded, stack = [], []  # A frame: (condition, negated) per branch of one #if, the earlier ones negated.
    for line in lines:
        directive = re.match(r"\s*#\s*(if|ifdef|ifndef|elif|else|endif)\b(.*)", line)
        if directive:
            kind, condition = directive.groups()
            if kind in ("if", "ifdef", "ifndef"):
                stack.append([(condition, kind == "ifndef")])
            elif kind == "elif" and stack:
                stack[-1] = [(c, True) for c, _ in stack[-1]] + [(condition, False)]
            elif kind == "else" and stack:
                stack[-1] = [(c, True) for c, _ in stack[-1]]
            elif kind == "endif" and stack:
                stack.pop()
        guarded.append(any(_guards(condition, negated, macro) for frame in stack for condition, negated in frame))
    return guarded


def _guards(condition: str, negated: bool, macro: re.Pattern[str]) -> bool:
    """Whether a branch with `condition` (turned around if `negated`) is a safe branch for a name `macro` matches."""
    for m in macro.finditer(condition):
        # `!M` or `!defined(M)` reads the macro as not defined.
        not_defined = re.search(r"!\s*(?:defined\s*\(?\s*)?$", condition[: m.start()]) is not None
        if (not_defined != negated) == m.group(0).endswith("_DISABLED"):
            return True
    return False


_advanced_gui_memnew: re.Pattern[str] | None = None


def _advanced_gui_pattern() -> re.Pattern[str]:
    """`memnew(<class>)` for every class registered inside `#ifndef ADVANCED_GUI_DISABLED`, read from the checkout."""
    global _advanced_gui_memnew
    if _advanced_gui_memnew is None:
        register = Path("scene/register_scene_types.cpp")
        names = []
        if register.is_file():
            lines = register.read_text(encoding="utf-8", errors="replace").split("\n")
            for line, guarded in zip(lines, _guarded_lines(lines, ADVANCED_GUI_MACRO)):
                m = re.search(r"GDREGISTER_\w*CLASS\((\w+)\)", line)
                if m and guarded:
                    names.append(m.group(1))
        _advanced_gui_memnew = re.compile(rf"\bmemnew\(\s*({'|'.join(names)})\s*\)") if names else re.compile(r"(?!)")
    return _advanced_gui_memnew


def _advanced_gui_findings(path: Path, code: str) -> list[str]:
    findings = []
    lines = code.split("\n")
    guarded = _guarded_lines(lines, ADVANCED_GUI_GUARDS)
    pattern = _advanced_gui_pattern()
    for number, line in enumerate(lines, 1):
        m = pattern.search(line)
        if m and not guarded[number - 1]:
            findings.append(
                f"{path}:{number}: P29 `{m.group(0)}` in a test without `#ifndef ADVANCED_GUI_DISABLED`; the minimal"
                f" template (disable_advanced_gui=yes) does not register {m.group(1)}: no signals, no theme"
            )
    return findings


_module_classes: dict[str, str] | None = None


def _module_class_map() -> dict[str, str]:
    """Class -> MODULE_<X>_ENABLED for every class the register_*_types.cpp files register only inside that guard."""
    global _module_classes
    if _module_classes is None:
        _module_classes = {}
        for register in (
            "core/register_core_types.cpp",
            "servers/register_server_types.cpp",
            "scene/register_scene_types.cpp",
        ):
            path = Path(register)
            if not path.is_file():
                continue
            lines = path.read_text(encoding="utf-8", errors="replace").split("\n")
            stack: list[str | None] = []
            for line in lines:
                directive = re.match(r"\s*#\s*(if|ifdef|ifndef|elif|else|endif)\b(.*)", line)
                if directive:
                    kind, condition = directive.groups()
                    if kind in ("if", "ifdef"):
                        module = re.search(r"\bMODULE_\w+_ENABLED\b", condition)
                        stack.append(module.group(0) if module and "!" not in condition else None)
                    elif kind == "ifndef":
                        stack.append(None)
                    elif kind in ("elif", "else") and stack:
                        stack[-1] = None
                    elif kind == "endif" and stack:
                        stack.pop()
                    continue
                m = re.search(r"GDREGISTER_\w*CLASS\((\w+)\)", line)
                guard = next((s for s in reversed(stack) if s), None)
                if m and guard:
                    _module_classes[m.group(1)] = guard
    return _module_classes


def _module_class_findings(path: Path, code: str) -> list[str]:
    findings: list[str] = []
    classes = _module_class_map()
    if not classes:
        return findings
    lines = code.split("\n")
    usage = re.compile(rf"\bmemnew\(\s*({'|'.join(classes)})\s*\)|\"({'|'.join(classes)})\"")
    guards: dict[str, list[bool]] = {}
    for number, line in enumerate(lines, 1):
        for m in usage.finditer(line):
            name = m.group(1) or m.group(2)
            macro = classes[name]
            if macro not in guards:
                guards[macro] = _guarded_lines(lines, re.compile(rf"\b{macro}\b"))
            if not guards[macro][number - 1]:
                findings.append(
                    f"{path}:{number}: P31 `{name}` in a test without `#ifdef {macro}`; builds without that module"
                    f" (the minimal template) do not register it"
                )
    return findings


def _module_format_findings(path: Path, code: str) -> list[str]:
    findings = []
    lines = code.split("\n")
    guarded = _guarded_lines(lines, MODULE_FORMAT_MACRO)
    blocks = _top_level_blocks(code)
    offset = 0
    for number, line in enumerate(lines, 1):
        start, offset = offset, offset + len(line) + 1
        m = MODULE_FORMAT.search(line)
        if not m or guarded[number - 1] or MODULE_FORMAT_NAME_ONLY.search(line):
            continue
        block = next((code[a:b] for a, b in blocks if a <= start < b), "")
        if MODULE_FORMAT_RUNTIME.search(block):
            continue
        findings.append(
            f"{path}:{number}: P26 `{m.group(0)}` in a test without `#ifdef MODULE_YAML_ENABLED`/`MODULE_TOML_ENABLED`"
            " or a `has_format_implementation()` check; the minimal template builds the tests without these modules"
        )
    return findings


def _class_index() -> dict[str, tuple[str, set[str], set[str]]]:
    # Class -> (base, fields, static functions) of every engine header; built once per run.
    if _CLASS_INDEX:
        return _CLASS_INDEX
    for folder in ("core", "scene", "servers", "editor", "modules", "platform", "drivers", "main"):
        for header in Path(folder).rglob("*.h"):
            if "thirdparty" in header.parts:
                continue
            text = _strip_comments(header.read_text(encoding="utf-8", errors="replace"))
            for m in CLASS_HEAD.finditer(text):
                start = text.find("{", m.end())
                depth, end = 0, start
                while 0 <= end < len(text):
                    depth += {"{": 1, "}": -1}.get(text[end], 0)
                    if depth == 0:
                        break
                    end += 1
                fields, statics, level = set(), set(), 0
                for line in text[start + 1 : end].split("\n"):
                    after = max(0, level + line.count("{") - line.count("}"))
                    stripped = line.strip()
                    if (
                        level == 0
                        and "(" not in re.split(r"[={]", line)[0]
                        and not stripped.startswith(("using", "typedef", "friend", "enum", "#"))
                    ):
                        field = FIELD.match(line)
                        if field:
                            fields.add(field.group(1))
                    nested = NESTED_FIELD.match(line)
                    if nested and after == 0:
                        fields.add(nested.group(1))
                    if level == 0:
                        static = STATIC_MEMBER.match(line)
                        if static:
                            statics.add(static.group(1))
                    level = after
                _CLASS_INDEX[m.group(1)] = (m.group(2).split("::")[-1], fields, statics)
    return _CLASS_INDEX


def _inherited_fields(name: str) -> set[str]:
    index, fields, seen = _class_index(), set(), 0
    while name in index and seen < 40:
        base, own, _ = index[name]
        fields |= own
        name, seen = base, seen + 1
    return fields


def _shadow_findings(path: Path, raw: str) -> list[str]:
    # Only lines this change adds: GCC stops at the first error, so older code may hide more, but it built before.
    added = {line.strip() for line in _added_text(path).split("\n") if line.strip()}
    if not added:
        return []
    findings, fields, local_type_depth = [], set(), 0
    for number, line in enumerate(_strip_comments(raw).split("\n"), 1):
        function = MEMBER_FUNCTION.match(line) if line[:1].isalpha() else None
        if function:
            cls = function.group(1)
            static = function.group(2) in _class_index().get(cls, ("", set(), set()))[2]
            fields, local_type_depth = (set() if static else _inherited_fields(cls)), 0
            continue
        if line.startswith("}"):
            fields = set()
            continue
        if local_type_depth:
            local_type_depth = max(0, local_type_depth + line.count("{") - line.count("}"))
            continue
        if LOCAL_TYPE.match(line):
            local_type_depth = max(0, line.count("{") - line.count("}"))
            continue
        if not fields or line.strip() not in added:
            continue
        names = []
        local = LOCAL_DECL.match(line)
        if local and line.split()[0] not in NOT_A_TYPE:
            names.append(local.group(1))
        names += RANGE_FOR_NAME.findall(line)
        for params in LAMBDA_PARAMS.findall(line):
            names += [words[-1] for words in (re.findall(r"\w+", p) for p in params.split(",")) if words]
        for name in names:
            if name in fields:
                findings.append(
                    f"{path}:{number}: P30 `{name}` shadows a field of its class or a base class (GCC -Werror=shadow); rename it"
                )
    return findings


def _std_include_findings(path: Path, code: str) -> list[str]:
    """P35: std names whose header neither the file nor its own header includes. `std::size()` and its family count in
    the whole file, the other names only in lines this change adds (older code built before)."""
    includes = set(SYSTEM_INCLUDE.findall(code))
    header = path.with_suffix(".h")
    if path.suffix == ".cpp" and header.is_file():
        includes |= set(SYSTEM_INCLUDE.findall(_strip_comments(header.read_text(encoding="utf-8", errors="replace"))))
    added = {line.strip() for line in _strip_comments(_added_text(path)).split("\n") if line.strip()}
    findings = []
    for number, line in enumerate(code.split("\n"), 1):
        if "iterator" not in includes:
            for m in STD_RANGE_ACCESS.finditer(line):
                findings.append(
                    f"{path}:{number}: P35 `std::{m.group(1)}()` without `#include <iterator>` (only Windows builds get it from other headers);"
                    " the size of an array is `std_size()` of core/typedefs.h"
                )
        if line.strip() not in added:
            continue
        for m in STD_NAME.finditer(line):
            if STD_HEADERS[m.group(1)] not in includes:
                findings.append(
                    f"{path}:{number}: P35 `std::{m.group(1)}` without `#include <{STD_HEADERS[m.group(1)]}>` in the file"
                    " or its own header (only Windows builds may get it from others); use the engine's own type or add the include"
                )
    return findings


def _test_needs_findings(path: Path, code: str) -> list[str]:
    """P36: in `tests/` and `modules/*/tests/`, what an export template lacks stands behind its macro."""
    lines = code.split("\n")
    findings = []
    for need, macro, problem in TEST_NEEDS:
        for number, (line, guarded) in enumerate(zip(lines, _guarded_lines(lines, macro)), 1):
            if need.search(line) and not guarded:
                findings.append(f"{path}:{number}: P36 {problem}")
    return findings


def check(paths: list[Path]) -> list[str]:
    findings = []
    for path in paths:
        if path.suffix not in (".cpp", ".h", ".hpp", ".inc") or "thirdparty" in path.parts or not path.is_file():
            continue
        raw = path.read_text(encoding="utf-8", errors="replace")
        for number in _open_string_lines(raw):
            findings.append(f"{path}:{number}: P1 string literal with a real line break; write \\n")
        code = _strip_comments(raw)
        findings.extend(_std_include_findings(path, code))
        for m in RANGE_FOR_TEMPORARIES.finditer(code):
            line = code.count("\n", 0, m.start()) + 1
            findings.append(
                f"{path}:{line}: P2 `const {m.group(1)} &` over a list of string literals; iterate `const char *`"
            )
        for m in RANGE_FOR_COPY.finditer(code):
            line = code.count("\n", 0, m.start()) + 1
            findings.append(
                f"{path}:{line}: P15 range-for copies every `{m.group(1)}` (Clang -Wrange-loop-construct); bind `const {m.group(1)} &`"
            )
        for m in STATIC_INLINE_SAFE.finditer(code):
            line = code.count("\n", 0, m.start()) + 1
            findings.append(
                f"{path}:{line}: P16 `static inline {m.group(1)} {m.group(2)};` has no initializer (GCC); write `{m.group(2)}{{ 0 }}` or `{{ false }}`"
            )
        for m in STATIC_INLINE_ARRAY.finditer(code):
            body = re.search(rf"\bstruct\s+{re.escape(m.group(1))}\s*\{{(.*?)\n\s*\}};", code[: m.start()], re.DOTALL)
            if body and MEMBER_INITIALIZER.search(body.group(1)):
                line = code.count("\n", 0, m.start()) + 1
                findings.append(
                    f"{path}:{line}: P17 static inline array of nested `{m.group(1)}` with default member initializers (GCC); drop them, static storage is zero"
                )
        for array in ARRAY_INITIALIZER.finditer(code):
            for m in SPLIT_LITERAL_IN_LIST.finditer(array.group(0)):
                line = code.count("\n", 0, array.start() + m.start()) + 1
                findings.append(
                    f"{path}:{line}: P18 two string literals side by side in an array (Clang -Wstring-concatenation); write one literal"
                )
        for m in ENUM_ARITHMETIC.finditer(code):
            line = code.count("\n", 0, m.start()) + 1
            findings.append(
                f"{path}:{line}: P20 `{m.group(1)} + {m.group(2)}` inside an enum cast (GCC -Wenum-conversion if both are enums); write `int({m.group(1)}) + int({m.group(2)})`"
            )
        for m in ENUM_INDEX_CHECK.finditer(code):
            declared = re.findall(rf"([\w:]+)\s+{re.escape(m.group(1))}\s*[,)=]", code[: m.start()])
            kind = declared[-1].split("::")[-1] if declared else ""
            if not kind or kind in INTEGER_TYPES or re.fullmatch(r"u?int\d+_t", kind):
                continue
            line = code.count("\n", 0, m.start()) + 1
            findings.append(
                f"{path}:{line}: P22 `{kind} {m.group(1)}` checked against `{m.group(2)}` (Clang: always false when the enum cannot hold that value); write `int({m.group(1)})` or compare with a `_MAX` value"
            )
        for wide in WIDE_ENUM.finditer(code):
            for name in re.findall(r"\b([A-Z][A-Z0-9_]+)\s*(?:=|,)", wide.group(1)):
                for m in re.finditer(rf"\?\s*{name}\s*:\s*0\b|\?\s*0\s*:\s*{name}\b", code):
                    line = code.count("\n", 0, m.start()) + 1
                    findings.append(
                        f"{path}:{line}: P23 `{name}` of a 32/64-bit enum against `0` in `?:` (GCC -Wenum-conversion); write `uint32_t({name}) : 0u`"
                    )
        for m in INLINE_TLS.finditer(code):
            line = code.count("\n", 0, m.start()) + 1
            findings.append(
                f"{path}:{line}: P25 `inline thread_local {m.group(1)} {m.group(2)}` (MinGW ld: multiple definition of its TLS init function); declare it `static thread_local` and define it in the .cpp"
            )
        for m in MINGW_MACRO_NAMES.finditer(code):
            line = code.count("\n", 0, m.start()) + 1
            findings.append(f"{path}:{line}: P3 `{m.group(1)}` is a MinGW macro; rename it (e.g. {m.group(1)}_value)")
        for m in SYSTEM_MACRO_NAMES.finditer(code):
            line = code.count("\n", 0, m.start()) + 1
            name = m.group(1) or m.group(2)
            findings.append(
                f"{path}:{line}: P12 `{name}` is a macro in system headers (Web, Linux); use a prefixed name"
            )
        for m in MOVE_TARGET.finditer(code):
            name = m.group(1)
            before = code[: m.start()].split("\n")[-30:]
            if not any(re.match(rf"^\s*[\w:<>,\s]+\s+{re.escape(name)}\s*;", line) for line in before):
                continue  # A member or a variable declared further away: the move is its use.
            rest = code[m.end() :]
            scope = rest[: rest.find("\n}")] if "\n}" in rest else rest
            after = scope.split(";", 1)[1] if ";" in scope else ""
            if not re.search(rf"\b{re.escape(name)}\b", after):
                line = code.count("\n", 0, m.start()) + 1
                findings.append(
                    f"{path}:{line}: P5 `{name}` is set by std::move and never read (Clang -Wunused-but-set-variable); use it, e.g. {name}.clear()"
                )
        parts = (
            path.resolve().relative_to(Path.cwd().resolve()).parts
            if path.resolve().is_relative_to(Path.cwd().resolve())
            else ()
        )
        if len(parts) > 1 and parts[0] == "tests" and EDITOR_INCLUDE.search(code) and "TOOLS_ENABLED" not in code:
            findings.append(
                f"{path}: P19 test includes an editor header without `#ifdef TOOLS_ENABLED`; export templates build tests without the editor"
            )
        if len(parts) > 1 and parts[0] == "tests":
            for macro, include in PHYSICS_INCLUDES.items():
                if include.search(code) and macro not in code:
                    findings.append(
                        f"{path}: P24 test includes a physics header without `#ifndef {macro}`; the minimal template links the tests without that server (undefined reference)"
                    )
        if parts[:1] == ("tests",) or (parts[:1] == ("modules",) and parts[2:3] == ("tests",)):
            findings += _test_needs_findings(path, code)
        if path.suffix == ".cpp" and len(parts) > 1 and parts[0] != "tests":
            # Outside the tests only helpers that this change adds: upstream files stay as they are.
            added = _added_text(path)
            findings += [
                f
                for f in _unguarded_helper_findings(path, code, THREADS_MACRO)
                if f.split("`")[1].split()[1].split("(")[0] in added
            ]
        if path.suffix == ".cpp" and len(parts) > 1 and parts[0] == "tests":
            findings += _module_format_findings(path, code)
            findings += _module_class_findings(path, code)
            findings += _unguarded_helper_findings(path, code)
            if parts[1] != "editor":
                findings += _advanced_gui_findings(path, code)
            for start, end in _top_level_blocks(code):
                block_text = code[start:end]
                found = SOCKET_NOT_CONNECTED.search(block_text)
                # A block that also handles StreamPeerTLS works on a stream that was already connected.
                if found and "STATUS_CONNECTING" not in block_text and "StreamPeerTLS::STATUS_" not in block_text:
                    line = code.count("\n", 0, start + found.start()) + 1
                    findings.append(
                        f"{path}:{line}: P28 a status other than STATUS_CONNECTED is treated as closed; STATUS_CONNECTING"
                        " is still alive (macOS finishes a localhost connect on a later poll): only CONNECTED reads"
                    )
        if path.suffix == ".cpp" and len(parts) > 2 and parts[0] == "tests" and parts[1] != ".scu":
            folder = "/" + "/".join(parts[1:-1])
            scu = Path("scu_builders.py")
            if scu.is_file() and f'"{folder}"' not in scu.read_text(encoding="utf-8"):
                findings.append(
                    f"{path}: P13 test folder `tests{folder}` is missing in the tests list of scu_builders.py; SCU builds skip it (undefined ForceLink symbol)"
                )
        if path.suffix == ".cpp":
            findings.extend(_shadow_findings(path, raw))
            new_names = _static_functions(raw) & _static_functions(_added_text(path))
            for other in sorted(path.parent.glob("*.cpp")):
                if other.resolve() == path.resolve():
                    continue
                for name in sorted(new_names & _static_functions(other.read_text(encoding="utf-8", errors="replace"))):
                    findings.append(
                        f"{path}: P4 static function `{name}` also in {other.name}; SCU builds join the folder, give it a file prefix"
                    )
    return findings


def _split_expression(text: str, operator: str) -> "list[str]":
    """Splits a GitHub expression at an operator outside of quotes and parentheses."""
    parts, depth, quoted, start, i = [], 0, False, 0, 0
    while i < len(text):
        if text[i] == "'":
            quoted = not quoted
        elif not quoted:
            depth += (text[i] == "(") - (text[i] == ")")
            if depth == 0 and text.startswith(operator, i):
                parts.append(text[start:i].strip())
                i += len(operator)
                start = i
                continue
        i += 1
    return [*parts, text[start:].strip()]


def _run_name_problem(name: str, version: str) -> str:
    """What is wrong with a run-name, else an empty text."""
    if re.search(r"[._]sha\b", name):
        return "shows a commit hash of 40 characters"
    if not name.isascii():
        return "has an emoji or another character that is not ASCII"
    kind = r"-[A-Za-z]\w*(\{\d\})? \("
    if not name.startswith("${{"):
        return (
            ""
            if re.match(rf"Truely{re.escape(version)}{kind}", name)
            else f"does not start with `Truely{version}-<kind> (`"
        )
    if not name.endswith("}}") or name.count("${{") != 1:
        return "must be one single expression or start with the plain text"
    # Every result of `a && x || b && y || z` is checked: a pattern in format(), or a typed name with the right start.
    for result in _split_expression(name[3:-2].strip(), "||"):
        value = _split_expression(result, "&&")[-1]
        if value == "inputs.name" and f"startsWith(inputs.name, 'Truely{version}-" in result:
            continue
        first = re.match(r"format\((.*)\)$", value)
        patterns = re.findall(r"'([^']*)'", _split_expression(first[1], ",")[0]) if first else []
        patterns = [text for text in patterns if "{" in text]
        # `{0}, Release`: {0} is the name of the run that started this one.
        good = rf"(Truely({re.escape(version)}|\{{0\}}){kind}.*\)|\{{0\}}, [A-Z]\w*(\{{\d\}})?)"
        if not patterns or not all(re.fullmatch(good, text) for text in patterns):
            return f"has a result that is not `Truely{version}-<kind> (<what>)`: {value[:80]}"
    return ""


def check_workflow(path: Path, version: str) -> "list[str]":
    """P34: every run says in its name what it tests or does, in the pattern Truely<version>-<kind> (<what>)."""
    text = path.read_text(encoding="utf-8")
    block = re.search(r"^[\"']?on[\"']?:(.*(?:\n(?:[ #].*)?)*)", text, re.MULTILINE)
    triggers = re.findall(r"^  (\w+):", block[1], re.MULTILINE) or re.findall(r"\w+", block[1]) if block else []
    if not set(triggers) - {"workflow_call"}:
        return []  # Only called by another workflow: it never has a run of its own.
    found = re.search(r"^run-name:(.*(?:\n .*)*)", text, re.MULTILINE)
    if not found:
        return [
            f"{path}: P34 no `run-name`; the list of runs must say what is tested, also after a push or another run"
        ]
    name = " ".join(re.sub(r"\s#.*$", "", found[1]).split()).removeprefix(">- ").strip('"')
    problem = _run_name_problem(name, version)
    findings = [f"{path}: P34 `run-name` {problem}"] if problem else []
    # A run-name cannot read truely/version.txt, so the number stands in the workflow and must not get old.
    for number, line in enumerate(text.splitlines(), 1):
        for old in WORKFLOW_VERSION.findall("" if line.lstrip().startswith("#") else line):
            if old != version:
                findings.append(
                    f"{path}:{number}: P34 says {old}, truely/version.txt says {version};"
                    " run `python truely/pipeline_lint.py --set-version <x.y.z>`"
                )
    return findings


def set_version(version: str) -> int:
    """Writes truely/version.txt and the version in the names of the runs."""
    if not re.fullmatch(r"\d+\.\d+\.\d+", version):
        print("--set-version needs MAJOR.MINOR.PATCH")
        return 1
    VERSION_FILE.write_text(version + "\n", encoding="utf-8", newline="\n")
    for path in sorted(WORKFLOWS.glob("*.yml")):
        lines = path.read_text(encoding="utf-8").splitlines(keepends=True)
        new = [s if s.lstrip().startswith("#") else WORKFLOW_VERSION.sub(version, s) for s in lines]
        if new != lines:
            path.write_text("".join(new), encoding="utf-8", newline="\n")
            print(f"{path}: {version}")
    return 0


def main() -> int:
    global BASE
    args = sys.argv[1:]
    if len(args) == 2 and args[0] == "--set-version":
        return set_version(args[1])
    if len(args) >= 2 and args[0] == "--base":
        BASE = args[1]
        args = args[2:]
    paths = [Path(p) for p in args]
    workflows = {p for p in paths if p.suffix in (".yml", ".yaml")}
    sources = [p for p in paths if p not in workflows and p != VERSION_FILE]
    findings = check(sources)
    if VERSION_FILE in paths:  # A new version touches the name of every run.
        workflows |= set(WORKFLOWS.glob("*.yml"))
    for workflow in sorted(workflows):
        findings += check_workflow(workflow, VERSION_FILE.read_text(encoding="utf-8").strip())
    for finding in findings:
        print(finding)
    if findings:
        print("See truely/PIPELINE-CONVENTIONS.md.")
    return 1 if findings else 0


if __name__ == "__main__":
    sys.exit(main())
