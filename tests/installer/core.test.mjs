// Tests for installer/core.js against an in-memory stand-in for the File
// System Access API.  node --test tests/installer/
import assert from "node:assert/strict";
import { test } from "node:test";
import {
  SCRIPTLET,
  fileUrl,
  inspectDrive,
  install,
  installedVersion,
  parseManifest,
  partOf,
  planInstall,
  sha256,
} from "../../installer/core.js";

// --- a fake drive ---------------------------------------------------------
class FakeFile {
  constructor(name) {
    this.kind = "file";
    this.name = name;
    this.data = new Uint8Array(0);
    this.failWrite = false;
    this.corrupt = false;
  }
  async getFile() {
    const d = this.corrupt ? this.data.slice(0, -1) : this.data;
    return new Blob([d]);
  }
  async createWritable() {
    if (this.failWrite) throw Object.assign(new Error("full"), { name: "QuotaExceededError" });
    const chunks = [];
    return {
      write: async (buf) => chunks.push(new Uint8Array(buf)),
      close: async () => {
        this.data = new Uint8Array(await new Blob(chunks).arrayBuffer());
      },
    };
  }
}
class FakeDir {
  constructor(name) {
    this.kind = "directory";
    this.name = name;
    this.entries = new Map();
  }
  async getDirectoryHandle(name, opts = {}) {
    let e = this.entries.get(name);
    if (!e && opts.create) this.entries.set(name, (e = new FakeDir(name)));
    if (!e || e.kind !== "directory") throw Object.assign(new Error(name), { name: "NotFoundError" });
    return e;
  }
  async getFileHandle(name, opts = {}) {
    let e = this.entries.get(name);
    if (!e && opts.create) this.entries.set(name, (e = new FakeFile(name)));
    if (!e || e.kind !== "file") throw Object.assign(new Error(name), { name: "NotFoundError" });
    return e;
  }
  at(path) {
    let d = this;
    for (const s of path.split("/")) d = d && d.entries.get(s);
    return d;
  }
  paths(prefix = "") {
    const out = [];
    for (const [n, e] of this.entries)
      out.push(...(e.kind === "file" ? [prefix + n] : e.paths(prefix + n + "/")));
    return out.sort();
  }
}
function kindleDrive() {
  const root = new FakeDir("Kindle");
  root.entries.set("documents", new FakeDir("documents"));
  root.entries.set("system", new FakeDir("system"));
  root.at("documents").entries.set("book.epub", Object.assign(new FakeFile("book.epub"), { data: new Uint8Array([7]) }));
  return root;
}

// --- a fake site ----------------------------------------------------------
const enc = new TextEncoder();
const CONTENT = {
  [SCRIPTLET]: "#!/bin/sh\necho start\n",
  "extensions/crosspoint/bin/crosspoint": "ELF binary",
  "extensions/crosspoint/VERSION": "0.4.0\n",
  "fonts/Literata/Literata[opsz,wght].ttf": "font bytes",
};
async function manifestFor(content = CONTENT) {
  const files = [];
  for (const [path, text] of Object.entries(content)) {
    const b = enc.encode(text);
    files.push({ path, size: b.length, sha256: await sha256(b) });
  }
  return { version: "0.4.0", files, zip: { name: "crosspoint-kindle-v0.4.0.zip", size: 10 } };
}
const BASE = "https://example.test/installer/";
function siteFetch(content = CONTENT, log = []) {
  return async (url, opts) => {
    log.push({ url, opts });
    const path = decodeURIComponent(new URL(url).pathname.replace("/installer/files/", ""));
    if (!(path in content)) return new Response("no", { status: 404 });
    return new Response(enc.encode(content[path]));
  };
}

