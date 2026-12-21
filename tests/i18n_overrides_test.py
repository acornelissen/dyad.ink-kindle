"""Checks for tools/i18n_overrides.py. Run: python3 tests/i18n_overrides_test.py"""
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent.parent / "tools"))
import i18n_overrides as o  # noqa: E402

ENGLISH = '\n'.join([
    '_language_name: "English"',
    '',
    'STR_BROWSE_FILES: "Browse Files"',
    'STR_PAGES: "%d of %d pages"',
    'STR_QUOTE: "Say \\"Hi\\""',
    '',
])


def fails(overrides, needle):
    try:
        o.apply(ENGLISH, overrides)
    except ValueError as e:
        assert needle in str(e), str(e)
        return
    raise AssertionError("expected a failure containing %r" % needle)


def main():
    out = o.apply(ENGLISH, '# comment\n\nSTR_BROWSE_FILES: "Browse files"\nSTR_PAGES: "Page %d of %d"\n')
    assert 'STR_BROWSE_FILES: "Browse files"' in out
    assert 'STR_PAGES: "Page %d of %d"' in out
    assert '_language_name: "English"' in out
    assert 'STR_QUOTE: "Say \\"Hi\\""' in out, "untouched lines stay byte for byte"
    assert out.endswith("\n"), "trailing newline kept"
    assert o.apply(ENGLISH, 'STR_QUOTE: "Say \\"hi\\""\n').count('STR_QUOTE: "Say \\"hi\\""') == 1

    fails('STR_NOT_THERE: "x"\n', "STR_NOT_THERE is not in english.yaml")
    fails('STR_PAGES: "%s of %d pages"\n', "changes the printf specifiers")
    fails('STR_PAGES: "%d pages"\n', "changes the printf specifiers")
    fails('STR_BROWSE_FILES: "100% files"\n', "changes the printf specifiers")
    fails('STR_BROWSE_FILES: Browse files\n', 'expected KEY: "value"')
    fails('STR_BROWSE_FILES: "a"\nSTR_BROWSE_FILES: "b"\n', "duplicate key")
    assert o.specifiers("%.1f%% at %02d:%lu %zu") == ["%.1f", "%%", "%02d", "%lu", "%zu"]
    print("i18n overrides: all passed")


if __name__ == "__main__":
    main()
