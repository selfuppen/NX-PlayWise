// Deterministic high-resolution vector scenery with optional ambient motion on the hero canvas.
const LANDSCAPE_PALETTES = {
  slate: {
    daySky: ["#27429c", "#4b7be8", "#93c7ff", "#ffe3b8"],
    nightSky: ["#090c22", "#172052", "#343b84", "#7a5ca8"],
    aurora: ["rgba(110, 231, 220, 0.24)", "rgba(130, 152, 255, 0.18)"],
    mountains: ["#6b7fd7", "#4859a8", "#2d3b7c"],
    nightMountains: ["#3c437d", "#282e61", "#1a204a"],
    water: ["#2b78b8", "#58b7dc"],
    nightWater: ["#192253", "#2b3a78"],
    foliage: ["#1b6967", "#2d9283", "#8de38d"],
    nightFoliage: ["#11264f", "#1d4474", "#3d8585"]
  },
  paper: {
    daySky: ["#994452", "#dc776a", "#f8bb86", "#fff1c7"],
    nightSky: ["#160f1a", "#2b1d2e", "#513245", "#8f5460"],
    aurora: ["rgba(255, 198, 130, 0.22)", "rgba(235, 128, 120, 0.16)"],
    mountains: ["#b7747f", "#8a5263", "#5f394c"],
    nightMountains: ["#513444", "#382433", "#251825"],
    water: ["#3e7588", "#6daab7"],
    nightWater: ["#222234", "#38344b"],
    foliage: ["#2c6158", "#488b76", "#b8da82"],
    nightFoliage: ["#1d2b3a", "#2b4553", "#587f6b"]
  },
  teal: {
    daySky: ["#0e5866", "#238b96", "#7be2cb", "#f7f5b5"],
    nightSky: ["#071b22", "#0f323c", "#1d525b", "#4b7b7d"],
    aurora: ["rgba(120, 255, 214, 0.26)", "rgba(70, 200, 220, 0.16)"],
    mountains: ["#56a8a5", "#327e7e", "#1e5b60"],
    nightMountains: ["#25575c", "#173c43", "#0f2931"],
    water: ["#1c7c88", "#4ec7c4"],
    nightWater: ["#102c36", "#1d4a56"],
    foliage: ["#145b58", "#248779", "#94e78c"],
    nightFoliage: ["#0d2b35", "#184a54", "#3b897f"]
  },
  dusk: {
    daySky: ["#46237a", "#7f46c9", "#d58cd9", "#ffb69c"],
    nightSky: ["#0d091f", "#1e1645", "#3d296e", "#874f8e"],
    aurora: ["rgba(220, 148, 255, 0.26)", "rgba(130, 140, 255, 0.18)"],
    mountains: ["#8e66bd", "#644496", "#422b6e"],
    nightMountains: ["#462f6f", "#2e1f52", "#1e153b"],
    water: ["#484f9e", "#7e8be0"],
    nightWater: ["#1e1945", "#362b6d"],
    foliage: ["#23456b", "#376e8f", "#a3d69c"],
    nightFoliage: ["#151d42", "#243463", "#4c6d8e"]
  }
};

const LANDSCAPE_LOOP = new WeakMap();

