"""Reads the text format Xcode keeps a project in (project.pbxproj: an old-style property list)
into dicts, lists and strings."""
import re

_BARE = re.compile(r'[A-Za-z0-9_./$:-]+')
_SPACE = re.compile(r'(?:\s+|/\*.*?\*/|//[^\n]*)*', re.S)
_ESCAPES = {'n': '\n', 't': '\t', 'r': '\r', '"': '"', "'": "'", '\\': '\\', 'a': '\a', 'b': '\b', 'f': '\f', 'v': '\v'}


class PbxError(ValueError):
    pass


def loads(text):
    """The value a property list's text holds."""
    value, at = _value(text, _skip(text, 0))
    if _skip(text, at) != len(text):
        raise PbxError(f'something follows the list, at {at}')
    return value


def _skip(text, at):
    return _SPACE.match(text, at).end()


def _value(text, at):
    if at >= len(text):
        raise PbxError('it ends early')
    c = text[at]
    if c == '{':
        found = {}
        at = _skip(text, at + 1)
        while text[at:at + 1] != '}':
            key, at = _value(text, at)
            at = _expect(text, at, '=')
            found[key], at = _value(text, at)
            at = _expect(text, at, ';')
        return found, at + 1
    if c == '(':
        found = []
        at = _skip(text, at + 1)
        while text[at:at + 1] != ')':
            item, at = _value(text, at)
            found.append(item)
            at = _skip(text, at)
            if text[at:at + 1] == ',':
                at = _skip(text, at + 1)
        return found, at + 1
    if c in '"\'':
        return _quoted(text, at)
    if c == '<':   # data, in hex
        end = text.index('>', at)
        return bytes.fromhex(text[at + 1:end]), end + 1
    m = _BARE.match(text, at)
    if not m:
        raise PbxError(f'unexpected {c!r} at {at}')
    return m.group(), m.end()


def _expect(text, at, what):
    at = _skip(text, at)
    if text[at:at + 1] != what:
        raise PbxError(f'wanted {what!r} at {at}')
    return _skip(text, at + 1)


def _quoted(text, at):
    quote, out, k = text[at], [], at + 1
    while k < len(text) and text[k] != quote:
        if text[k] == '\\' and k + 1 < len(text):
            k += 1
            if text[k] == 'U' and re.match(r'[0-9A-Fa-f]{4}', text[k + 1:k + 5]):
                out.append(chr(int(text[k + 1:k + 5], 16)))
                k += 4
            else:
                out.append(_ESCAPES.get(text[k], text[k]))
        else:
            out.append(text[k])
        k += 1
    if k >= len(text):
        raise PbxError(f'a string that opens at {at} never closes')
    return ''.join(out), k + 1
