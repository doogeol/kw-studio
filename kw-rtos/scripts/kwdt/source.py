"""Source text: /include/ expansion, line markers, positions for messages."""
import bisect
import os
import re

from . import DtError

_INCLUDE_RE = re.compile(r'/include/[ \t]*"([^"\n]*)"')
_MARKER_RE = re.compile(r'#(?:line)?[ \t]+(\d+)[ \t]+"((?:[^"\\]|\\.)*)"(?:[ \t]+\d+)*[ \t]*\r?$')


def _marker(line):
    """(line number, file name) of a line marker, else None. The preprocessor writes a character of the name that is
    not printable ASCII as its bytes in octal."""
    m = _MARKER_RE.match(line)
    if not m:
        return None
    name = re.sub(rb'\\([0-7]{3}|.)', lambda x: bytes([int(x.group(1), 8) & 255]) if len(x.group(1)) == 3 else x.group(1),
                  m.group(2).encode('utf-8'))
    return int(m.group(1)), name.decode('utf-8', 'replace')


def _not_utf8(path, data, at):
    return DtError('not UTF-8 text (byte 0x%02x at offset %d)' % (data[at], at), (path, data.count(b'\n', 0, at) + 1))


def read_text(path):
    """The text of an input file. Whatever is wrong with the file becomes a DtError with its place."""
    try:
        with open(path, 'rb') as f:
            data = f.read()
    except OSError as e:
        raise DtError('cannot read %s: %s' % (path, e.strerror))
    try:
        text = data.decode('utf-8')
    except UnicodeDecodeError as e:
        # Of a preprocessed file the message names the file that was written by hand, if that has the bad byte, too.
        # 전처리 전의 원본 파일에도 잘못된 바이트가 있으면 메시지에 그 파일 이름을 표시한다.
        before = data[:e.start].decode('utf-8')
        origin = Source(before + '?', path).where[-1][0]
        if os.path.isfile(origin) and not os.path.samefile(origin, path):
            read_text(origin)
        raise _not_utf8(path, data, e.start) from None
    return text.replace('\r\n', '\n').replace('\r', '\n')


def expand_includes(path, incdirs, stack=(), files=None):
    """Return the text of `path` with every /include/ "file" replaced by the
    text of that file. Line markers of the form '# <line> "<file>"' (the form
    the C preprocessor writes) are inserted so that errors name the right
    file and line. stack: the real paths of the files that are being read. files: a list that takes the path of every
    file as it is read."""
    if files is not None:
        files.append(path)
    text = read_text(path)
    stack = stack + (os.path.realpath(path),)
    out = ['# 1 "%s"\n' % path]
    i, n, seg = 0, len(text), 0
    logical, first, start = path, 1, 0      # file named by the last line marker, number and position of the line after it
                                            # 마지막 줄 표시자가 가리키는 파일과 그 다음 줄의 번호 및 위치
    while i < n:
        c = text[i]
        if c == '"':
            i += 1
            while i < n and text[i] != '"' and text[i] != '\n':
                i += 2 if text[i] == '\\' else 1
            i += 1
        elif text.startswith('/*', i):
            j = text.find('*/', i + 2)
            i = n if j < 0 else j + 2
        elif text.startswith('//', i):
            j = text.find('\n', i)
            i = n if j < 0 else j
        elif c == '#' and (i == 0 or text[i - 1] == '\n'):
            j = text.find('\n', i)
            j = n if j < 0 else j
            m = _marker(text[i:j])
            if m:
                (first, logical), start = m, j + 1
            i = j
        elif text.startswith('/include/', i):
            m = _INCLUDE_RE.match(text, i)
            line = first + text.count('\n', start, i)
            if not m:
                raise DtError('/include/ must be followed by "file name"', (logical, line))
            name = m.group(1)
            cands = [os.path.join(os.path.dirname(logical), name)]
            cands += [os.path.join(d, name) for d in incdirs]
            found = [p for p in cands if os.path.isfile(p)]
            if not found:
                raise DtError('/include/ "%s": file not found (looked in: %s)'
                              % (name, ', '.join(os.path.dirname(p) or '.' for p in cands)),
                              (logical, line))
            if os.path.realpath(found[0]) in stack:
                raise DtError('/include/ "%s": the file includes itself' % name, (logical, line))
            out.append(text[seg:i])
            out.append('\n' + expand_includes(found[0], incdirs, stack, files))
            out.append('\n# %d "%s"\n' % (line, logical))
            i = seg = m.end()
        else:
            i += 1
    out.append(text[seg:])
    return ''.join(out)


class Source:
    """The text to parse plus a map from character position to (file, line).
    Line markers are consumed here and replaced by empty lines."""

    def __init__(self, text, name='<input>'):
        self.starts, self.where, out = [], [], []
        cur_file, cur_line, pos = name, 1, 0
        for raw in re.findall(r'[^\n]*\n|[^\n]+', text):
            m = _marker(raw.rstrip('\n')) if raw.startswith('#') else None
            self.starts.append(pos)
            if m:
                cur_line, cur_file = m
                self.where.append((cur_file, cur_line))
                piece = '\n' if raw.endswith('\n') else ''
            else:
                self.where.append((cur_file, cur_line))
                piece = raw
                cur_line += 1
            out.append(piece)
            pos += len(piece)
        self.text = ''.join(out)

    def loc(self, pos):
        i = bisect.bisect_right(self.starts, pos) - 1
        return self.where[max(i, 0)] if self.where else ('<input>', 1)
