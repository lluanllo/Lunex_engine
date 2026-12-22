"""Checks docs/AI (and CLAUDE.md) against the source, and the Graphify graph against the files.
  python scripts/CheckDocs.py            documentation, then the graph
  python scripts/CheckDocs.py --docs     only the documentation
  python scripts/CheckDocs.py --graph    only the graph
Text in backticks is checked: a path has to exist (with its :line inside the file) and the names of
a code reference (Class::Method, Function(), kConstant) have to appear in the source. It proves that
a reference exists, not that the sentence around it is right. Exit code: 0 when nothing is wrong."""
import json
import os
import re
import sys

ROOT = os.path.realpath(os.path.join(os.path.dirname(os.path.realpath(__file__)), ".."))
SOURCES = ["Lunex/src", "Lunex-Editor/src", "Lunex-Editor/assets/shaders", "Lunex-Runtime/src", "Lunex-ScriptCore/src",
           "Lunex-MasterServer/src", "Lunex-Tests/src", "Lunex-Tests/stub", "Lunex-Tests/smoke", "scripts", ".github"]
CODE = (".h", ".hpp", ".cpp", ".c", ".inl")
TEXT = CODE + (".glsl", ".vert", ".frag", ".comp", ".rgen", ".rmiss", ".rchit", ".rahit", ".py", ".lua", ".yml", ".bat",
               ".lunex", ".luplugin")
TOP = ("Lunex/", "Lunex-Editor/", "Lunex-Runtime/", "Lunex-ScriptCore/", "Lunex-MasterServer/", "Lunex-Tests/", "Sandbox/",
       "docs/", "Docs/", "scripts/", "vendor/", ".github/", ".claude/")
# Made on the user's machine by a build, a run or a download: they may be missing in a clean clone
GENERATED = ("bin/", "bin-int/", "graphify-out/", "vendor/DLSS", "vendor/Streamline", "vendor/assimp/lib")
# Names the documents use that are not in the engine's source
OUTSIDE = {"Lunex_games", "ENGINE_GAPS.md", "OutDir", "IntDir"}
IDENT = re.compile(r"[A-Za-z_][A-Za-z0-9_]*")
CODE_REF = re.compile(r"^~?[A-Za-z_][A-Za-z0-9_]*(<[^`]*>)?((::|\.|->)~?[A-Za-z_][A-Za-z0-9_]*(<[^`]*>)?)*(\(.*\))?( const)?$")


def source_files():
    for base in SOURCES:
        for folder, dirs, names in os.walk(os.path.join(ROOT, base)):
            dirs[:] = [d for d in dirs if d not in ("cache", "__pycache__", "bin", "obj")]
            for name in names:
                if name.endswith(TEXT):
                    yield os.path.join(folder, name)
    yield os.path.join(ROOT, "premake5.lua")


def read(path):
    with open(path, "rb") as f:
        return f.read().decode("utf-8", "replace")


def exists_exact(relative):
    """Case-sensitive existence: a wrong case works on Windows and fails on Linux."""
    folder = ROOT
    for part in relative.strip("/").split("/"):
        try:
            if part not in os.listdir(folder):
                return False
        except (NotADirectoryError, FileNotFoundError):
            return False
        folder = os.path.join(folder, part)
    return True


def check_path(token):
    """An error text, or None when the path is right."""
    match = re.match(r"^(.*?)(?::(\d+)(?:-(\d+))?)?$", token)
    path, line = match.group(1), match.group(3) or match.group(2)
    if any(c in path for c in "<>*{}$%") or path.startswith(GENERATED):
        return None   # a pattern, or something a build makes
    if not exists_exact(path):
        return "no such path"
    if line:
        full = os.path.join(ROOT, path)
        if os.path.isdir(full):
            return "a folder has no lines"
        count = read(full).count("\n") + 1
        if int(line) > count:
            return "the file has %d lines" % count
    return None


