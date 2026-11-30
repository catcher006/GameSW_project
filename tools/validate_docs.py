"""Enforce Notion-only documentation; no Markdown generation mode."""
from pathlib import Path, PurePosixPath
import argparse
import json
import os
import subprocess
import sys

ROOT = Path(__file__).resolve().parents[1]
ALLOWED = frozenset({'README.md', 'AGENTS.md'})
MARKDOWN_SUFFIXES = frozenset({'.md', '.markdown', '.mdown', '.mkd', '.mdx'})


def violations(paths):
    return sorted(path for path in paths
                  if PurePosixPath(path).suffix.lower() in MARKDOWN_SUFFIXES and path not in ALLOWED)


def working_paths(root):
    for base, dirs, files in os.walk(root, followlinks=False):
        dirs[:] = [d for d in dirs if d != '.git']
        for name in files:
            yield (Path(base) / name).relative_to(root).as_posix()


def main(argv=None):
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--staged', action='store_true', help='Also check the complete Git index')
    args = parser.parse_args(argv)
    problems = [f'Forbidden local document: {p}' for p in violations(working_paths(ROOT))]
    for path in ALLOWED:
        if not (ROOT / path).is_file():
            problems.append(f'Missing required entry point: {path}')
    if args.staged:
        result = subprocess.run(['git', 'ls-files', '--cached', '-z'], cwd=ROOT, capture_output=True, check=True)
        paths = result.stdout.decode('utf-8').rstrip('\0').split('\0')
        problems.extend(f'Forbidden indexed document (stage its removal): {p}' for p in violations(paths))
    mapping = ROOT / 'docs/notion-map.json'
    if not mapping.is_file():
        problems.append('Missing Notion document routing map')
    else:
        data = json.loads(mapping.read_text(encoding='utf-8'))
        for key, entry in data['targets'].items():
            if not entry['url'].startswith('https://app.notion.com/p/'):
                problems.append(f'Invalid Notion target: {key}')
    if problems:
        print('\n'.join(problems))
        print('Update the responsible Notion page. Do not add local Markdown or expand the allowlist without an explicit user request.')
        return 1
    print('PASS: only README.md and AGENTS.md are permitted locally; Notion routing map is valid.')
    return 0


if __name__ == '__main__':
    sys.exit(main())
