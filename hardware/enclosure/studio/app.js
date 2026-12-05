// Enclosure studio page. params.py (through /api) is the only source of numbers; this page keeps no copy.
// World units are mm: the GLB (metres) is scaled x1000, so raycast points and camera poses go to the API as they are.
import * as THREE from "three";
import { OrbitControls } from "three/addons/controls/OrbitControls.js";
import { GLTFLoader } from "three/addons/loaders/GLTFLoader.js";
import { RoomEnvironment } from "three/addons/environments/RoomEnvironment.js";
import { toCreasedNormals } from "three/addons/utils/BufferGeometryUtils.js";

const $ = (id) => document.getElementById(id);
const url = new URLSearchParams(location.search);
const PRESETS = { front: [0, 0, 1], back: [0, 0, -1], left: [-1, 0, 0], right: [1, 0, 0], top: [0, 1, 0.001], iso: [0.62, 0.45, 0.8] };
const INTERNAL = /^(board|adapter|battery|screen|speaker|fpc_antenna|part_|adp_)/;
const r2 = (v) => Math.round(v * 100) / 100;

// ---------------------------------------------------------------- page state (one place)
const S = {
  data: null,          // last /api/state
  shown: null,         // version number on screen
  follow: !url.has("v"), // false = user picked a version (read-only view)
  want: url.has("v") ? +url.get("v") : null,
  loadSeq: 0,          // generation of GLB loads: a late result of an older request is dropped
  firstView: true,
  pageError: null,     // error from the page itself (model load, missing version), cleared by the next load
};
if (url.get("panels") === "0") document.body.classList.add("nopanels");
$("inside").checked = url.get("inside") === "1";

// ---------------------------------------------------------------- three.js scene
const canvas = $("c"), view = $("view");
const renderer = new THREE.WebGLRenderer({ canvas, antialias: true, alpha: true });
renderer.setPixelRatio(devicePixelRatio);
renderer.toneMapping = THREE.ACESFilmicToneMapping;
renderer.toneMappingExposure = 1.0;
renderer.shadowMap.enabled = true;
renderer.shadowMap.type = THREE.PCFSoftShadowMap;
renderer.localClippingEnabled = true;

const scene = new THREE.Scene();
const pmrem = new THREE.PMREMGenerator(renderer);
scene.environment = pmrem.fromScene(new RoomEnvironment(), 0.04).texture;
const camera = new THREE.PerspectiveCamera(30, 1, 1, 5000);
const controls = new OrbitControls(camera, canvas);
controls.enableDamping = true;

const sun = new THREE.DirectionalLight(0xffffff, 1.2);
sun.castShadow = true;
sun.shadow.mapSize.set(2048, 2048);
sun.shadow.radius = 6;
Object.assign(sun.shadow.camera, { left: -150, right: 150, top: 150, bottom: -150, near: 1, far: 800 });
scene.add(sun, sun.target);
const ground = new THREE.Mesh(new THREE.PlaneGeometry(1200, 1200), new THREE.ShadowMaterial({ opacity: 0.35 }));
ground.rotation.x = -Math.PI / 2;
ground.receiveShadow = true;
scene.add(ground);

const clip = new THREE.Plane(new THREE.Vector3(-1, 0, 0), 0);   // keeps x < cut
let model = null, box = new THREE.Box3(), materials = [];

function resize() {
  const w = view.clientWidth, h = view.clientHeight;
  renderer.setSize(w, h, false);
  camera.aspect = w / h;
  camera.updateProjectionMatrix();
}
new ResizeObserver(resize).observe(view);

