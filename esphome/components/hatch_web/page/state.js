/* ---------- state ---------- */
const S = { s: null, items: null, tab: "home", set: "", lib: "sound", edit: null, pick: null, menu: null, day: new Date().getDay(), q: "", kind: 0, timer: false, toast: "", offline: false,
  files: null, stock: null, recs: null, up: null, rec: null, reading: false, hold: {}, at: 0, ask: null, controls: null,
  passwordForm: false, passwordBusy: false, passwordSaved: false };
const store = { get(k) { try { return JSON.parse(localStorage.getItem(k)); } catch (e) { return null; } }, set(k, v) { try { localStorage.setItem(k, JSON.stringify(v)); } catch (e) { /* ok */ } } };
let toastT = 0, lastHtml = {};
// A finger is down (or a slider is being dragged): the page is not drawn again until it lifts. Drawing replaces what
// is under the finger, and a tap whose target vanished between down and up never arrives.
let down = false, downAt = 0, dragging = false, waiting = false;
const say = (msg) => { S.toast = msg; clearTimeout(toastT); toastT = setTimeout(() => { S.toast = ""; render(); }, 3500); render(); };
async function get(path) {
  const r = await fetch(path, { cache: "no-store" });
  const j = await r.json();
  if (!r.ok) throw new Error(j.error || "The Hatch said no");
  return j;
}
// The requests that change the touch ring or a schedule name a place in the lists as this page read them. Each says
// which reading that was ("rev": the one given with it, else the lists' as they are shown), and the Hatch refuses
// one made for lists that have changed since (409).
const LIST_OPS = ["ring_save", "ring_delete", "ring_move", "sched_save", "sched_on", "sched_skip", "sched_delete"];
// A press shows what it should do at once: S.s is the Hatch's last state (S.real) with guesses laid over it, each kept
// until the Hatch, having said yes, shows it, or it is refused (then undone), or a few seconds pass.
let guesses = [], againT = 0, polls = 0, polled = 0;
function lay(real) {
  const now = Date.now();
  guesses = guesses.filter((g) => now < g.until && !(g.yes && g.done(real)));
  const s = guesses.length ? JSON.parse(JSON.stringify(real)) : real;
  for (const g of guesses) g.apply(s);
  return s;
}
// One change on the Hatch. Says why when it is refused; reads the state again either way (and 0.4 s later: a sound
// plays a moment after the yes).
async function act(op, body, quiet, g) {
  if (g) { g.until = Date.now() + 9000; if (g.now) g.now(); if (g.apply) guesses.push(g); if (S.real) S.s = lay(S.real); render(); }
  try {
    const lists = LIST_OPS.includes(op), rev = lists && body.rev == null && S.items ? { rev: S.items.rev } : {};
    const r = await fetch("/api/do", { method: "POST", headers: { "Content-Type": "application/json" }, body: JSON.stringify({ op, ...body, ...rev }) });
    const j = await r.json().catch(() => ({}));
    // The lists changed on the Hatch: they are read again (poll() below), what the Hatch says is shown, and an
    // editor that was open on a place in the old lists is closed. Nothing is sent a second time.
    if (lists && r.status === 409 && j.rev != null) { S.items = null; if (S.edit && S.edit.i != null) { S.edit = null; S.pick = null; } }
    if (!r.ok || !j.ok) throw new Error(j.error || "The Hatch said no");
    if (g) { g.yes = true; g.until = Date.now() + 4000; }
    poll(); clearTimeout(againT); againT = setTimeout(poll, 400);
    return true;
  } catch (e) {
    if (g) { guesses = guesses.filter((x) => x !== g); if (g.undo) g.undo(); if (S.real) S.s = lay(S.real); }
    if (!quiet) say(e instanceof TypeError ? "Can't reach the Hatch" : e.message); else render();
    poll();
    return false;
  }
}
// Guesses: a value in the state ("clock.show"); the light a "light" request asks for; a sound starting ("Starting…")
// or none; a change to the lists (undone when refused).
const pathGuess = (path, v) => { const k = path.split("."), at = (s) => k.slice(0, -1).reduce((o, x) => o[x], s);
  return { apply: (s) => { at(s)[k.at(-1)] = v; }, done: (r) => at(r)[k.at(-1)] === v }; };
