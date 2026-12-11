"""What the port changes in its copy of an app's Swift files, so they say on the Frame what they
say on a Vision Pro. Two things: `#Preview` blocks go (a macro only Xcode has), and a file that
asks `os(visionOS)` is answered yes (the copy asks `os(Linux)`), since the compiler can't be told
it builds for visionOS."""
import re

_PREVIEW = re.compile(r'^[ \t]*#Preview\b', re.M)
_VISION = re.compile(r'\bos\(\s*visionOS\s*\)')
_URL_LOADING = re.compile(r'\b(?:URLSession\w*|URLRequest|URLResponse|HTTPURLResponse|URLCache|URLCredential|HTTPCookie\w*)\b')
_IMPORT = re.compile(r'^[ \t]*(?:@\w+(?:\([^)]*\))?[ \t]+)*import[ \t]+(?:(?:struct|class|enum|protocol|func|var|let|typealias)[ \t]+)?(\w+)', re.M)


def imports(text):
    """The modules a Swift file imports."""
    return set(_IMPORT.findall(_blank(text)))


def declared(text):
    """The types a Swift file declares: each one's name -> the first type it says it is (a
    `struct Card: View` is a View), or '' when it names none."""
    code = _blank(text)
    found = {}
    for m in re.finditer(r'\b(?:struct|class|enum|protocol|actor|typealias)[ \t]+(\w+)(?:<[^>{]*>)?(?:[ \t]*:[ \t]*(\w+))?', code):
        if not _IMPORT.match(code, code.rfind('\n', 0, m.start()) + 1):
            found.setdefault(m.group(1), m.group(2) or '')
    return found


def loads_urls(text):
    """Whether a Swift file uses Foundation's URL loading, which is in a module of its own on Linux."""
    return bool(_URL_LOADING.search(_blank(text)))


def port(text):
    """The text to build, and what was changed: (text, previews taken out, visionOS questions answered)."""
    text, previews = _without_previews(text)
    asked = [m.span() for m in _VISION.finditer(_blank(text))]   # in code, not in a string or a comment
    for a, b in reversed(asked):
        text = text[:a] + 'os(Linux)' + text[b:]
    return text, previews, len(asked)


def _blank(text):
    """The text with its comments and string literals blanked, at the same length."""
    out, k, n = list(text), 0, len(text)

    def blank(a, b):
        for i in range(a, b):
            if out[i] != '\n':
                out[i] = ' '

    while k < n:
        two = text[k:k + 2]
        if two == '//':
            end = text.find('\n', k)
            end = n if end < 0 else end
        elif two == '/*':
            end, depth = k + 2, 1
            while end < n and depth:
                if text[end:end + 2] == '/*':
                    depth, end = depth + 1, end + 2
                elif text[end:end + 2] == '*/':
                    depth, end = depth - 1, end + 2
                else:
                    end += 1
        elif text[k] == '"':
            end = _string_end(text, k)
            blank(k + 1, end - 1)   # the quotes stay
            k = end
            continue
        else:
            k += 1
            continue
        blank(k, end)
        k = end
    return ''.join(out)


def _string_end(text, at):
    """Past the string literal that opens at `at`."""
    n = len(text)
    if text[at:at + 3] == '"""':
        end = text.find('"""', at + 3)
        while end > 0 and text[end - 1] == '\\':
            end = text.find('"""', end + 3)
        return n if end < 0 else end + 3
    k, depth = at + 1, 0
    while k < n:
        c = text[k]
        if c == '\\' and text[k + 1:k + 2] == '(':
            depth, k = depth + 1, k + 2
        elif c == '\\':
            k += 2
        elif depth and c == '(':
            depth, k = depth + 1, k + 1
        elif depth and c == ')':
            depth, k = depth - 1, k + 1
        elif c == '"' and not depth:
            return k + 1
        elif c == '\n' and not depth:
            return k   # never closed: stop at the line's end
        else:
            k += 1
    return n


def _without_previews(text):
    code = _blank(text)
    cut, at = [], 0
    while (m := _PREVIEW.search(code, at)):
        end = _closure_end(code, m.end())
        if end is None:
            at = m.end()
            continue
        if code[end:end + 1] == '\n':
            end += 1
        cut.append((m.start(), end))
        at = end
    for a, b in reversed(cut):
        text = text[:a] + text[b:]
    return text, len(cut)


def _closure_end(code, at):
    """Past a macro's arguments and the closure after them: `(...) { ... }` or `{ ... }`."""
    k = _pair(code, at, '(', ')') if code[at:at + 1] == '(' else at
    if k is None:
        return None
    while code[k:k + 1].isspace():
        k += 1
    return _pair(code, k, '{', '}') if code[k:k + 1] == '{' else None


def _pair(code, at, opens, closes):
    depth = 0
    for k in range(at, len(code)):
        if code[k] == opens:
            depth += 1
        elif code[k] == closes:
            depth -= 1
            if not depth:
                return k + 1
    return None