// ---------------------------------------------------------------- materials by part name
const physical = (o) => new THREE.MeshPhysicalMaterial({ metalness: 0, ...o });
function materialFor(name, orig) {
  if (name === "front_shell" || name === "back_cover") return physical({ color: 0xece6d8, roughness: 0.75 });
  if (name === "light_block") return physical({ color: 0x3d4048, roughness: 0.5, transmission: 0.35, thickness: 2, ior: 1.5 });
  if (name === "nameplate") return physical({ color: 0xb4472a, roughness: 0.55, clearcoat: 0.3 });
  if (name === "lens") return physical({ color: 0x0b0d12, roughness: 0.06, clearcoat: 1, transparent: true, opacity: 0.82 });
  if (name === "mount") return physical({ color: 0x2b2b2e, roughness: 0.6 });
  if (name.startsWith("plunger_")) return physical({ color: 0xd9d1bf, roughness: 0.6 });
  if (name.startsWith("window_") || name === "als_window")
    return physical({ color: 0xffffff, roughness: 0.45, transmission: 0.9, thickness: 1, ior: 1.5 });
  const m = orig.clone();   // internal parts keep the GLB colour
  m.roughness = 0.6;
  return m;
}

function applyInside() {
  if (!model) return;
  const on = $("inside").checked;
  model.traverse((o) => { if (o.isMesh && INTERNAL.test(o.name)) o.visible = on; });
}

function applyClip() {
  const on = $("section").checked;
  $("cut").disabled = !on;
  clip.constant = +$("cut").value;
  $("cutval").textContent = on ? `x = ${(+$("cut").value).toFixed(1)} mm` : "";
  for (const m of materials) { m.clippingPlanes = on ? [clip] : []; m.clipShadows = true; m.needsUpdate = true; }
}

// ---------------------------------------------------------------- loading a version (camera untouched)
const loader = new GLTFLoader();
async function showVersion(n) {
  const seq = ++S.loadSeq;
  let gltf;
  try { gltf = await loader.loadAsync(`/v/${n}/assembly.glb`); }
  catch (e) { if (seq === S.loadSeq) setChipError(`v${n} 模型读取失败：${e.message}`); return; }
  if (seq !== S.loadSeq) return;            // a newer request superseded this one
  const g = gltf.scene;
  g.scale.setScalar(1000);
  const mats = [];
  g.traverse((o) => {
    if (!o.isMesh) return;
    o.geometry = toCreasedNormals(o.geometry, Math.PI / 6);
    o.material = materialFor(o.name, o.material);
    o.castShadow = o.receiveShadow = true;
    mats.push(o.material);
  });
  if (model) {
    scene.remove(model);
    model.traverse((o) => { if (o.isMesh) { o.geometry.dispose(); o.material.dispose(); } });
  }
  model = g; materials = mats; S.shown = n; S.pageError = null;
  scene.add(model);
  model.updateMatrixWorld(true);
  box = new THREE.Box3().setFromObject(model);
  ground.position.y = box.min.y - 0.3;
  sun.position.set(box.max.x + 80, box.max.y + 160, box.max.z + 120);
  const cut = $("cut");
  cut.min = Math.floor(box.min.x); cut.max = Math.ceil(box.max.x);
  if (!$("section").checked || S.firstView) cut.value = r2((box.min.x + box.max.x) / 2);
  applyInside(); applyClip();
  if (S.firstView) {
    S.firstView = false;
    if (!goView(url.get("view") || "iso", false)) goView("iso", false);
  }
  render();
  document.body.dataset.shown = n;
  requestAnimationFrame(() => { document.body.dataset.ready = "1"; });
}

// ---------------------------------------------------------------- camera
let fly = null;
function flyTo(pos, target, animate = true) {
  const p = new THREE.Vector3(...pos), t = new THREE.Vector3(...target);
  if (!animate) { camera.position.copy(p); controls.target.copy(t); controls.update(); fly = null; return; }
  fly = { p0: camera.position.clone(), t0: controls.target.clone(), p, t, start: performance.now() };
}
function goView(name, animate = true) {
  const saved = S.data?.views.find((v) => v.name === name);
  if (PRESETS[name]) {
    const c = box.getCenter(new THREE.Vector3()), r = box.getBoundingSphere(new THREE.Sphere()).radius;
    const d = (r / Math.sin(THREE.MathUtils.degToRad(camera.fov / 2))) * 1.05;
    const dir = new THREE.Vector3(...PRESETS[name]).normalize();
    flyTo(c.clone().addScaledVector(dir, d).toArray(), c.toArray(), animate);
  } else if (saved) flyTo(saved.position, saved.target, animate);
  else return false;
  document.querySelectorAll("[data-view]").forEach((b) => b.classList.toggle("on", b.dataset.view === name));
  return true;
}
const cameraPose = () => ({ position: camera.position.toArray().map(r2), target: controls.target.toArray().map(r2) });