const lightGuess = (w) => ({
  apply: (s) => { const l = s.light; if (w.on != null) l.on = w.on; if (w.rgbw) l.rgbw = w.rgbw.slice(); if (w.b != null) l.b = w.b;
    if (w.on === false || w.effect || w.rainbow != null) setFx(l, w.on === false || w.effect === "none" ? "" : w.effect || (w.rainbow ? "rainbow" : "")); },
  done: (r) => (w.on == null || r.light.on === w.on) && (w.b == null || r.light.b === w.b) });
const soundGuess = (uri, vol) => ({
  apply: (s) => { s.sound = uri ? { ...s.sound, state: "playing", uri, starting: true, muted: false, pos: 0, dur: 0, ...(vol == null ? {} : { vol }) } : { ...s.sound, state: "idle", uri: "" }; },
  done: (r) => (uri ? r.sound.state === "playing" && r.sound.uri === uri : r.sound.state === "idle") });
const both = (...gs) => ({ apply: (s) => gs.forEach((g) => g.apply(s)), done: (r) => gs.every((g) => g.done(r)) });
const itemGuess = (x, fav) => both(lightGuess(x.on ? { on: true, rgbw: x.rgbw, b: x.b, effect: fx(x) || "none" } : { on: false }),
  soundGuess(x.uri || (x.stock ? stockUri(x.stock) : ""), x.vol), ...(fav == null ? [] : [pathGuess("fav", fav)]));
const listGuess = (change) => { let was; return { now: () => { if (S.items) { was = JSON.stringify(S.items); change(S.items); } }, undo: () => { if (was && S.items) S.items = JSON.parse(was); } }; };
async function poll() {
  // (While a recording goes up the Hatch answers nothing else: it takes one request at a time.)
  if (S.passwordBusy || S.passwordSaved || S.setupDone || S.up) return;
  const n = ++polls;
  try {
    const s = await get("/api/state");
    // (Not an answer overtaken by a later read's.)
    if (n < polled) return;
    polled = n;
    const rev = S.s ? S.s.rev : -1;
    S.real = s; S.s = lay(s); S.at = Date.now(); S.offline = false;
    // What is kept on the Hatch, and what stays as it is until its next start: read once, and again when "rev" changes.
    if (!s.first_login && !s.needs_button) {
      if (!S.items || s.rev !== S.items.rev || s.rev !== rev) S.items = await get("/api/items");
      // (Also when a page password is set or taken off: what the Hatch tells about itself depends on it.)
      if (!S.about || s.rev !== S.about.rev || S.aboutSigned !== s.has_password) { S.about = await get("/api/about"); S.aboutSigned = s.has_password; }
      // The sounds on the card: read by itself once a browser (kept there), not only when the sound list is opened.
      if (!S.files && !S.autoFiles && !s.setup && !noCard()) { S.autoFiles = true; readFiles(false); }
    }
    if (s.label || s.name) document.title = s.label || s.name;
    // Where it is and what time it is come from this phone or computer by themselves, once a page load, when the
    // Hatch does not know them and no Home Assistant tells it.
    if (!s.first_login && !s.needs_button && !s.ha && s.time && !S.autoTime) {
      S.autoTime = true;
      const z = browserZone(), send = (body) => fetch("/api/do", { method: "POST", headers: { "Content-Type": "application/json" }, body: JSON.stringify(body) }).then((r) => r.text()).catch(() => 0);
      if ((s.time.zone_from === "built" || s.time.zone_from === "ha") && z) await send({ op: "zone", by: "browser", ...zoneBody(z) });
      if (!s.time.valid) await send({ op: "set_time", epoch: Math.floor(Date.now() / 1000) });
    }
  } catch (e) { S.offline = true; }
  render();
}
// What the Hatch will take from a person, as the Hatch says it ("limits" of /api/about). Nothing is checked here
// before that has been read: the Hatch checks everything itself and says what is wrong.
const limits = () => (S.about && S.about.limits) || {};
const passwordFits = (p) => { const l = limits().password; return !l || new RegExp(`^[A-Za-z0-9${l.marks.replace(/[\\\]^-]/g, "\\$&")}]{${l.min},${l.max}}$`).test(p); };
const labelMax = () => (limits().label ? `maxlength="${limits().label}"` : "");
// A value just set by hand is shown for a moment, whatever the Hatch still reports.
const held = (k, v) => (S.hold[k] && Date.now() < S.hold[k].until ? S.hold[k].v : v);
const hold = (k, v) => { S.hold[k] = { v, until: Date.now() + 1800 }; };