// --- tests ----------------------------------------------------------------
test("partOf: only the scriptlet, the app folder and font folders", () => {
  assert.equal(partOf(SCRIPTLET), "app");
  assert.equal(partOf("extensions/crosspoint/bin/crosspoint"), "app");
  assert.equal(partOf("fonts/EB Garamond/EBGaramond[wght].ttf"), "fonts");
  for (const p of [
    "documents/other.sh",
    "documents/book.epub",
    "extensions/other/x",
    "extensions/crosspoint",
    "fonts/x.ttf",
    "fonts/a/b/c.ttf",
    "system/x",
    "extensions/crosspoint/../../system/x",
    "extensions/crosspoint/./x",
    "extensions/crosspoint//x",
    "/extensions/crosspoint/x",
    "extensions/crosspoint/.hidden",
    "extensions/crosspoint/x.",
    "extensions/crosspoint/x ",
    "extensions\\crosspoint\\x",
    "extensions/crosspoint/a:b",
    "extensions/crosspoint/" + "a".repeat(120),
    "",
    null,
    42,
  ])
    assert.equal(partOf(p), null, String(p));
});

test("parseManifest accepts a good list", async () => {
  const m = parseManifest(JSON.stringify(await manifestFor()));
  assert.equal(m.version, "0.4.0");
  assert.equal(m.files.length, 4);
  assert.equal(m.zip.name, "crosspoint-kindle-v0.4.0.zip");
});

test("parseManifest refuses bad lists", async () => {
  const good = await manifestFor();
  const variants = [
    "not json",
    "[]",
    JSON.stringify({ ...good, version: "1.0" }),
    JSON.stringify({ ...good, version: "0.4.0<script>" }),
    JSON.stringify({ ...good, files: [] }),
    JSON.stringify({ ...good, files: [...good.files, { ...good.files[1], path: "system/evil" }] }),
    JSON.stringify({ ...good, files: [...good.files, { ...good.files[1], path: "Extensions/crosspoint/bin/CROSSPOINT".toLowerCase() }] }),
    JSON.stringify({ ...good, files: good.files.map((f, i) => (i === 1 ? { ...f, size: -1 } : f)) }),
    JSON.stringify({ ...good, files: good.files.map((f, i) => (i === 1 ? { ...f, size: 1e12 } : f)) }),
    JSON.stringify({ ...good, files: good.files.map((f, i) => (i === 1 ? { ...f, sha256: "ABC" } : f)) }),
    JSON.stringify({ ...good, files: good.files.filter((f) => f.path !== SCRIPTLET) }),
    JSON.stringify({ ...good, files: good.files.filter((f) => !f.path.endsWith("bin/crosspoint")) }),
    JSON.stringify({ ...good, zip: { name: "../evil.zip", size: 1 } }),
    "x".repeat(300 * 1024),
  ];
  for (const v of variants) assert.throws(() => parseManifest(v), /installer site/, v.slice(0, 120));
});

test("planInstall: fonts optional, Library entry last", async () => {
  const m = parseManifest(JSON.stringify(await manifestFor()));
  const withFonts = planInstall(m, { fonts: true }).map((f) => f.path);
  assert.equal(withFonts[0], "fonts/Literata/Literata[opsz,wght].ttf");
  assert.equal(withFonts.at(-1), SCRIPTLET);
  const noFonts = planInstall(m, { fonts: false }).map((f) => f.path);
  assert.ok(!noFonts.some((p) => p.startsWith("fonts/")));
  assert.equal(noFonts.at(-1), SCRIPTLET);
});

test("inspectDrive tells a Kindle drive from a folder inside one", async () => {
  assert.equal(await inspectDrive(kindleDrive()), "kindle");
  assert.equal(await inspectDrive(new FakeDir("documents")), "inside");
  assert.equal(await inspectDrive(new FakeDir("Downloads")), "other");
  const noSystem = kindleDrive();
  noSystem.entries.delete("system");
  assert.equal(await inspectDrive(noSystem), "other");
});