$("cambar").addEventListener("click", (e) => { const v = e.target.dataset?.view; if (v) goView(v); });
controls.addEventListener("start", () => document.querySelectorAll("[data-view].on").forEach((b) => b.classList.remove("on")));
$("save-view").onclick = async () => {
  const name = $("view-name").value.trim();
  if (!name) return $("view-name").focus();
  if (PRESETS[name]) return alert(`「${name}」是预设视角名，换一个名字`);
  await post("/api/views", { name, ...cameraPose() });
  $("view-name").value = "";
  poll();
};

// ---------------------------------------------------------------- render loop and pin markers
const markers = new Map();
function render() {
  if (fly) {
    const k = Math.min(1, (performance.now() - fly.start) / 450), e = 1 - (1 - k) ** 3;
    camera.position.lerpVectors(fly.p0, fly.p, e);
    controls.target.lerpVectors(fly.t0, fly.t, e);
    if (k === 1) fly = null;
  }
  controls.update();
  renderer.render(scene, camera);
  const w = view.clientWidth, h = view.clientHeight, v = new THREE.Vector3();
  for (const [el, p] of markers) {
    v.set(...p.point).project(camera);
    el.style.display = v.z < 1 ? "" : "none";
    el.style.left = `${(v.x + 1) / 2 * w}px`;
    el.style.top = `${(1 - v.y) / 2 * h}px`;
  }
}
renderer.setAnimationLoop(render);

// ---------------------------------------------------------------- API
async function post(path, body) {
  const r = await fetch(path, { method: "POST", headers: { "Content-Type": "application/json" }, body: JSON.stringify(body) });
  const j = await r.json().catch(() => ({}));
  if (!r.ok) throw new Error(j.error || `HTTP ${r.status}`);
  return j;
}

let polling = false;
async function poll() {
  if (polling) return;
  polling = true;
  try {
    const r = await fetch("/api/state", { cache: "no-store" });
    S.data = await r.json();
    update();
  } catch (e) {
    setChipError(`连不上工作台服务：${e.message}`);
  } finally { polling = false; }
}
setInterval(poll, 1000);

// ---------------------------------------------------------------- status chip
// Page-side errors (a model that failed to load, a missing version) stay until the next model loads: the 1 s poll
// redraws the chip from the build state and this, so it does not wipe them.
function setChipError(text) { S.pageError = text; if (S.data) renderChip(); }
function showErr(text, title = text) { $("err").hidden = false; $("err").textContent = text; $("err").title = title; }
function renderChip() {
  const d = S.data, chip = $("chip"), last = d.versions.at(-1);
  const label = { building: "构建中", fitting: "装配检查中", idle: "空闲" }[d.phase] || d.phase;
  const failed = d.phase === "idle" && last && !last.ok;
  chip.textContent = failed ? `v${last.n} 构建失败` : label;
  chip.className = `chip ${failed ? "failed" : d.phase}`;
  if (d.params_error) showErr(d.params_error);
  else if (failed) {
    const lines = (last.error || "").trim().split("\n");
    const shown = d.versions.some((v) => v.ok) ? "显示的是最后一个成功的版本" : "还没有成功的版本";
    showErr(`${lines.at(-1)}（${shown}）`, last.error);
  } else if (S.pageError) showErr(S.pageError);
  else $("err").hidden = true;
  $("title").textContent = `外壳工作台 · ${d.name}`;
}