def check_docs():
    words = set()
    names = set()
    for path in source_files():
        words.update(IDENT.findall(read(path)))
        names.add(os.path.basename(path))
    folder = os.path.join(ROOT, "docs", "AI")
    documents = [os.path.join(folder, n) for n in sorted(os.listdir(folder)) if n.endswith(".md")]
    if os.path.isfile(os.path.join(ROOT, "CLAUDE.md")):
        documents.append(os.path.join(ROOT, "CLAUDE.md"))
    errors = paths = symbols = 0
    for document in documents:
        shown = os.path.relpath(document, ROOT).replace("\\", "/")
        fenced = False
        for number, text in enumerate(read(document).splitlines(), 1):
            if text.lstrip().startswith("```"):
                fenced = not fenced
                continue
            if fenced:
                continue
            for target in re.findall(r"\]\(([^)#\s]+)(?:#[^)]*)?\)", text):
                if "://" not in target and not os.path.exists(os.path.join(os.path.dirname(document), target)):
                    print("%s:%d: broken link: %s" % (shown, number, target))
                    errors += 1
            for token in re.findall(r"`([^`]+)`", text):
                problem = None
                if token in OUTSIDE or ("/" not in token and os.path.isfile(os.path.join(ROOT, token))):   # or a file at the root
                    continue
                if token.startswith(TOP) and " " not in token:
                    paths += 1
                    problem = check_path(token)
                elif re.match(r"^[\w.+-]+\.(h|cpp|glsl|lua|py)(:\d+)?$", token):
                    symbols += 1
                    if token.split(":")[0] not in names:
                        problem = "no source file with that name"
                elif CODE_REF.match(token):
                    # The names of the reference, not the arguments inside its parentheses
                    head = re.sub(r"\(.*$", "", token)
                    interesting = "::" in token or "(" in token or re.search(r"[a-z][A-Z]|_", head)
                    if interesting:
                        symbols += 1
                        missing = [w for w in IDENT.findall(head) if w not in words]
                        if missing:
                            problem = "not in the source: " + ", ".join(missing)
                if problem:
                    print("%s:%d: `%s`: %s" % (shown, number, token, problem))
                    errors += 1
    print("docs: %d documents, %d paths, %d symbols, %d wrong" % (len(documents), paths, symbols, errors))
    return errors


def check_graph():
    path = os.path.join(ROOT, "graphify-out", "graph.json")
    if not os.path.isfile(path):
        print("graph: graphify-out/graph.json is missing: run 'graphify update .'")
        return 1
    with open(path, encoding="utf-8") as f:
        graph = json.load(f)
    indexed = {}
    for node in graph["nodes"]:
        file = (node.get("source_file") or "").replace("\\", "/")
        if file:
            indexed.setdefault(file, []).append(node)
    current = {os.path.relpath(p, ROOT).replace("\\", "/") for p in source_files() if p.endswith(CODE)}
    gone = sorted(f for f in indexed if not os.path.exists(os.path.join(ROOT, f)))
    unindexed = sorted(current - set(indexed))
    built = os.path.getmtime(path)
    newer = sorted(f for f in current & set(indexed) if os.path.getmtime(os.path.join(ROOT, f)) > built)
    # The name of each class or function has to be near the line the graph gives for it
    looked = moved = 0
    for file in sorted(current & set(indexed)):
        lines = read(os.path.join(ROOT, file)).splitlines()
        for node in indexed[file]:
            where = re.match(r"^L(\d+)", str(node.get("source_location") or ""))
            label = IDENT.findall(re.sub(r"\(.*$", "", str(node.get("label") or "")))
            if not where or not label or str(node.get("label")).endswith(CODE) or node.get("file_type") != "code":
                continue
            looked += 1
            at = int(where.group(1))
            if label[-1] not in "\n".join(lines[max(0, at - 2):at + 4]):
                moved += 1
    print("graph: %d nodes, %d files; %d files gone, %d source files not indexed, %d changed after the graph; "
          "%d of %d symbols not at their line" % (len(graph["nodes"]), len(indexed), len(gone), len(unindexed), len(newer), moved, looked))
    for title, files in (("gone", gone), ("not indexed", unindexed), ("changed", newer)):
        for file in files[:15]:
            print("  %s: %s" % (title, file))
    stale = len(gone) + len(newer) + len(unindexed)
    if stale:
        print("graph: out of date: run 'graphify update .'")
    return stale


def main():
    only = sys.argv[1] if len(sys.argv) > 1 else ""
    errors = 0
    if only != "--graph":
        errors += check_docs()
    if only != "--docs":
        errors += check_graph()
    return 1 if errors else 0


if __name__ == "__main__":
    sys.exit(main())
