function editor() {
  const e = S.edit, s = e.step, ring = e.kind === "ring", hasSound = !!(s.uri || s.stock), mins = e.minutes || 0, listed = !mins || DURATIONS.includes(mins);
  return `<section><label class="field">Name<input type="text" maxlength="32" data-k="e-name" value="${esc(e.name)}" placeholder="${ring ? "Bedtime" : "Time to rise"}"></label>
      ${ring ? "" : `<label class="field">Starts at<input type="time" data-k="e-time" value="${String(e.h).padStart(2, "0")}:${String(e.m).padStart(2, "0")}"></label>
      <div class="field">On<div class="days">${DAYS.map((l, d) => `<button class="day ${e.days & (1 << d) ? "sel" : ""}" data-a="e-day" data-v="${d}" aria-label="${DAY_NAMES[d]}" aria-pressed="${!!(e.days & (1 << d))}">${l}</button>`).join("")}</div></div>
      <label class="field">How long<select data-k="e-minutes"><option value="0" ${!mins ? "selected" : ""}>Stays on until turned off</option>${DURATIONS.map((d) => `<option value="${d}" ${mins === d ? "selected" : ""}>${fmtMin(d)}</option>`).join("")}${listed ? "" : `<option value="${mins}" selected>${fmtMin(mins)}</option>`}</select></label>
      <label class="field">If something is playing<select data-k="e-overlap"><option value="0" ${!e.waitIfPlaying ? "selected" : ""}>Start this routine</option><option value="1" ${e.waitIfPlaying ? "selected" : ""}>Skip this start</option></select></label>
      <div class="line"><span class="two">Wake-up alarm</span>${toggle("e-alarm", e.wakeAlarm, "Wake-up alarm")}</div>
      ${e.wakeAlarm ? `<label class="field">Snooze in minutes (0 to disable)<input type="number" min="0" max="60" step="1" data-k="e-snooze" value="${e.snoozeMinutes}"></label>` : ""}
      <label class="field">Repeats<select data-k="e-once"><option value="0" ${e.once ? "" : "selected"}>On the days above</option><option value="1" ${e.once ? "selected" : ""}>Only once, then off</option></select></label>
      ${e.steps[0].on ? `<label class="field">The light comes up over<select data-k="e-fadein">${slowOpts(e.fadeIn, FADES)}</select></label>
      ${e.fadeIn && !fx(e.steps[0]) ? `<div class="line"><span class="two">Sunrise colors</span>${toggle("e-sunrise", e.sunrise, "Sunrise colors")}</div>` : ""}
      ${mins ? `<label class="field">The light goes down over the last<select data-k="e-fadeout">${slowOpts(e.fadeOut, FADES.filter((m) => m <= mins))}</select></label>` : ""}` : ""}
      ${e.steps[0].uri ? `<label class="field">The sound comes up over<select data-k="e-soundin">${slowOpts(e.soundIn, SOUND_INS)}</select></label>` : ""}`}</section>
    <section><div class="line"><span class="two">Child Lock during this routine</span>${toggle("e-lock", e.childLock, "Child Lock during this routine")}</div>
      <div class="seg">${e.steps.map((_, i) => `<button class="${i === e.current ? "on" : ""}" data-a="e-step" data-v="${i}" aria-pressed="${i === e.current}">Step ${i + 1}</button>`).join("")}</div>
      <div class="steph"><span class="sub">${stepText(s)}</span>${e.steps.length > 1 ? '<button class="small" data-a="e-remove-step">Remove step</button>' : ""}</div>
      ${(([color, effect]) => `<div class="lbl">Color</div>${color}<div class="lbl">Effect</div>${effect}`)(lightControls(s, "e-", true))}
      <div class="lbl">Clock</div>${clockLevel("e-", s.clock, s.clock || 30, "")}
      <div class="lbl">Sound</div><div class="pickline"><span class="cur">${hasSound ? I.note : I.mute}${hasSound ? esc(soundName(s)) : "No sound"}</span><button class="small" data-a="e-pick">Change</button></div>
      ${hasSound ? `<div class="row">${I.vol}${range(`data-k="e-vol" aria-label="Volume"`, s.vol)}<span class="val">${s.vol}%</span></div>` : ""}
      <label class="field">End this step<select data-k="e-end">
        ${e.current === e.steps.length - 1 ? `<option value="0" ${s.timing.end === 0 ? "selected" : ""}>When turned off</option>` : ""}
        <option value="1" ${s.timing.end === 1 ? "selected" : ""}>After a set time</option>
        ${hasSound ? `<option value="2" ${s.timing.end === 2 ? "selected" : ""}>When the sound finishes</option>` : ""}
      </select></label>
      ${s.timing.end === 1 ? `<label class="field">Duration in seconds<input type="number" min="1" max="86400" step="1" data-k="e-seconds" value="${s.timing.seconds || ""}"></label>` : ""}
      <label class="field">Light fade in seconds<input type="number" min="0" max="600" step="1" data-k="e-fade" value="${s.timing.fade_seconds}"></label>
      <label class="field">When the top is tapped<select data-k="e-top">
        <option value="0" ${s.timing.tap === 0 ? "selected" : ""}>Go to the next touch-ring item</option>
        <option value="1" ${s.timing.tap === 1 ? "selected" : ""}>Go to the next step</option>
        ${e.wakeAlarm && e.snoozeMinutes ? `<option value="2" ${s.timing.tap === 2 ? "selected" : ""}>Snooze the alarm</option>` : ""}
        <option value="3" ${s.timing.tap === 3 ? "selected" : ""}>Ignore the tap</option>
      </select></label>
      <button class="ghost" data-a="e-try">${I.play}Try this step on the Hatch</button>
      ${e.steps.length < 3 ? '<button class="ghost" data-a="e-add-step">Add a step</button>' : ""}</section>`;
}
function picker() {
  const s = S.edit.step;
  return `<button class="nonebtn ${s.uri || s.stock ? "" : "sel"}" data-a="picknone">${I.mute}No sound</button>${soundList("pick", s.uri || (s.stock ? stockUri(s.stock) : ""))}`;
}