test("installedVersion reads extensions/crosspoint/VERSION strictly", async () => {
  const root = kindleDrive();
  assert.equal(await installedVersion(root), "");
  const app = await (await root.getDirectoryHandle("extensions", { create: true })).getDirectoryHandle("crosspoint", { create: true });
  await app.getDirectoryHandle("bin", { create: true });
  assert.equal(await installedVersion(root), "unknown");
  const vf = await app.getFileHandle("VERSION", { create: true });
  vf.data = enc.encode("0.3.2\n");
  assert.equal(await installedVersion(root), "0.3.2");
  vf.data = enc.encode("<b>hi</b>");
  assert.equal(await installedVersion(root), "unknown");
  vf.data = enc.encode("0".repeat(100));
  assert.equal(await installedVersion(root), "unknown");
});

test("install writes every file, keeps the books, reports progress", async () => {
  const root = kindleDrive();
  const m = parseManifest(JSON.stringify(await manifestFor()));
  const plan = planInstall(m, { fonts: true });
  const log = [];
  const progress = [];
  await install(root, plan, { base: BASE, fetchFn: siteFetch(CONTENT, log), onProgress: (p) => progress.push(p) });
  assert.deepEqual(root.paths(), [
    "documents/CrossPoint Reader.sh",
    "documents/book.epub",
    "extensions/crosspoint/VERSION",
    "extensions/crosspoint/bin/crosspoint",
    "fonts/Literata/Literata[opsz,wght].ttf",
  ]);
  assert.equal(new TextDecoder().decode(root.at(SCRIPTLET).data), CONTENT[SCRIPTLET]);
  assert.equal(progress.at(-1).done, plan.length);
  assert.ok(log.every((r) => r.opts.redirect === "error"));
  assert.ok(log.some((r) => r.url.endsWith("files/documents/CrossPoint%20Reader.sh")));
  assert.ok(log.some((r) => r.url.endsWith("Literata%5Bopsz%2Cwght%5D.ttf")));
  assert.equal(await installedVersion(root), "0.4.0");
});

test("install stops on a tampered download before writing it", async () => {
  const root = kindleDrive();
  const m = parseManifest(JSON.stringify(await manifestFor()));
  const tampered = { ...CONTENT, "extensions/crosspoint/bin/crosspoint": "ELF binarY" };
  await assert.rejects(
    install(root, planInstall(m, { fonts: false }), { base: BASE, fetchFn: siteFetch(tampered) }),
    (e) => /checksum/.test(e.message) && e.path === "extensions/crosspoint/bin/crosspoint",
  );
  assert.equal(root.at("extensions/crosspoint/bin/crosspoint"), undefined);
  assert.equal(root.at(SCRIPTLET), undefined, "no Library entry after a failed install");
});

test("install reports a missing file, a full drive and a bad read-back", async () => {
  const m = parseManifest(JSON.stringify(await manifestFor()));
  const plan = planInstall(m, { fonts: false });
  const missing = { ...CONTENT };
  delete missing["extensions/crosspoint/VERSION"];
  await assert.rejects(install(kindleDrive(), plan, { base: BASE, fetchFn: siteFetch(missing) }), /download/);

  const full = kindleDrive();
  const docs = full.at("documents");
  docs.entries.set("CrossPoint Reader.sh", Object.assign(new FakeFile("CrossPoint Reader.sh"), { failWrite: true }));
  await assert.rejects(install(full, plan, { base: BASE, fetchFn: siteFetch() }), /full/);

  const flaky = kindleDrive();
  flaky.at("documents").entries.set("CrossPoint Reader.sh", Object.assign(new FakeFile("CrossPoint Reader.sh"), { corrupt: true }));
  await assert.rejects(install(flaky, plan, { base: BASE, fetchFn: siteFetch() }), /read back/);
});

test("fileUrl encodes each segment", () => {
  assert.equal(fileUrl(BASE, "fonts/EB Garamond/a#b?.ttf"), BASE + "files/fonts/EB%20Garamond/a%23b%3F.ttf");
});
