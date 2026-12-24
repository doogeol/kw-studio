"""The files printed in a Markdown document: a line "<!-- file: <path> -->" followed by a fenced block.

usage: docblocks.py <document> <directory>     writes them below the directory, untouched when nothing has changed"""
import os
import re
import sys

BLOCK = re.compile(r'^<!-- file: (\S+) -->\n```\w*\n(.*?)^```$', re.M | re.S)


def blocks(text):
    found = BLOCK.findall(text)
    files = dict(found)
    if len(files) != len(found) or len(files) != text.count('<!-- file:'):
        raise ValueError('a file is printed twice, or a "file:" line has no block behind it')
    if any(os.path.isabs(name) or '..' in name.split('/') for name in files):
        raise ValueError('a path must stay below the directory')
    return files


def write(files, directory):
    for name, text in files.items():
        path = os.path.join(directory, name)
        os.makedirs(os.path.dirname(path), exist_ok=True)
        if os.path.exists(path):
            with open(path, encoding='utf-8') as f:
                if f.read() == text:
                    continue
        with open(path, 'w', encoding='utf-8') as f:
            f.write(text)


if __name__ == '__main__':
    if len(sys.argv) != 3:
        sys.exit(__doc__)
    with open(sys.argv[1], encoding='utf-8') as document:
        try:
            write(blocks(document.read()), sys.argv[2])
        except ValueError as e:
            sys.exit(f'{sys.argv[1]}: {e}')
