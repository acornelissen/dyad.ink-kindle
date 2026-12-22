// CrossPoint for Kindle web installer: the parts that touch data, kept free
// of the page so Node can test them (tests/installer/core.test.mjs).
//
// What it trusts: nothing it reads. The manifest and every file are fetched
// from the installer's own site and checked (path rules, sizes, SHA-256)
// before a byte is written; the Kindle drive is only ever added to: files
// are created or overwritten under documents/, extensions/crosspoint/ and
// fonts/, never deleted, and nothing is written outside the folder the user
// picked.

export const LIMITS = {
  maxFiles: 400,
  maxFileBytes: 32 * 1024 * 1024,
  maxTotalBytes: 128 * 1024 * 1024,
  maxManifestBytes: 256 * 1024,
  maxVersionFileBytes: 64,
};

const VERSION_RE = /^\d{1,3}\.\d{1,3}\.\d{1,3}(?:-[0-9A-Za-z.]{1,20})?$/;
const SHA256_RE = /^[0-9a-f]{64}$/;
// One path segment: starts with a letter or digit, then a tame set of
// characters (font files use "[opsz,wght]"); no trailing dot or space,
// which FAT drops or rejects.
const SEGMENT_RE = /^[A-Za-z0-9][A-Za-z0-9 ._+()[\],-]{0,99}$/;
export const SCRIPTLET = "documents/CrossPoint Reader.sh";
const APP_PREFIX = "extensions/crosspoint/";
const FONTS_PREFIX = "fonts/";

export function isValidVersion(v) {
  return typeof v === "string" && VERSION_RE.test(v);
}

// Where a manifest path may go: the Library scriptlet, the app folder or the
// fonts folder. Returns "app", "fonts" or null.
export function partOf(path) {
  if (typeof path !== "string" || path.length > 300) return null;
  const segs = path.split("/");
  if (segs.length < 2 || segs.length > 8) return null;
  for (const s of segs) {
    if (!SEGMENT_RE.test(s) || s.endsWith(".") || s.endsWith(" ")) return null;
  }
  if (path === SCRIPTLET) return "app";
  if (path.startsWith(APP_PREFIX) && segs.length >= 3) return "app";
  if (path.startsWith(FONTS_PREFIX) && segs.length === 3) return "fonts";
  return null;
}

// Parses and checks manifest.json text. Throws an Error whose message is
// fit to show.
export function parseManifest(text) {
  if (typeof text !== "string" || text.length > LIMITS.maxManifestBytes)
    throw new Error("The file list from the installer site is too large.");
  let m;
  try {
    m = JSON.parse(text);
  } catch {
    throw new Error("The file list from the installer site is not valid.");
  }
  const bad = (why) => new Error(`The file list from the installer site is not valid (${why}).`);
  if (!m || typeof m !== "object" || Array.isArray(m)) throw bad("not an object");
  if (!isValidVersion(m.version)) throw bad("version");
  if (!Array.isArray(m.files) || m.files.length === 0 || m.files.length > LIMITS.maxFiles)
    throw bad("file count");
  const seen = new Set();
  let total = 0;
  const files = m.files.map((f) => {
    if (!f || typeof f !== "object") throw bad("entry");
    const part = partOf(f.path);
    if (!part) throw bad(`path ${String(f.path).slice(0, 80)}`);
    const key = f.path.toLowerCase(); // FAT is case-insensitive
    if (seen.has(key)) throw bad("duplicate path");
    seen.add(key);
    if (!Number.isSafeInteger(f.size) || f.size < 0 || f.size > LIMITS.maxFileBytes)
      throw bad("size");
    if (typeof f.sha256 !== "string" || !SHA256_RE.test(f.sha256)) throw bad("checksum");
    total += f.size;
    return { path: f.path, size: f.size, sha256: f.sha256, part };
  });
  if (total > LIMITS.maxTotalBytes) throw bad("total size");
  if (!files.some((f) => f.path === SCRIPTLET)) throw bad("no Library entry");
  if (!files.some((f) => f.path === APP_PREFIX + "bin/crosspoint")) throw bad("no app");
  let zip = null;
  if (m.zip != null) {
    const z = m.zip;
    if (!z || typeof z.name !== "string" || !/^crosspoint-kindle-v[0-9A-Za-z.-]{1,40}\.zip$/.test(z.name))
      throw bad("zip name");
    if (!Number.isSafeInteger(z.size) || z.size <= 0) throw bad("zip size");
    zip = { name: z.name, size: z.size };
  }
  return { version: m.version, files, zip };
}

// The files to write, in order: fonts (if wanted), the app, and the Library
// entry last, so a half-finished install never shows an entry that cannot
// start.
export function planInstall(manifest, { fonts }) {
  const chosen = manifest.files.filter((f) => fonts || f.part !== "fonts");
  const rank = (f) => (f.path === SCRIPTLET ? 2 : f.part === "fonts" ? 0 : 1);
  return chosen
    .slice()
    .sort((a, b) => rank(a) - rank(b) || (a.path < b.path ? -1 : a.path > b.path ? 1 : 0));
}

