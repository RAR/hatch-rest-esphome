// The light's controls in two parts, [color, effect]: a card each on the Play tab, under a label each in an editor.
function lightControls(l, pre, editing) {
  const cur = l.rgbw, preset = D.colors.some(([, c]) => same(c, cur)), f = l.on ? fx(l) : "", own = !f || ownFx(f);
  // One effect: a round tile that shows it, and its name. In the light's own color where the effect is.
  const tile = (k, a) => `<button class="fxt ${f === k ? "sel" : ""}" aria-pressed="${f === k}" data-a="${pre}${a}" ${a === "fx" ? `data-v="${k}"` : ""}><i style="${FX[k][1] ? `background:${FX[k][1]}` : `--c:${cssColor(cur)};background:${FX[k][2]}`}"></i><span>${FX[k][0]}</span></button>`;
  return [`<div class="swatches">
      <button class="sw off ${l.on ? "" : "sel"}" data-a="${pre}off" aria-label="Light off" title="Off">${I.bulboff}</button>
      ${D.colors.map(([nm, c]) => `<button class="sw ${l.on && own && same(c, cur) ? "sel" : ""}" title="${nm}" aria-label="${nm}" style="--c:${cssColor(c)}" data-a="${pre}color" data-v="${c.join(",")}"></button>`).join("")}</div>
    ${!own ? "" : `<input class="hue ${l.on && !preset ? "sel" : ""}" type="range" min="0" max="359" value="${rgbwToHue(cur)}" style="--h:hsl(${rgbwToHue(cur)} 100% 55%)" data-k="${pre}hue" aria-label="Any color">`}
    ${l.on || !editing ? `<div class="row last">${I.sun}${range(`data-k="${pre}b" aria-label="Brightness"`, l.b)}<span class="val">${l.b}%</span></div>` : ""}`,
  `<div class="fxs">${tile("rainbow", "rainbow")}${fxMore().map((k) => tile(k, "fx")).join("")}</div>
    ${!editing && f === "sound" && l.depth !== undefined ? `<div class="lbl sub">How much the light moves</div><div class="row last ends"><span>Less</span>${range('data-k="l-depth" aria-label="How much the light moves with the sound"', held("depth", l.depth), 0)}<span>More</span></div>` : ""}`];
}
// The clock's brightness: the light's, or its own. `own` is the level when it has one (0: the light's).
const clockLevel = (pre, own, level, note) => `<div class="lbl sub">Brightness${note ? ` · ${note}` : ""}</div><div class="seg mini"><button class="${own ? "" : "on"}" data-a="${pre}clockauto" data-v="1" aria-pressed="${!own}">Same as the light</button><button class="${own ? "on" : ""}" data-a="${pre}clockauto" data-v="0" aria-pressed="${!!own}">Its own</button></div>
  ${own ? `<div class="row last">${I.clock}${range(`data-k="${pre === "e-" ? "e-clock" : "kb"}" aria-label="Clock brightness"`, level)}<span class="val">${level}%</span></div>` : ""}`;
