"""English string overrides for the Kindle build (i18n/english-overrides.yaml).

The firmware's english.yaml is never edited: tools/build.py copies the
translations, applies the overrides to the copy, runs the firmware's
gen_i18n.py on it and puts the generated files into the build mirror.

An override must name a key that english.yaml has, and must keep the
printf specifiers of the string it replaces (same ones, same order), so a
new upstream release cannot turn an override into a crash or a stale key
silently.
"""
import re

LINE_RE = re.compile(r'^(STR_\w+): "(.*)"$')
# printf conversions as the firmware uses them: %s %d %u %ld %lu %zu %.1f %02d %% ...
SPEC_RE = re.compile(r"%[-+ #0]*(?:\d+|\*)?(?:\.(?:\d+|\*))?(?:hh|h|ll|l|z|j|t|L)?[diouxXeEfgGcsp%]")


def parse(text, name):
    """KEY -> raw value (escapes kept). Blank lines and # comments are skipped."""
    out = {}
    for n, line in enumerate(text.splitlines(), 1):
        if not line.strip() or line.lstrip().startswith("#"):
            continue
        m = LINE_RE.match(line)
        if not m:
            raise ValueError("%s:%d: expected KEY: \"value\": %r" % (name, n, line))
        if m.group(1) in out:
            raise ValueError("%s:%d: duplicate key %s" % (name, n, m.group(1)))
        out[m.group(1)] = m.group(2)
    return out


def specifiers(value):
    return SPEC_RE.findall(value)


def apply(english_text, overrides_text, overrides_name="english-overrides.yaml"):
    """Return english_text with each overridden value replaced, or raise ValueError."""
    overrides = parse(overrides_text, overrides_name)
    english = {}
    for line in english_text.splitlines():
        m = LINE_RE.match(line)
        if m:
            english[m.group(1)] = m.group(2)
    errors = []
    for key, value in overrides.items():
        if key not in english:
            errors.append("%s: %s is not in english.yaml (renamed or removed upstream?)" % (overrides_name, key))
        elif specifiers(value) != specifiers(english[key]):
            errors.append("%s: %s changes the printf specifiers %s -> %s" %
                          (overrides_name, key, specifiers(english[key]), specifiers(value)))
    if errors:
        raise ValueError("\n".join(errors))
    lines = []
    for line in english_text.split("\n"):
        m = LINE_RE.match(line)
        if m and m.group(1) in overrides:
            line = '%s: "%s"' % (m.group(1), overrides[m.group(1)])
        lines.append(line)
    return "\n".join(lines)