function renderLandscapeFrame(canvas, state, phase) {
  const pen = canvas.getContext("2d");
  if (!pen) return;
  const W = 640;
  const H = 320;
  const scaleX = canvas.width / W;
  const scaleY = canvas.height / H;
  const {theme, night, resting, school, dock} = state;
  const pal = LANDSCAPE_PALETTES[theme] || LANDSCAPE_PALETTES.slate;
  const skyColors = night ? pal.nightSky : pal.daySky;
  const mtColors = night ? pal.nightMountains : pal.mountains;
  const waterColors = night ? pal.nightWater : pal.water;
  const treeColors = night ? pal.nightFoliage : pal.foliage;

  let seed = 23457;
  function rand() {
    seed = (seed * 16807) % 2147483647;
    return seed / 2147483647;
  }

  pen.save();
  pen.setTransform(scaleX, 0, 0, scaleY, 0, 0);
  pen.clearRect(0, 0, W, H);

  // 1. Sky gradient
  const sky = pen.createLinearGradient(0, 0, 0, 224);
  sky.addColorStop(0, skyColors[0]);
  sky.addColorStop(0.38, skyColors[1]);
  sky.addColorStop(0.75, skyColors[2]);
  sky.addColorStop(1, skyColors[3]);
  pen.fillStyle = sky;
  pen.fillRect(0, 0, W, H);

  // 2. Soft aurora / atmospheric horizon glow
  const glow = pen.createRadialGradient(500, night ? 78 : 112, 18, 500, 100, 320);
  glow.addColorStop(0, night ? "rgba(255, 245, 200, 0.28)" : "rgba(255, 240, 195, 0.48)");
  glow.addColorStop(0.45, pal.aurora[0]);
  glow.addColorStop(1, "rgba(0, 0, 0, 0)");
  pen.fillStyle = glow;
  pen.fillRect(0, 0, W, 240);

  if (night) {
    pen.save();
    for (let i = 0; i < 2; i++) {
      const wave = Math.sin(phase * 0.7 + i * 1.9) * 10;
      const aur = pen.createLinearGradient(220, 10, 620, 130);
      aur.addColorStop(0, "rgba(0,0,0,0)");
      aur.addColorStop(0.45, pal.aurora[i]);
      aur.addColorStop(1, "rgba(0,0,0,0)");
      pen.fillStyle = aur;
      pen.beginPath();
      pen.moveTo(210, 75 + i * 24 + wave);
      pen.bezierCurveTo(330, 18 + wave, 470, 95 - wave, 640, 36 + i * 18);
      pen.lineTo(640, 118 + i * 18);
      pen.bezierCurveTo(470, 145 - wave, 340, 72 + wave, 210, 115 + i * 15);
      pen.closePath();
      pen.fill();
    }
    pen.restore();
  }

  // 3. Stars at night (deterministic positions + gentle shimmer)
  for (let i = 0; i < 58; i++) {
    const sx = rand() * W;
    const sy = rand() * 145;
    const sr = 0.7 + rand() * 1.5;
    const twinkle = night ? (0.45 + 0.55 * Math.sin(phase * 1.8 + i * 1.3)) : 0;
    if (night) {
      pen.fillStyle = `rgba(255, 248, 214, ${twinkle.toFixed(3)})`;
      pen.beginPath();
      pen.arc(sx, sy, sr, 0, Math.PI * 2);
      pen.fill();
      if (i % 13 === 0) {
        pen.strokeStyle = `rgba(255, 250, 224, ${(twinkle * 0.65).toFixed(3)})`;
        pen.lineWidth = 0.9;
        pen.beginPath();
        pen.moveTo(sx - sr * 3, sy);
        pen.lineTo(sx + sr * 3, sy);
        pen.moveTo(sx, sy - sr * 3);
        pen.lineTo(sx, sy + sr * 3);
        pen.stroke();
      }
    }
  }

  // 4. Sun or crescent moon
  const orbX = 524;
  const orbY = 68;
  const halo = pen.createRadialGradient(orbX, orbY, 10, orbX, orbY, 76);
  halo.addColorStop(0, night ? "rgba(255, 247, 212, 0.52)" : "rgba(255, 240, 168, 0.62)");
  halo.addColorStop(0.5, night ? "rgba(202, 214, 255, 0.16)" : "rgba(255, 212, 140, 0.22)");
  halo.addColorStop(1, "rgba(0, 0, 0, 0)");
  pen.fillStyle = halo;
  pen.beginPath();
  pen.arc(orbX, orbY, 76, 0, Math.PI * 2);
  pen.fill();

  if (night) {
    pen.save();
    pen.beginPath();
    pen.arc(orbX, orbY, 24, 0, Math.PI * 2);
    pen.fillStyle = "#fff5d1";
    pen.fill();
    pen.globalCompositeOperation = "destination-out";
    pen.beginPath();
    pen.arc(orbX + 10, orbY - 7, 20, 0, Math.PI * 2);
    pen.fill();
    pen.restore();
    // Re-fill sky behind punched crescent cleanly via subtle tint
    pen.save();
    pen.globalCompositeOperation = "destination-over";
    pen.fillStyle = sky;
    pen.fillRect(orbX - 30, orbY - 30, 60, 60);
    pen.restore();
  } else {
    const sunGrad = pen.createRadialGradient(orbX - 4, orbY - 4, 4, orbX, orbY, 26);
    sunGrad.addColorStop(0, "#fffbe2");
    sunGrad.addColorStop(0.7, "#ffe48c");
    sunGrad.addColorStop(1, "#ffbe6b");
    pen.fillStyle = sunGrad;
    pen.beginPath();
    pen.arc(orbX, orbY, 26, 0, Math.PI * 2);
    pen.fill();
  }

  // 5. Soft layered drifting clouds
  const cloudFill = night ? "rgba(182, 168, 224, 0.22)" : "rgba(255, 250, 240, 0.72)";
  const cloudSpecs = [
    [325, 58, 1.05, 0.9],
    [438, 86, 0.85, 0.65],
    [575, 102, 0.9, 1.1],
    [255, 96, 0.72, 0.55]
  ];
  pen.fillStyle = cloudFill;
  cloudSpecs.forEach(([cx, cy, scale, speed], idx) => {
    const drift = ((cx + phase * 8 * speed + idx * 17) % (W + 140)) - 70;
    const x = phase === 0 ? cx : drift;
    pen.beginPath();
    pen.arc(x, cy, 14 * scale, 0, Math.PI * 2);
    pen.arc(x + 16 * scale, cy - 5 * scale, 18 * scale, 0, Math.PI * 2);
    pen.arc(x + 34 * scale, cy, 13 * scale, 0, Math.PI * 2);
    pen.arc(x + 17 * scale, cy + 4 * scale, 14 * scale, 0, Math.PI * 2);
    pen.fill();
  });

  // 6. Smooth layered mountain ridges
  const mountainProfiles = [
    {baseY: 168, amp: 46, freq: 0.011, shift: 0.8, snow: true},
    {baseY: 192, amp: 34, freq: 0.014, shift: 2.3, snow: false},
    {baseY: 214, amp: 24, freq: 0.017, shift: 4.1, snow: false}
  ];
  mountainProfiles.forEach((profile, layer) => {
    const grad = pen.createLinearGradient(0, profile.baseY - profile.amp, 0, 245);
    grad.addColorStop(0, mtColors[layer]);
    grad.addColorStop(1, night ? "#12173a" : mtColors[Math.min(2, layer + 1)]);
    pen.fillStyle = grad;
    pen.beginPath();
    pen.moveTo(0, 245);
    for (let x = 0; x <= W; x += 8) {
      const y = profile.baseY - Math.abs(Math.sin(x * profile.freq + profile.shift)) * profile.amp -
        Math.cos(x * profile.freq * 2.1 + layer) * (profile.amp * 0.25);
      pen.lineTo(x, y);
    }
    pen.lineTo(W, 245);
    pen.closePath();
    pen.fill();

    if (profile.snow) {
      pen.fillStyle = night ? "rgba(218, 226, 255, 0.22)" : "rgba(255, 250, 248, 0.42)";
      pen.beginPath();
      pen.moveTo(0, profile.baseY);
      for (let x = 0; x <= W; x += 8) {
        const ridge = profile.baseY - Math.abs(Math.sin(x * profile.freq + profile.shift)) * profile.amp -
          Math.cos(x * profile.freq * 2.1 + layer) * (profile.amp * 0.25);
        pen.lineTo(x, ridge);
      }
      for (let x = W; x >= 0; x -= 8) {
        const ridge = profile.baseY - Math.abs(Math.sin(x * profile.freq + profile.shift)) * profile.amp -
          Math.cos(x * profile.freq * 2.1 + layer) * (profile.amp * 0.25);
        pen.lineTo(x, Math.min(profile.baseY - 6, ridge + 10));
      }
      pen.closePath();
      pen.fill();
    }
  });

  // Valley mist band
  const mist = pen.createLinearGradient(0, 194, 0, 238);
  mist.addColorStop(0, "rgba(255,255,255,0)");
  mist.addColorStop(0.5, night ? "rgba(180, 175, 235, 0.14)" : "rgba(255, 250, 242, 0.28)");
  mist.addColorStop(1, "rgba(255,255,255,0)");
  pen.fillStyle = mist;
  pen.fillRect(0, 194, W, 44);

  // 7. Lake and shimmering reflections
  const water = pen.createLinearGradient(0, 224, 0, H);
  water.addColorStop(0, waterColors[0]);
  water.addColorStop(1, waterColors[1]);
  pen.fillStyle = water;
  pen.fillRect(0, 224, W, H - 224);

  // Orb reflection on lake
  const refl = pen.createLinearGradient(orbX, 224, orbX, 312);
  refl.addColorStop(0, night ? "rgba(255, 245, 200, 0.34)" : "rgba(255, 236, 170, 0.45)");
  refl.addColorStop(1, "rgba(255, 255, 255, 0)");
  pen.fillStyle = refl;
  for (let r = 0; r < 14; r++) {
    const ry = 228 + r * 6;
    const rw = Math.max(8, 42 - r * 2.2) + Math.sin(phase * 2.2 + r) * 4;
    const rx = orbX - rw / 2 + Math.cos(phase * 1.7 + r * 0.8) * 3;
    pen.beginPath();
    pen.roundRect(rx, ry, rw, 2.6, 1.3);
    pen.fill();
  }

  // Gentle lake ripples
  pen.fillStyle = night ? "rgba(188, 204, 255, 0.22)" : "rgba(255, 255, 255, 0.34)";
  for (let i = 0; i < 36; i++) {
    const lx = rand() * W;
    const ly = 230 + rand() * 78;
    const lw = 10 + rand() * 26;
    const shift = Math.sin(phase * 1.4 + i) * 5;
    pen.beginPath();
    pen.roundRect(lx + shift, ly, lw, 1.8, 0.9);
    pen.fill();
  }

  // 8. Shoreline grassy peninsula on the right
  const shore = pen.createLinearGradient(350, 198, 640, 232);
  shore.addColorStop(0, treeColors[1]);
  shore.addColorStop(1, treeColors[0]);
  pen.fillStyle = shore;
  pen.beginPath();
  pen.moveTo(354, 226);
  pen.quadraticCurveTo(445, 198, 550, 208);
  pen.quadraticCurveTo(605, 212, W, 202);
  pen.lineTo(W, 232);
  pen.lineTo(354, 232);
  pen.closePath();
  pen.fill();

  // Shoreline rim highlight
  pen.strokeStyle = treeColors[2];
  pen.lineWidth = 2.5;
  pen.beginPath();
  pen.moveTo(356, 225);
  pen.quadraticCurveTo(445, 198, 550, 208);
  pen.quadraticCurveTo(605, 212, W, 202);
  pen.stroke();

  // 9. Stylized pine trees along the shore & foreground
  function drawPine(px, py, size) {
    pen.fillStyle = night ? "#221b38" : "#4b3248";
    pen.fillRect(px - 2, py - size * 0.25, 4, size * 0.25);
    for (let tier = 0; tier < 3; tier++) {
      const topY = py - size + tier * size * 0.22;
      const botY = topY + size * 0.42;
      const halfW = (tier + 1.4) * size * 0.16;
      pen.fillStyle = treeColors[0];
      pen.beginPath();
      pen.moveTo(px, topY);
      pen.lineTo(px + halfW, botY);
      pen.lineTo(px - halfW, botY);
      pen.closePath();
      pen.fill();

      pen.fillStyle = treeColors[1];
      pen.beginPath();
      pen.moveTo(px, topY);
      pen.lineTo(px, botY);
      pen.lineTo(px - halfW, botY);
      pen.closePath();
      pen.fill();
    }
  }

  for (const [tx, ty, ts] of [[382, 218, 36], [406, 214, 54], [430, 214, 40], [568, 212, 48], [602, 210, 64], [626, 208, 44]]) {
    drawPine(tx, ty, ts);
  }

  // 10. Cozy shore cabin (roof color adapts to school mode)
  const cx = 456;
  const cy = 166;
  // Chimney & gentle smoke
  pen.fillStyle = night ? "#482b47" : "#6f3c58";
  pen.fillRect(cx + 46, cy - 22, 9, 24);
  for (let s = 0; s < 3; s++) {
    const t = ((phase * 0.45 + s * 0.33) % 1);
    const sx = cx + 50 + Math.sin(phase * 1.5 + s * 2) * 5 + t * 8;
    const sy = cy - 26 - t * 24;
    pen.fillStyle = `rgba(255, 255, 255, ${(0.34 * (1 - t)).toFixed(3)})`;
    pen.beginPath();
    pen.arc(sx, sy, 3.5 + t * 4, 0, Math.PI * 2);
    pen.fill();
  }

  // Cabin walls
  pen.fillStyle = night ? "#9e536e" : "#ffbe73";
  pen.beginPath();
  pen.roundRect(cx, cy + 4, 48, 36, 3);
  pen.fill();
  pen.fillStyle = night ? "#68344f" : "#c67763";
  pen.beginPath();
  pen.roundRect(cx + 38, cy + 4, 22, 36, 3);
  pen.fill();

  // Cabin roof
  const roofMain = school ? "#4b62e8" : "#ff6e54";
  const roofShadow = school ? "#2e3c9e" : "#963357";
  pen.fillStyle = roofShadow;
  pen.beginPath();
  pen.moveTo(cx + 26, cy - 24);
  pen.lineTo(cx + 66, cy + 8);
  pen.lineTo(cx + 38, cy + 8);
  pen.closePath();
  pen.fill();
  pen.fillStyle = roofMain;
  pen.beginPath();
  pen.moveTo(cx + 24, cy - 24);
  pen.lineTo(cx + 48, cy + 8);
  pen.lineTo(cx - 8, cy + 8);
  pen.closePath();
  pen.fill();

  // Warm cabin windows & door
  pen.fillStyle = "#5c304f";
  pen.beginPath();
  pen.roundRect(cx + 15, cy + 19, 12, 21, [4, 4, 0, 0]);
  pen.fill();
  const winGlow = pen.createRadialGradient(cx + 49, cy + 20, 2, cx + 49, cy + 20, 26);
  winGlow.addColorStop(0, "rgba(255, 240, 150, 0.55)");
  winGlow.addColorStop(1, "rgba(255, 240, 150, 0)");
  pen.fillStyle = winGlow;
  pen.fillRect(cx + 24, cy, 48, 42);
  pen.fillStyle = "#ffe987";
  pen.beginPath();
  pen.roundRect(cx + 44, cy + 14, 10, 11, 2);
  pen.roundRect(cx + 5, cy + 16, 7, 9, 2);
  pen.fill();

  // 11. Cute shore sprout mascot (adapts to resting / dock / school)
  const bob = phase === 0 ? 0 : Math.sin(phase * 2.2) * 1.6;
  const mx = 538;
  const my = 186 + bob;
  // Soft glow under mascot when eye-care resting or docked
  if (resting || dock) {
    const aura = pen.createRadialGradient(mx, my, 4, mx, my, 24);
    aura.addColorStop(0, dock ? "rgba(255, 184, 92, 0.35)" : "rgba(138, 255, 198, 0.35)");
    aura.addColorStop(1, "rgba(0,0,0,0)");
    pen.fillStyle = aura;
    pen.beginPath();
    pen.arc(mx, my, 24, 0, Math.PI * 2);
    pen.fill();
  }
  // Sprout stem & leaves
  pen.strokeStyle = treeColors[0];
  pen.lineWidth = 2.4;
  pen.beginPath();
  pen.moveTo(mx, my - 10);
  pen.quadraticCurveTo(mx, my - 19, mx - 2, my - 21);
  pen.stroke();
  pen.fillStyle = "#a3ff7a";
  pen.beginPath();
  pen.ellipse(mx - 6, my - 21, 6, 3.2, -0.4, 0, Math.PI * 2);
  pen.ellipse(mx + 5, my - 22, 6, 3.2, 0.4, 0, Math.PI * 2);
  pen.fill();

  // Sprout body
  const bodyGrad = pen.createRadialGradient(mx - 4, my - 4, 2, mx, my, 16);
  bodyGrad.addColorStop(0, "#fffdf0");
  bodyGrad.addColorStop(1, "#ffe8b6");
  pen.fillStyle = bodyGrad;
  pen.beginPath();
  pen.ellipse(mx, my, 14, 11.5, 0, 0, Math.PI * 2);
  pen.fill();

  // Eyes & smile
  pen.strokeStyle = "#261b54";
  pen.fillStyle = "#261b54";
  pen.lineWidth = 1.8;
  pen.lineCap = "round";
  for (const ex of [mx - 5, mx + 5]) {
    if (resting) {
      pen.beginPath();
      pen.arc(ex, my - 1, 2.4, 0.15 * Math.PI, 0.85 * Math.PI);
      pen.stroke();
    } else {
      pen.beginPath();
      pen.arc(ex, my - 1.5, 1.8, 0, Math.PI * 2);
      pen.fill();
    }
  }
  pen.strokeStyle = "#e0624a";
  pen.lineWidth = 1.6;
  pen.beginPath();
  pen.arc(mx, my + 2.5, 2.6, 0.1 * Math.PI, 0.9 * Math.PI);
  pen.stroke();

  // Foreground silhouettes for depth
  for (let i = 0; i < 8; i++) {
    drawPine(W - i * 32 - 8, H + 12, 34 + (i % 3) * 14);
  }

  pen.restore();
}