function soundList(mode, chosen) {
  const all = entries(), q = S.q.trim().toLowerCase(), playing = S.s.sound.state !== "idle" ? S.s.sound.uri : "", card = !noCard();
  const kinds = KINDS.map((k, i) => [i, k]).filter(([i]) => (i === REC && card) || all.some((x) => x.kind === i)), mine = !q && S.kind === REC && card;
  const list = q ? all.filter((x) => x.name.toLowerCase().includes(q) || x.who.toLowerCase().includes(q)) : all.filter((x) => x.kind === S.kind);
  const mark = mode === "pick" ? chosen : playing;
  const add = !mine ? "" : S.up ? `<div class="uprow"><span>${esc(S.up.name)}</span>${S.up.converting ? `<span>Converting…</span>` : `<progress max="100" value="${S.up.pct}"></progress><span class="val">${S.up.pct}%</span>`}</div>`
    : S.rec ? `<div class="uprow"><span>Recording</span><span class="val">${recClock(S.rec.sec)}</span><button class="small on" data-a="recstop">Stop</button></div>`
    : `<button class="primary addrec" data-a="addrec">${I.plus}Add a recording</button>${canRecord() ? `<button class="ghost addrec" data-a="rec">${I.mic}Record</button>` : ""}`;
  const recMenu = (x) => (mode === "play" && x.rec ? `<button class="iconbtn" data-a="menu" data-v="c${esc(x.uri)}" aria-label="More for ${esc(x.name)}" aria-expanded="${S.menu === `c${x.uri}`}">${I.dots}</button>
      ${S.menu === `c${x.uri}` ? `<div class="menu"><button data-a="recname" data-v="${esc(x.uri)}">${I.pencil}Rename</button><button class="danger" data-a="recdel" data-v="${esc(x.uri)}">${I.trash}Delete</button></div>` : ""}` : "");
  const rows = !list.length ? (mine && (S.up || S.rec) ? "" : `<p class="hint">${q ? "Nothing matches that search." : "Nothing here yet."}</p>`)
    : mode === "play" && !q && S.kind === 0 ? `<div class="tiles">${list.map((x) => `<button class="stile ${mark === x.uri ? "sel" : ""}" data-a="sound" data-v="${esc(x.uri)}"><span class="sic">${I.music}${picImg(x.uri)}</span><span>${esc(x.name)}</span></button>`).join("")}</div>`
    : `<p class="count">${list.length} ${list.length === 1 ? "sound" : "sounds"}</p>` + list.map((x) => `<div class="prow ${x.rec ? "rec" : ""} ${mark === x.uri ? "sel" : ""}"><button class="pmain" data-a="sound" data-v="${esc(x.uri)}"><span class="pth">${mode === "pick" ? I.note : I.play}${picImg(x.uri)}</span>
      <span class="ptxt"><span class="pt">${esc(x.name)}</span>${[fmtLen(x.sec), x.who, q ? KINDS[x.kind] : ""].filter(Boolean).length ? `<span class="ps">${esc([fmtLen(x.sec), x.who, q ? KINDS[x.kind] : ""].filter(Boolean).join(" · "))}</span>` : ""}</span></button>
      ${mode === "pick" ? `<button class="iconbtn" data-a="preview" data-v="${esc(x.uri)}" aria-label="Play ${esc(x.name)} on the Hatch">${I.play}</button>` : ""}${recMenu(x)}</div>`).join("");
  return `<input class="search" type="text" data-k="q" value="${esc(S.q)}" placeholder="Search ${all.length} sounds" aria-label="Search sounds">
    <div class="kinds fit" style="--kf:${S.kf || 13.5}px">${kinds.map(([i, k]) => `<button class="chip ${!q && S.kind === i ? "sel" : ""}" data-a="kind" data-v="${i}" aria-pressed="${!q && S.kind === i}"${i === REC ? ` aria-label="${k}" title="${k}">${I.mic}` : `>${k}`}</button>`).join("")}</div>
    ${S.files || !card ? "" : `<div class="warn"><span>${S.reading ? "Reading the sounds on the card…" : "This Hatch has hundreds more sounds on its card."}</span>${S.reading ? "" : `<button class="primary" data-a="readfiles">Read the sound list</button>`}</div>`}
    <div id="list">${add}${rows}</div>`;
}
function play() {
  const s = S.s, l = s.light, snd = s.sound, vol = snd.vol, k = s.clock, kb = held("kb", k.b);
  const pp = snd.state === "playing" ? `<button class="pp" data-a="pause" aria-label="Pause">${I.pause}</button>` : snd.state === "paused" ? `<button class="pp" data-a="resume" aria-label="Resume">${I.play}</button>`
    : `<button class="pp" data-a="playlast" aria-label="Play" ${store.get("hatch-last") ? "" : "disabled"}>${I.play}</button>`;
  return `${nowBar()}
    <div class="seg"><button class="${S.lib === "sound" ? "on" : ""}" data-a="lib" data-v="sound">Sound</button><button class="${S.lib === "light" ? "on" : ""}" data-a="lib" data-v="light">Light</button></div>
    ${S.lib === "sound" ? `<div class="row"><button class="iconbtn ${snd.muted ? "on" : ""}" data-a="mute" aria-pressed="${snd.muted}" aria-label="${snd.muted ? "Unmute" : "Mute"}">${snd.muted ? I.mute : I.vol}</button>
        ${range(`data-k="vol" aria-label="Volume" class="${snd.muted ? "dim" : ""}"`, vol, 0)}<span class="val">${vol}%</span>${pp}</div>${soundList("play")}`
      : (([color, effect]) => `<h3 class="sec">Color</h3><section>${color}</section>
        <h3 class="sec">Effect</h3><section>${effect}</section>
        <h3 class="sec">Clock</h3>
        <section><div class="line"><span class="two">Show the time</span>${toggle("showclock", k.show, "Show the time")}</div>
        ${k.show || k.text === undefined ? "" : `<label class="field">Text instead of the time<input type="text" maxlength="128" data-k="clocktext" value="${esc(k.text)}" placeholder="e.g. SLEEP"></label>`}
        ${clockLevel("", !k.follow, kb, k.held ? "Held by what is playing" : "")}</section>`)(lightControls(l, "l-", false))}`;
}
