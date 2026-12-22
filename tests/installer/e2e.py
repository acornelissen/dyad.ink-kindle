"""End-to-end run of the installer page in Chromium, with the browser's
private file system (OPFS) standing in for the Kindle drive: pick, install
with fonts, compare every file with manifest.json, check a book on the drive
is kept and that a second pick sees the installed version.

    python3 tools/site.py --zip build/crosspoint-kindle-v<V>.zip --out build/site
    python3 -m http.server 8799 --bind 127.0.0.1 --directory build/site &
    uv run --no-project --with playwright python -I tests/installer/e2e.py \
        http://127.0.0.1:8799/ <chromium executable> /tmp/installer.png

The page's CSP is bypassed for the harness only (Playwright evaluates
strings). Not in CI: it needs a Chromium.
"""
import json
import sys

from playwright.sync_api import sync_playwright

URL = sys.argv[1]
EXE = sys.argv[2]
SHOT = sys.argv[3]

INIT = """
window.showDirectoryPicker = async () => {
  const r = await navigator.storage.getDirectory();
  const k = await r.getDirectoryHandle('Kindle', {create: true});
  const d = await k.getDirectoryHandle('documents', {create: true});
  await k.getDirectoryHandle('system', {create: true});
  const b = await (await d.getFileHandle('book.epub', {create: true})).createWritable();
  await b.write('my book'); await b.close();
  return k;
};
"""

WALK = """
async () => {
  const k = await (await navigator.storage.getDirectory()).getDirectoryHandle('Kindle');
  const out = {};
  async function walk(dir, prefix) {
    for await (const [name, h] of dir.entries()) {
      if (h.kind === 'file') out[prefix + name] = (await h.getFile()).size;
      else await walk(h, prefix + name + '/');
    }
  }
  await walk(k, '');
  return out;
}
"""

with sync_playwright() as p:
    browser = p.chromium.launch(executable_path=EXE)
    page = browser.new_page(viewport={"width": 1400, "height": 900}, device_scale_factor=2, bypass_csp=True)
    problems = []
    page.on("console", lambda m: m.type in ("error", "warning") and problems.append(m.text + " " + str(m.location.get("url"))))
    page.on("pageerror", lambda e: problems.append(str(e)))
    page.add_init_script(INIT)
    page.goto(URL)
    page.wait_for_function("document.getElementById('version').textContent.startsWith('Latest')")
    assert page.is_disabled("#pick"), "pick enabled before the ready box"
    page.select_option("#model", "pw3")
    page.check("#ready")
    page.click("#pick")
    page.wait_for_function("document.getElementById('drive-status').dataset.kind === 'ok'")
    print("drive:", page.text_content("#drive-status"))
    print("button:", page.text_content("#install"))
    page.click("#install")
    page.wait_for_function("!document.getElementById('step-done').hasAttribute('data-locked') || !document.getElementById('install-error').hidden", timeout=120000)
    err = page.text_content("#install-error") if page.is_visible("#install-error") else ""
    print("status:", page.text_content("#install-status"), "| error:", err)
    files = page.evaluate(WALK)
    manifest = json.loads(page.evaluate("fetch('manifest.json').then(r => r.text())"))
    want = {f["path"]: f["size"] for f in manifest["files"]}
    missing = [p for p in want if files.get(p) != want[p]]
    extra = sorted(set(files) - set(want))
    print("written:", len(files), "missing/mismatched:", missing, "extra:", extra)
    # Install again: the drive now has 0.4.0.
    page.click("#pick")
    page.wait_for_timeout(500)
    print("again:", page.text_content("#drive-status"), "|", page.text_content("#install"))
    page.wait_for_timeout(800)
    page.screenshot(path=SHOT, full_page=True)
    print("console problems:", problems)
    browser.close()
    ok = not err and not missing and extra == ["documents/book.epub"] and not problems
    print("E2E", "PASS" if ok else "FAIL")
    sys.exit(0 if ok else 1)
