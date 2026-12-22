// The installer page: wires installer/core.js to the steps in index.html.
import {
  InstallError,
  MODELS,
  inspectDrive,
  install,
  installedVersion,
  parseManifest,
  planInstall,
  totalBytes,
} from "./core.js";

const $ = (id) => document.getElementById(id);
const supported = typeof window.showDirectoryPicker === "function" && window.isSecureContext;
const reduceMotion = window.matchMedia("(prefers-reduced-motion: reduce)");

const state = { manifest: null, root: null, installed: "", busy: false };

const STATUS_TEXT = {
  works: "Tested: works on this model.",
  mostly: "Tested: mostly works on this model. Some features are not confirmed yet.",
  problem: "Tested: CrossPoint froze at start on this model. The latest version may fix it; please report how it goes.",
  untested: "Not tested on this model yet. It may well work; if it doesn’t, the Kindle goes back to normal when you restart it.",
};

function mb(bytes) {
  return `${(bytes / 1e6).toFixed(bytes < 1e7 ? 1 : 0)} MB`;
}

function unlock(id, on) {
  const step = $(id);
  if (on) step.removeAttribute("data-locked");
  else step.setAttribute("data-locked", "");
  for (const el of step.querySelectorAll("button, input")) el.disabled = !on;
}

function setDriveStatus(text, kind = "") {
  const s = $("drive-status");
  s.textContent = text;
  s.dataset.kind = kind;
}

function refreshInstallButton() {
  const v = state.manifest ? state.manifest.version : "";
  const b = $("install");
  if (!state.installed) b.textContent = `Install CrossPoint ${v}`.trim();
  else if (state.installed === v) b.textContent = `Reinstall CrossPoint ${v}`;
  else b.textContent = `Update to CrossPoint ${v}`;
  if (state.manifest) {
    const fonts = state.manifest.files.filter((f) => f.part === "fonts");
    $("fonts-size").textContent = `(${mb(totalBytes(fonts))})`;
  }
}

function refreshLocks() {
  const ready = $("ready").checked;
  unlock("step-connect", ready && !!state.manifest && !state.busy);
  if (!supported) $("pick").disabled = true; // the step stays readable: it says why
  unlock("step-install", ready && !!state.root && !!state.manifest && !state.busy);
}

async function loadManifest() {
  try {
    const res = await fetch("manifest.json", { cache: "no-cache", redirect: "error" });
    if (!res.ok) throw new Error(String(res.status));
    state.manifest = parseManifest(await res.text());
    $("version").textContent = `Latest version: ${state.manifest.version}`;
    if (state.manifest.zip) {
      $("zip-link").href = state.manifest.zip.name;
      $("zip-link").textContent = `release zip (${mb(state.manifest.zip.size)})`;
    }
  } catch (e) {
    $("version").textContent =
      e instanceof Error && /installer site/.test(e.message)
        ? e.message
        : "Could not load the latest version. Check the connection and reload the page.";
    $("version").dataset.kind = "error";
  }
  refreshInstallButton();
  refreshLocks();
}

async function pickDrive() {
  if (!supported || !state.manifest || state.busy) return;
  let root;
  try {
    root = await window.showDirectoryPicker({ id: "kindle", mode: "readwrite", startIn: "desktop" });
  } catch (e) {
    if (e && e.name === "AbortError") return; // closed the picker
    setDriveStatus("That folder can’t be used. Choose the Kindle drive itself.", "error");
    return;
  }
  const kind = await inspectDrive(root);
  if (kind === "inside") {
    setDriveStatus(`“${root.name}” is a folder on the Kindle. Choose the whole drive instead (one level up).`, "error");
    return;
  }
  if (kind !== "kindle") {
    setDriveStatus(`“${root.name}” doesn’t look like a Kindle drive (no documents and system folders). Choose the drive the Kindle shows up as.`, "error");
    return;
  }
  // Writing needs permission too; the picker asked for it, but check.
  if ((await root.queryPermission({ mode: "readwrite" })) !== "granted" &&
      (await root.requestPermission({ mode: "readwrite" })) !== "granted") {
    setDriveStatus("The browser wasn’t allowed to change files on the Kindle. Choose the drive again and allow it.", "error");
    return;
  }
  state.root = root;
  state.installed = await installedVersion(root);
  const v = state.manifest.version;
  let msg = `Found the Kindle drive “${root.name}”.`;
  if (state.installed === "unknown") msg += " An older CrossPoint is on it; this replaces it.";
  else if (state.installed === v) msg += ` CrossPoint ${v} is already on it.`;
  else if (state.installed) msg += ` CrossPoint ${state.installed} is on it; this updates it to ${v}.`;
  setDriveStatus(msg, "ok");
  refreshInstallButton();
  refreshLocks();
  $("install").focus();
}

function showOnScreen() {
  const flash = $("screen-flash");
  const reveal = () => $("screen").classList.add("installed");
  if (reduceMotion.matches) return reveal();
  flash.classList.remove("go");
  void flash.offsetWidth; // restart the animation
  flash.classList.add("go");
  setTimeout(reveal, 260); // under the black frame of the refresh
}

async function runInstall() {
  if (!state.root || !state.manifest || state.busy) return;
  const plan = planInstall(state.manifest, { fonts: $("fonts").checked });
  state.busy = true;
  refreshLocks();
  $("install-error").hidden = true;
  $("progress").hidden = false;
  const fill = $("bar-fill");
  const status = $("install-status");
  try {
    await install(state.root, plan, {
      base: document.baseURI,
      onProgress: (p) => {
        fill.style.width = `${p.totalBytes ? (100 * p.doneBytes) / p.totalBytes : 0}%`;
        status.textContent = p.done < p.total
          ? `Copying ${p.done + 1} of ${p.total}: ${p.path.split("/").pop()}`
          : `Copied ${p.total} files (${mb(p.totalBytes)}).`;
      },
    });
    state.installed = state.manifest.version;
    status.textContent = `CrossPoint ${state.installed} is on the Kindle.`;
    unlock("step-done", true);
    showOnScreen();
    $("step-done").scrollIntoView({ behavior: reduceMotion.matches ? "auto" : "smooth", block: "nearest" });
  } catch (e) {
    const err = $("install-error");
    err.textContent = e instanceof InstallError
      ? `${e.message} (${e.path})`
      : "Something went wrong while copying. Try again.";
    err.hidden = false;
    $("progress").hidden = true;
  } finally {
    state.busy = false;
    refreshInstallButton();
    refreshLocks();
  }
}

function init() {
  const select = $("model");
  for (const m of MODELS) select.add(new Option(m.name, m.id));
  select.addEventListener("change", () => {
    const m = MODELS.find((x) => x.id === select.value);
    $("model-note").textContent = m ? STATUS_TEXT[m.status] : "";
    $("model-note").dataset.kind = m ? m.status : "";
  });
  $("ready").addEventListener("change", refreshLocks);
  $("pick").addEventListener("click", pickDrive);
  $("install").addEventListener("click", runInstall);
  $("unsupported").hidden = supported;
  for (const id of ["step-connect", "step-install", "step-done"]) unlock(id, false);
  loadManifest();
}

init();