export function totalBytes(files) {
  return files.reduce((n, f) => n + f.size, 0);
}

async function childDir(dir, name) {
  try {
    return await dir.getDirectoryHandle(name);
  } catch {
    return null;
  }
}

async function childFile(dir, name) {
  try {
    return await dir.getFileHandle(name);
  } catch {
    return null;
  }
}

// What the picked folder is: "kindle" (top of a Kindle drive), "inside"
// (a folder inside one, e.g. documents), or "other".
export async function inspectDrive(root) {
  const docs = await childDir(root, "documents");
  const system = await childDir(root, "system");
  if (docs && system) return "kindle";
  const name = String(root.name || "").toLowerCase();
  if (["documents", "extensions", "fonts", "system", "crosspoint"].includes(name)) return "inside";
  return "other";
}

// The CrossPoint version already on the drive, "" if none, or "unknown".
export async function installedVersion(root) {
  const ext = await childDir(root, "extensions");
  const app = ext && (await childDir(ext, "crosspoint"));
  if (!app) return "";
  const bin = await childDir(app, "bin");
  const vf = await childFile(app, "VERSION");
  if (!vf) return bin ? "unknown" : "";
  try {
    const file = await vf.getFile();
    if (file.size > LIMITS.maxVersionFileBytes) return "unknown";
    const v = (await file.text()).trim();
    return isValidVersion(v) ? v : "unknown";
  } catch {
    return "unknown";
  }
}

function hex(buf) {
  return Array.from(new Uint8Array(buf), (b) => b.toString(16).padStart(2, "0")).join("");
}

export async function sha256(data) {
  return hex(await crypto.subtle.digest("SHA-256", data));
}

export function fileUrl(base, path) {
  return new URL("files/" + path.split("/").map(encodeURIComponent).join("/"), base).href;
}

export class InstallError extends Error {
  constructor(message, path) {
    super(message);
    this.path = path;
  }
}

// Downloads, checks and writes each planned file under root. onProgress gets
// {done, total, doneBytes, totalBytes, path}. Throws InstallError at the
// first problem; files written before it stay (running again rewrites them).
export async function install(root, plan, { base, fetchFn = fetch, onProgress = () => {} }) {
  const total = plan.length;
  const all = totalBytes(plan);
  let doneBytes = 0;
  for (let i = 0; i < plan.length; i++) {
    const f = plan[i];
    onProgress({ done: i, total, doneBytes, totalBytes: all, path: f.path });
    let data;
    try {
      const res = await fetchFn(fileUrl(base, f.path), { cache: "no-cache", redirect: "error" });
      if (!res.ok) throw new Error(String(res.status));
      data = await res.arrayBuffer();
    } catch {
      throw new InstallError("Could not download a file. Check the connection and try again.", f.path);
    }
    if (data.byteLength !== f.size || (await sha256(data)) !== f.sha256)
      throw new InstallError("A downloaded file did not match its checksum. Try again later.", f.path);

    const segs = f.path.split("/");
    let dir = root;
    let handle;
    try {
      for (const s of segs.slice(0, -1)) dir = await dir.getDirectoryHandle(s, { create: true });
      handle = await dir.getFileHandle(segs[segs.length - 1], { create: true });
      const w = await handle.createWritable();
      await w.write(data);
      await w.close();
    } catch (e) {
      const full = e && e.name === "QuotaExceededError";
      throw new InstallError(
        full
          ? "The Kindle is full. Delete some books from it and try again."
          : "Could not write to the Kindle. Check it is still connected and try again.",
        f.path,
      );
    }
    // Read it back: a flaky USB link or full drive shows here, not on the Kindle.
    try {
      const back = await (await handle.getFile()).arrayBuffer();
      if (back.byteLength !== f.size || (await sha256(back)) !== f.sha256) throw new Error("mismatch");
    } catch {
      throw new InstallError("A file on the Kindle did not read back correctly. Try again.", f.path);
    }
    doneBytes += f.size;
  }
  onProgress({ done: total, total, doneBytes, totalBytes: all, path: "" });
}

// Kindles and how CrossPoint does on them (README "Test status").
export const MODELS = [
  { id: "pw3", name: "Paperwhite 3 (7th gen, 2015)", status: "works" },
  { id: "scribe1", name: "Scribe (1st gen, 2022)", status: "works" },
  { id: "k8", name: "Kindle (8th gen, 2016)", status: "works" },
  { id: "pw2", name: "Paperwhite 2 (6th gen, 2013)", status: "mostly" },
  { id: "k7", name: "Kindle (7th gen, 2014)", status: "mostly" },
  { id: "pw4", name: "Paperwhite 4 (10th gen, 2018)", status: "problem" },
  { id: "other", name: "Another Kindle", status: "untested" },
];