// ---------------------------------------------------------------- update from state
function update() {
  const d = S.data;
  const oks = d.versions.filter((v) => v.ok);
  const latestOk = oks.at(-1)?.n;
  if (S.follow) {
    if (latestOk && latestOk !== S.shown && latestOk > (S.want ?? 0)) { S.want = latestOk; showVersion(latestOk); }
  } else if (S.want !== null && S.shown !== S.want && S.pendingWant !== S.want) {
    S.pendingWant = S.want;
    if (d.versions.some((v) => v.n === S.want && v.ok)) showVersion(S.want);
    else { setChipError(`没有可看的 v${S.want}`); S.follow = true; S.want = null; }
  }
  const old = !S.follow && S.want !== latestOk;
  $("oldbar").hidden = !old;
  $("oldtext").textContent = `正在看旧版 v${S.want}`;
  $("params-note").hidden = !old;
  document.body.classList.toggle("old", old);
  renderChip();
  renderParams(old);
  renderVersions(latestOk);
  renderPins();
  renderViews();
}

function viewVersion(n, latestOk) {
  S.follow = n === latestOk;
  S.want = n;
  if (n !== S.shown) showVersion(n);
  S.pendingWant = n;
  update();
}
$("back-latest").onclick = () => { const v = S.data.versions.filter((x) => x.ok).at(-1); if (v) viewVersion(v.n, v.n); };

// ---------------------------------------------------------------- params panel
const rows = new Map();   // name -> {li, input, ...}
function renderParams(readOnly) {
  const d = S.data, last = d.versions.at(-1), changed = last?.changed || {};
  const names = d.params.map((p) => p.name).join();
  if (names !== renderParams.names) {
    renderParams.names = names;
    rows.clear();
    $("params").replaceChildren(...d.params.map((p) => paramRow(p)));
    applyFilter();
  }
  for (const p of d.params) {
    const row = rows.get(p.name);
    row.server = p.value;
    if (document.activeElement !== row.input && !row.dirty) row.input.value = p.value;
    if (row.pending !== undefined && row.pending === p.value) { row.pending = undefined; row.li.classList.remove("pending"); }
    row.input.disabled = readOnly;
    const c = changed[p.name];
    row.li.classList.toggle("changed", !!c);
    row.delta.hidden = !c;
    if (c) row.delta.textContent = `v${last.n}：${c[0] ?? "—"} → ${c[1]}`;
  }
}
function paramRow(p) {
  const li = document.createElement("li");
  li.dataset.search = `${p.name} ${p.comment}`.toLowerCase();
  li.innerHTML = `<span class="name"></span><input type="text" inputmode="decimal" spellcheck="false">
    <span class="delta" hidden></span><span class="perr" hidden></span><span class="hint"></span>`;
  const row = { li, input: li.querySelector("input"), delta: li.querySelector(".delta"), err: li.querySelector(".perr"), server: p.value };
  li.querySelector(".name").textContent = p.name;
  li.querySelector(".hint").textContent = p.comment;
  row.input.value = p.value;
  row.input.addEventListener("input", () => { row.dirty = true; });
  row.input.addEventListener("keydown", (e) => {
    if (e.key === "Enter") apply(p.name, row);
    if (e.key === "Escape") { row.dirty = false; row.input.value = row.server; row.err.hidden = true; row.input.blur(); }
  });
  row.input.addEventListener("blur", () => apply(p.name, row));
  rows.set(p.name, row);
  return li;
}
async function apply(name, row) {
  if (!row.dirty) return;
  const raw = row.input.value.trim();
  row.dirty = false;
  if (raw === String(row.server)) { row.err.hidden = true; return; }
  const value = raw === "" || isNaN(+raw) ? raw : +raw;     // non-numbers go through so the server says why
  try {
    await post("/api/params", { name, value });
    row.err.hidden = true;
    row.pending = typeof value === "number" ? value : undefined;
    row.li.classList.add("pending");
    poll();
  } catch (e) {
    row.err.hidden = false;
    row.err.textContent = e.message;
    row.input.value = row.server;
  }
}
function applyFilter() {
  const q = $("filter").value.trim().toLowerCase();
  for (const { li } of rows.values()) li.hidden = q && !li.dataset.search.includes(q);
}
$("filter").addEventListener("input", applyFilter);

