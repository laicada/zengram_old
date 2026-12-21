#!/usr/bin/env python3
"""Merge a Telegram Desktop release into the current branch.

Usage: upstream_merge.py <tag or branch of telegramdesktop/tdesktop> [--commit]

Merges the upstream ref with history, so git sees what Zengram changed since
the last merged release and only real overlaps conflict. Conflicts that come
back on every release are settled here by rule (see RULES and the functions
below). Whatever is left is printed, and the exit code is 1.

Without --commit the merge is left staged for a look; with it, a clean merge
is committed and .github/upstream-version is set to the merged ref.
"""
import pathlib
import re
import subprocess
import sys

UPSTREAM = 'https://github.com/telegramdesktop/tdesktop.git'
ROOT = pathlib.Path(subprocess.check_output(
    ['git', 'rev-parse', '--show-toplevel'], text=True).strip())
VERSION_FILE = ROOT / '.github/upstream-version'

# Files where upstream's version is taken and only Zengram's identity lines
# (lines that start with one of these patterns) are put back from ours.
IDENTITY_LINES = {
    'Telegram/SourceFiles/core/version.h': [
        r'constexpr auto AppId\b',
        r'constexpr auto AppNameOld\b',
        r'constexpr auto AppName\b',
        r'constexpr auto AppFile\b',
    ],
    'Telegram/Resources/winrc/Telegram.rc': [
        r'\s*VALUE "CompanyName"',
        r'\s*VALUE "FileDescription"',
        r'\s*VALUE "ProductName"',
    ],
    'Telegram/Resources/winrc/Updater.rc': [
        r'\s*VALUE "CompanyName"',
        r'\s*VALUE "FileDescription"',
        r'\s*VALUE "ProductName"',
    ],
}

# Whole files where one side always wins.
KEEP_OURS = {'README.md', 'changelog.txt'}
TAKE_THEIRS = {'Telegram/build/libraries_prune.sh'}


def git(*args, check=True, capture=True):
    result = subprocess.run(
        ['git', *args], cwd=ROOT, text=True,
        stdout=subprocess.PIPE if capture else None)
    if check and result.returncode != 0:
        sys.exit(f'git {" ".join(args)} failed')
    return result.stdout if capture else ''


def unmerged():
    """{path: set of stages present} for every conflicted path."""
    files = {}
    for line in git('ls-files', '-u').splitlines():
        meta, path = line.split('\t', 1)
        files.setdefault(path, set()).add(int(meta.split()[2]))
    return files


def show(stage, path):
    return git('show', f':{stage}:{path}')


def resolve_identity(path, patterns):
    ours = show(2, path).splitlines(keepends=True)
    theirs = show(3, path).splitlines(keepends=True)
    for pattern in patterns:
        mine = [l for l in ours if re.match(pattern, l)]
        if len(mine) != 1:
            return False
        hits = [i for i, l in enumerate(theirs) if re.match(pattern, l)]
        if len(hits) != 1:
            return False
        theirs[hits[0]] = mine[0]
    (ROOT / path).write_text(''.join(theirs), newline='')
    git('add', path)
    return True


def main():
    if len(sys.argv) < 2:
        sys.exit(__doc__)
    ref = sys.argv[1]
    commit = '--commit' in sys.argv[2:]

    if git('status', '--porcelain', '--untracked-files=no').strip():
        sys.exit('Working tree is not clean.')
    git('fetch', '--no-tags', UPSTREAM,
        f'+refs/tags/{ref}:refs/upstream/{ref}'
        if re.fullmatch(r'v\d+(\.\d+)+', ref)
        else f'+refs/heads/{ref}:refs/upstream/{ref}', capture=False)
    target = f'refs/upstream/{ref}'
    if git('merge-base', 'HEAD', target, check=False).strip() == '':
        sys.exit('No common history with upstream: the link to the '
                 'upstream release Zengram started from is missing.')

    git('merge', '--no-ff', '--no-commit', '-m',
        f'Merge Telegram Desktop {ref}', target, check=False, capture=False)

    # Upstream's own CI, issue bots and templates never run here.
    for path, stages in unmerged().items():
        if path.startswith('.github/') and 2 not in stages:
            git('rm', '-q', '--', path)
    added = git('diff', '--cached', '--name-only', '--diff-filter=A',
                'HEAD').splitlines()
    for path in added:
        if path.startswith('.github/'):
            git('rm', '-q', '-f', '--', path)

    for path, stages in unmerged().items():
        if path in KEEP_OURS and 2 in stages:
            git('checkout', '--ours', '--', path)
            git('add', path)
        elif path in TAKE_THEIRS and 3 in stages:
            git('checkout', '--theirs', '--', path)
            git('add', path)
        elif path in IDENTITY_LINES and stages >= {2, 3}:
            if not resolve_identity(path, IDENTITY_LINES[path]):
                print(f'! could not apply identity rule to {path}')

    # The Windows build keeps tinyasr/tinylid sources through this prune list.
    prune = (ROOT / 'Telegram/build/libraries_prune.sh').read_text()
    if './tinyasr/*' not in prune or './tinylid/*' not in prune:
        print('! libraries_prune.sh no longer keeps tinyasr/tinylid sources')

    left = sorted(unmerged())
    if left:
        print('Conflicts left to resolve by hand:')
        for path in left:
            print(f'  {path}')
        sys.exit(1)

    VERSION_FILE.write_text(ref + '\n')
    git('add', str(VERSION_FILE.relative_to(ROOT)))
    prepare = git('diff', '--cached', '--name-only', 'HEAD', '--',
                  'Telegram/build/prepare/prepare.py').strip()
    if prepare:
        print('Note: prepare.py changed, the Windows build will rebuild all '
              'libraries (many hours, several chained runs).')
    if commit:
        git('commit', '-q', '--no-edit', capture=False)
        print(f'Merged {ref}.')
    else:
        print(f'Merged {ref} cleanly; review and run git commit.')


if __name__ == '__main__':
    main()
