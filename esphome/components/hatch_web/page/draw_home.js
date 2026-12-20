/* ---------- drawing ---------- */
const step0 = () => ({ on: true, rgbw: [255, 0, 0, 0], b: 30, rainbow: false, effect: "none", uri: "", stock: "", vol: 30, clock: 0, loop: true,
  timing: { end: 0, seconds: 0, tap: 0, fade_seconds: 1 } });
const stepText = (s) => `${s.on ? `${fx(s) ? FX[fx(s)][0] : "Light"} ${s.b}%` : "Light off"} · ${s.uri || s.stock ? `${esc(soundName(s))} ${s.vol}%` : "No sound"}${s.clock ? ` · Clock ${s.clock}%` : ""}`;
const art = (s) => `<span class="art"><span class="disc" style="${s.on ? lampCss(s) : "--c:#27447a"}"></span><span class="tile">${s.uri || s.stock ? I.note + picImg(s.uri || stockUri(s.stock)) : s.on ? I.bulb : I.power}</span></span>`;
const range = (attrs, v, min = 1) => `<input type="range" min="${min}" max="100" value="${v}" style="--p:${((v - min) / (100 - min)) * 100}%" ${attrs}>`;
const toggle = (a, on, label, extra = "") => `<button class="sw-t ${on ? "on" : ""}" role="switch" aria-checked="${!!on}" aria-label="${label}" data-a="${a}" ${extra}><i></i></button>`;
function soundNow() {
  const s = S.s.sound;
  if (s.state === "idle") return "";
  return s.uri ? entryOf(s.uri).name : "Playing from another app";
}
function progress() {
  const s = S.s.sound;
  if (s.state === "idle" || !s.dur || s.pos == null) return null;
  const run = s.state === "playing" ? (Date.now() - S.at) / 1000 : 0;
  return { pos: held("seek", Math.min(s.dur, s.pos + run)), dur: s.dur };
}
// What is on now, for the top row of every screen: the light, then the sound.
function nowText() {
  const s = S.s, l = s.light, sn = s.sound, snd = soundNow();
  if (S.offline) return "Not reachable";
  if (!l.on && !snd) return "Off";
  const rep = snd && sn.loop && sn.uri && ![2, 3, 4, REC].includes(entryOf(sn.uri, (D.dirs.find(([d]) => sn.uri.startsWith(LIB + d + "/")) || [])[1]).kind);
  const light = l.on ? `${fx(l) === "rainbow" ? "Rainbow" : fx(l) ? FX[fx(l)][0] : "Light on"} ${l.b}%` : "";
  const sound = snd ? `${snd} ${sn.starting ? "· Starting…" : sn.state === "paused" ? "· paused" : sn.muted ? "· muted" : `${sn.vol}%${rep ? " · on repeat" : ""}`}` : "";
  return [light, sound].filter(Boolean).join(" · ");
}
// The place in a story, a piece of music or a recording, where there is one (a sound on repeat has none worth
// showing: a 22-second noise would go round and round).
function nowBar() {
  const s = S.s, sn = s.sound, snd = soundNow();
  const rep = snd && sn.loop && sn.uri && ![2, 3, 4, REC].includes(entryOf(sn.uri, (D.dirs.find(([d]) => sn.uri.startsWith(LIB + d + "/")) || [])[1]).kind), pr = snd && !rep ? progress() : null;
  return pr ? `<div class="nowp"><div class="prog"><span class="pos">${fmtClock(pr.pos)}</span><input type="range" min="0" max="${Math.round(pr.dur)}" step="1" value="${Math.round(pr.pos)}" style="--p:${(100 * pr.pos) / pr.dur}%" data-k="seek" aria-label="Position in the track"><span>${fmtClock(pr.dur)}</span></div></div>` : "";
}
// Under the top row, on every screen: a routine's step, a snoozed alarm, and the timer once its button is tapped.
function nowRows() {
  const s = S.s, end = s.off_in ? new Date(S.at + s.off_in * 1000) : null;
  return `${s.step >= 0 ? `<div class="timer"><span>Step ${s.step + 1}</span><button class="small" data-a="nextstep">Next step</button>${s.snooze_minutes ? `<button class="small" data-a="snooze">Snooze ${s.snooze_minutes} min</button>` : ""}</div>` : ""}${
    s.snoozed_minutes ? `<div class="timer"><span>Snoozed · ${s.snoozed_minutes} min</span><button class="small" data-a="endalarm">End alarm</button></div>` : ""}${
    S.timer || end ? `<div class="timer${end ? "" : " pick"}">${end ? `<span>Turns off at ${fmtTime(end.getHours(), end.getMinutes())}</span><button class="small" data-a="timer" data-v="0">Cancel timer</button>` : `<span>Turn off in</span>${TIMERS.map((t) => `<button class="chip" data-a="timer" data-v="${t}" aria-label="${t} minutes">${t}</button>`).join("")}<span>min</span>`}</div>` : ""}`;
}
const notes = () => {
  const s = S.s, out = [nowRows()];
  if (s.travel && s.travel.on && !S.offline) out.push(`<div class="warn"><span>Travel mode</span><button class="primary" data-a="travel-off">Off</button></div>`);
  if (S.offline) out.push(`<div class="warn bad">Can't reach the Hatch. It may be unplugged or off Wi-Fi.</div>`);
  if (!s.time.valid) out.push(`<div class="warn">The Hatch doesn't know the time yet. Set it from your phone in Settings.</div>`);
  else if (!s.ha && s.time.zone_from === "built" && S.tab !== "more") out.push(`<div class="warn"><span>The Hatch's clock needs to know where it is.</span><button class="primary" data-a="tab" data-v="more">Choose the timezone</button></div>`);
  return out.join("");
};
function home() {
  const it = S.items, s = S.s, active = s.light.on || s.sound.state !== "idle";
  return `${nowBar()}
    <div class="title"><h2>Touch ring</h2><button class="round" data-a="addring" aria-label="Add to the touch ring">${I.plus}</button></div>
    ${it.ring.length ? it.ring.map((x, i) => (x.used ? `<div class="card ${active && s.fav === i ? "cur" : ""}"><span class="num">${i + 1}</span>
      <button class="main" data-a="play" data-i="${i}" aria-label="Play ${esc(x.name || `item ${i + 1}`)}">${art(x)}<span class="txt"><b>${esc(x.name || `Item ${i + 1}`)}</b><small>${stepText(x)}</small></span></button>
      <button class="iconbtn" data-a="menu" data-v="r${i}" aria-label="More for ${esc(x.name || `item ${i + 1}`)}" aria-expanded="${S.menu === `r${i}`}">${I.dots}</button>
      ${S.menu === `r${i}` ? `<div class="menu"><button data-a="editring" data-i="${i}">${I.pencil}Edit</button>
        ${i > 0 ? `<button data-a="move" data-i="${i}" data-v="${i - 1}">${I.up}Move up</button>` : ""}${i < it.ring.length - 1 ? `<button data-a="move" data-i="${i}" data-v="${i + 1}">${I.down}Move down</button>` : ""}
        <button data-a="ringtosched" data-i="${i}">${I.cal}Schedule</button><button class="danger" data-a="delring" data-i="${i}">${I.trash}Remove</button></div>` : ""}</div>`
      : `<div class="card dim"><span class="num">${i + 1}</span><span class="main"><span class="txt"><small>Empty</small></span></span></div>`)).join("")
      + ``
      : `<div class="empty">${I.ring}<p>Nothing on the touch ring yet.</p><button class="primary" data-a="addring">${I.plus}Add the first one</button>${noCard() ? "" : '<button class="ghost" data-a="stock-go">Bring over from the Hatch app</button>'}</div>`}`;
}
function sched() {
  const it = S.items, list = it.scheds.filter((x) => x.days & (1 << S.day)).sort((a, b) => a.h * 60 + a.m - (b.h * 60 + b.m));
  return `<div class="title"><h2>Schedule</h2><button class="round" data-a="addsched" aria-label="Add a schedule">${I.plus}</button></div>
    <div class="days week">${DAYS.map((l, d) => `<button class="day ${d === S.day ? "sel" : ""}" data-a="day" data-v="${d}" aria-label="${DAY_NAMES[d]}" aria-pressed="${d === S.day}">${l}${it.scheds.some((x) => x.days & (1 << d)) ? "<i></i>" : ""}</button>`).join("")}</div>
    ${list.length ? list.map((x) => `<div class="card ${x.enabled ? "" : "dim"}"><span class="when">${fmtTime(x.h, x.m).replace(" ", "<br>")}</span>
      <button class="main" data-a="editsched" data-i="${x.i}" data-v="s${x.i}">${art(x)}<span class="txt"><b>${esc(x.name || "Schedule")}</b><small>${x.enabled ? (x.minutes ? fmtMin(x.minutes) : "Stays on") + (x.once ? " · only once" : "") + (x.skip ? " · skips the next" + (x.skip > 1 ? ` ${x.skip}` : "") : "") : "Turned off"}</small></span></button>
      <button class="iconbtn" data-a="menu" data-v="s${x.i}" aria-label="More for ${esc(x.name || "schedule")}" aria-expanded="${S.menu === `s${x.i}`}">${I.dots}</button>
      ${S.menu === `s${x.i}` ? `<div class="menu"><button data-a="playsched" data-i="${x.i}">${I.play}Play now</button>
        <button data-a="editsched" data-i="${x.i}">${I.pencil}Edit</button>${x.enabled && !x.once ? `<button data-a="schedskip" data-i="${x.i}" data-v="${x.skip ? 0 : 1}">${I.cal}${x.skip ? "Don't skip" : "Skip next time"}</button>` : ""}<button data-a="schedon" data-i="${x.i}" data-v="${x.enabled ? 0 : 1}">${I.power}${x.enabled ? "Turn off" : "Turn on"}</button>
        <button class="danger" data-a="delsched" data-i="${x.i}">${I.trash}Delete</button></div>` : ""}</div>`).join("")
      : `<div class="empty">${I.cal}<p>Nothing scheduled for ${DAY_NAMES[S.day]}.</p></div>`}
    `;
}