// ---------------------------------------------------------------- versions timeline
function fitBadge(v) {
  if (!v.ok) return `<span class="badge bad">构建失败</span>`;
  if (v.fit === null) return `<span class="badge run">检查中</span>`;
  if (v.fit === "stale") return `<span class="badge stale" title="检查跑完时源文件已经变了">已过期</span>`;
  return v.fit.passed ? `<span class="badge ok">通过</span>` : `<span class="badge bad">失败</span>`;
}
const esc = (s) => String(s).replace(/[&<>"]/g, (c) => ({ "&": "&amp;", "<": "&lt;", ">": "&gt;", '"': "&quot;" })[c]);
function renderVersions(latestOk) {
  const vs = S.data.versions;
  const sig = JSON.stringify([vs, S.want, S.follow, S.shown]);
  if (sig === renderVersions.sig) return;
  renderVersions.sig = sig;
  const last = vs.at(-1)?.n;
  $("versions").innerHTML = vs.slice().reverse().map((v) => {
    const ch = Object.entries(v.changed || {}).map(([k, [a, b]]) => `<b>${esc(k)}</b> ${a ?? "—"} → ${b}`).join("<br>");
    const failed = v.ok && v.fit && v.fit !== "stale" && !v.fit.passed
      ? `<div class="failed-tests">${(v.fit.failed.length ? v.fit.failed : ["（未列出测试名）"]).map(esc).join("<br>")}</div>` : "";
    return `<li data-n="${v.n}" class="${v.n === S.shown ? "shown" : ""} ${v.ok ? "" : "bad"}">
      <div class="vrow"><span class="vn">v${v.n}</span><span class="dim num">${esc(v.time.slice(11))}</span>
        <span class="dim num">${v.seconds ?? "—"} s</span><span class="grow"></span>${fitBadge(v)}</div>
      ${ch ? `<div class="changes">${ch}</div>` : ""}
      ${v.size ? `<div class="size">${v.size.join(" × ")} mm</div>` : ""}
      ${failed}
      ${v.ok ? "" : `<pre>${esc((v.error || "").trim())}</pre>`}
      ${v.n !== last ? `<button data-rollback="${v.n}">回滚到此版</button>` : ""}
    </li>`;
  }).join("");
}
$("versions").addEventListener("click", async (e) => {
  const rb = e.target.dataset?.rollback;
  if (rb) {
    if (!confirm(`把 params.py 回滚到 v${rb} 的内容？会生成一个新版本。`)) return;
    try { await post("/api/rollback", { n: +rb }); } catch (err) { alert(`回滚失败：${err.message}`); }
    S.follow = true; S.want = null;
    return poll();
  }
  const li = e.target.closest("li");
  const v = li && S.data.versions.find((x) => x.n === +li.dataset.n);
  if (v?.ok) viewVersion(v.n, S.data.versions.filter((x) => x.ok).at(-1).n);
});

// ---------------------------------------------------------------- pins
function renderPins() {
  const pins = S.data.pins;
  const sig = JSON.stringify([pins, S.shown]);
  if (sig === renderPins.sig) return;
  renderPins.sig = sig;
  $("pincount").textContent = `${pins.filter((p) => p.status === "open").length} 条未解决`;
  $("pins").innerHTML = pins.slice().reverse().map((p) => `<li data-id="${esc(p.id)}" class="${p.status}">
      <span class="pid">${esc(p.id.replace(/^P/, ""))}</span><span>${esc(p.text)}</span>
      ${p.status === "open" ? `<button data-resolve="${esc(p.id)}">解决</button>` : `<span class="dim">已解决</span>`}
      <span class="meta">v${esc(String(p.version))} · ${esc(p.part)}</span></li>`).join("");
  markers.forEach((_, el) => el.remove());
  markers.clear();
  // Pins are absolute points, so open ones stay on every version: a note outlives the edit that answers it.
  for (const p of pins.filter((x) => x.status === "open" || x.version === S.shown)) {
    const el = document.createElement("div");
    el.className = `marker ${p.status}`;
    el.textContent = p.id.replace(/^P/, "");
    el.title = `${p.part}：${p.text}`;
    el.onclick = () => flyTo(p.camera.position, p.camera.target);
    $("markers").append(el);
    markers.set(el, p);
  }
}
$("pins").addEventListener("click", async (e) => {
  const id = e.target.dataset?.resolve;
  if (id) { await post(`/api/pins/${id}/resolve`, {}).catch((err) => alert(err.message)); return poll(); }
  const li = e.target.closest("li");
  const p = li && S.data.pins.find((x) => x.id === li.dataset.id);
  if (p) flyTo(p.camera.position, p.camera.target);
});

// Pin mode: a click (not a drag) on a visible, unclipped part opens the note box.
const ray = new THREE.Raycaster();
let down = null, draft = null;
$("pinmode").addEventListener("change", () => { view.classList.toggle("pinning", $("pinmode").checked); if (!$("pinmode").checked) closePin(); });
canvas.addEventListener("pointerdown", (e) => { down = [e.clientX, e.clientY]; });
canvas.addEventListener("pointerup", (e) => {
  if (!$("pinmode").checked || !model || !down || Math.hypot(e.clientX - down[0], e.clientY - down[1]) > 4) return;
  const rect = canvas.getBoundingClientRect();
  ray.setFromCamera(new THREE.Vector2((e.clientX - rect.left) / rect.width * 2 - 1, -(e.clientY - rect.top) / rect.height * 2 + 1), camera);
  const cut = $("section").checked ? clip.constant : Infinity;
  const hit = ray.intersectObject(model, true).find((h) => h.object.visible && h.point.x <= cut);
  if (!hit) return;
  const n = hit.face.normal.clone().transformDirection(hit.object.matrixWorld);
  draft = { version: S.shown, part: hit.object.name, point: hit.point.toArray().map(r2), normal: n.toArray().map((x) => Math.round(x * 1000) / 1000), camera: cameraPose() };
  const f = $("pinform");
  f.hidden = false;
  f.style.left = `${Math.min(e.clientX - rect.left + 12, rect.width - 250)}px`;
  f.style.top = `${Math.min(e.clientY - rect.top + 12, rect.height - 130)}px`;
  $("pinwhere").textContent = `${draft.part} · (${draft.point.join(", ")}) mm`;
  $("pinerr").textContent = "";
  $("pintext").value = "";
  $("pintext").focus();
});
function closePin() { $("pinform").hidden = true; draft = null; }
$("pincancel").onclick = closePin;
$("pintext").addEventListener("keydown", (e) => {
  if (e.key === "Enter" && !e.shiftKey) { e.preventDefault(); $("pinform").requestSubmit(); }
  if (e.key === "Escape") closePin();
});
$("pinform").addEventListener("submit", async (e) => {
  e.preventDefault();
  const text = $("pintext").value.trim();
  if (!text) return $("pintext").focus();
  try { await post("/api/pins", { ...draft, text }); closePin(); poll(); }
  catch (err) { $("pinerr").textContent = err.message; }
});

// ---------------------------------------------------------------- saved views
function renderViews() {
  const names = S.data.views.map((v) => v.name);
  if (names.join("\n") === renderViews.sig) return;
  renderViews.sig = names.join("\n");
  $("saved-views").replaceChildren(...names.map((n) => {
    const b = document.createElement("button");
    b.textContent = n; b.dataset.view = n;
    return b;
  }));
}

$("inside").addEventListener("change", applyInside);
$("section").addEventListener("change", applyClip);
$("cut").addEventListener("input", applyClip);

poll();
