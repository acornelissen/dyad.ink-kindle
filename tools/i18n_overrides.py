"""English string overrides for the Kindle build (i18n/english-overrides.yaml).

The firmware's english.yaml is never edited: tools/build.py copies the
translations, applies the overrides to the copy, runs the firmware's
gen_i18n.py on it and puts the generated files into the build mirror.

An override must name a key that english.yaml has, and must keep the
printf specifiers of the string it replaces (same ones, same order), so a
new upstream release cannot turn an override into a crash or a stale key
silently.

New keys the port needs (labels for values it adds to a firmware setting)
come from i18n/english-additions.yaml: each must start with STR_KINDLE_ and
be absent from english.yaml. They are appended to the English file; other
languages get the English text (gen_i18n.py fills missing keys).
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


ADDITION_PREFIX = "STR_KINDLE_"


def add(english_text, additions_text, additions_name="english-additions.yaml"):
    """Return english_text with the port's own keys appended, or raise ValueError."""
    additions = parse(additions_text, additions_name)
    english = {m.group(1) for m in map(LINE_RE.match, english_text.splitlines()) if m}
    errors = []
    for key in additions:
        if not key.startswith(ADDITION_PREFIX):
            errors.append("%s: %s must start with %s" % (additions_name, key, ADDITION_PREFIX))
        elif key in english:
            errors.append("%s: %s is now in english.yaml: drop it here" % (additions_name, key))
    if errors:
        raise ValueError("\n".join(errors))
    if not additions:
        return english_text
    lines = ['%s: "%s"' % (key, value) for key, value in additions.items()]
    return english_text.rstrip("\n") + "\n\n" + "\n".join(lines) + "\n"  # no comments: gen_i18n refuses them
