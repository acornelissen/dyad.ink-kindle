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


def add_fails(additions, needle):
    try:
        o.add(ENGLISH, additions)
    except ValueError as e:
        assert needle in str(e), str(e)
        return
    raise AssertionError("expected a failure containing %r" % needle)


def check_additions():
    out = o.add(ENGLISH, 'STR_KINDLE_BOOK_INFO: "Book info"\n')
    assert out.endswith('STR_KINDLE_BOOK_INFO: "Book info"\n'), out
    assert 'STR_BROWSE_FILES: "Browse Files"' in out
    assert o.add(ENGLISH, "# none\n") == ENGLISH
    add_fails('STR_BOOK_INFO: "x"\n', "must start with STR_KINDLE_")
    add_fails('STR_KINDLE_A: "x"\nSTR_KINDLE_A: "y"\n', "duplicate key")
    clash = ENGLISH + 'STR_KINDLE_X: "upstream"\n'
    try:
        o.add(clash, 'STR_KINDLE_X: "x"\n')
        raise AssertionError("expected a clash failure")
    except ValueError as e:
        assert "now in english.yaml" in str(e)


def main():
    check_additions()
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