function parseLandscapeState(theme, nightOrState, resting, school, dock) {
  if (nightOrState && typeof nightOrState === "object") {
    return {
      theme,
      night: Boolean(nightOrState.night),
      resting: Boolean(nightOrState.resting),
      school: Boolean(nightOrState.school),
      dock: Boolean(nightOrState.dock)
    };
  }
  return {
    theme,
    night: Boolean(nightOrState),
    resting: Boolean(resting),
    school: Boolean(school),
    dock: Boolean(dock)
  };
}

function setLandscapeAnimation(canvas, enabled) {
  const entry = LANDSCAPE_LOOP.get(canvas);
  if (!entry) return;
  entry.animate = Boolean(enabled);
  if (!entry.animate && entry.raf) {
    cancelAnimationFrame(entry.raf);
    entry.raf = 0;
  }
  if (entry.animate && !entry.raf && typeof requestAnimationFrame === "function") {
    let last = 0;
    const tick = now => {
      const current = LANDSCAPE_LOOP.get(canvas);
      if (!current || !current.animate) return;
      if (!document.hidden && now - last >= 42) {
        last = now;
        current.phase += 0.045;
        renderLandscapeFrame(canvas, current.state, current.phase);
      }
      current.raf = requestAnimationFrame(tick);
    };
    entry.raf = requestAnimationFrame(tick);
  }
}

function drawLandscape(canvas, theme, nightOrState, resting, school, dock) {
  if (!canvas) return;
  const state = parseLandscapeState(theme, nightOrState, resting, school, dock);
  const sceneKey = [state.theme, state.night, state.resting, state.school, state.dock].join("-");
  let entry = LANDSCAPE_LOOP.get(canvas);
  if (!entry) {
    entry = {sceneKey: "", state, phase: 0, raf: 0, animate: false};
    LANDSCAPE_LOOP.set(canvas, entry);
  }
  const changed = entry.sceneKey !== sceneKey;
  entry.sceneKey = sceneKey;
  entry.state = state;
  canvas.dataset.scene = sceneKey;
  if (changed || !entry.animate) {
    if (!entry.animate) entry.phase = 0;
    renderLandscapeFrame(canvas, state, entry.phase);
  }
}
