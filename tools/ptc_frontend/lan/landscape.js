// Fixed pixel grid and seed keep the scenery stable across dashboard refreshes.
function drawLandscape(canvas, theme, night, resting, school) {
  const scene = [theme, night, resting, school].join("-");
  if (canvas.dataset.scene === scene) return;
  const pen = canvas.getContext("2d");
  if (!pen) return;
  canvas.dataset.scene = scene;
  const {width, height} = canvas;
  const palettes = {
    slate: ["#5585ff", "#94ccff", "#ffd699", "#4364bb"],
    paper: ["#ed766a", "#ffbe87", "#ffedbd", "#a85d72"],
    teal: ["#289aab", "#7ce5ce", "#fbf8ac", "#246865"],
    dusk: ["#8244dc", "#e09cda", "#ffac92", "#74379e"]
  };
  const colors = palettes[theme];
  const sky = pen.createLinearGradient(0, 0, 0, 80);
  sky.addColorStop(0, night ? "#11153e" : colors[0]);
  sky.addColorStop(.55, night ? colors[3] : colors[1]);
  sky.addColorStop(1, night ? "#c382c8" : colors[2]);
  function rect(x, y, w, h, ink) {
    pen.fillStyle = ink;
    pen.fillRect(Math.round(x), Math.round(y), Math.ceil(w), Math.ceil(h));
  }
  let seed = 23;
  function random() {
    seed = seed * 16807 % 2147483647;
    return seed / 2147483647;
  }
  rect(0, 0, width, height, sky);
  if (night) {
    for (let i = 0; i < 60; ++i) rect(random() * width, random() * 50, 1, 1, "#ffefac");
  }
  for (let y = -10; y <= 10; ++y) {
    const radius = Math.round(Math.sqrt(100 - y * y));
    rect(170 - radius, 23 + y, radius * 2, 1, night ? "#fff5d6" : "#ffed91");
    if (night && Math.abs(y + 2) <= 8) {
      const cut = Math.round(Math.sqrt(64 - (y + 2) ** 2));
      rect(174 - cut, 23 + y, cut * 2, 1, sky);
    }
  }
  for (const [x, y] of [[113, 19], [185, 29], [89, 33], [138, 10]]) {
    const cloud = night ? "#9482ca" : "#fff6e4";
    rect(x, y, 19, 2, cloud);
    rect(x + 3, y - 2, 12, 2, cloud);
    rect(x + 6, y - 4, 6, 2, cloud);
    rect(x - 3, y + 3, 13, 1, cloud);
  }
  const mountains = night ? ["#7361ad", "#494096", "#292f72"] : ["#988fe0", colors[3], "#328985"];
  mountains.forEach((ink, layer) => {
    for (let x = 0; x < width; ++x) {
      const distance = width - x + layer * 24;
      const y = 43 + layer * 11 + 10 * Math.sin(distance * .077) + 5 * Math.cos(distance * .156) + random() * 1.8;
      rect(x, y, 1, 82 - y, ink);
      if (!layer && y < 36) rect(x, y, 1, (36 - y) * .58, "#f3e7fe");
    }
  });
  rect(0, 77, width, 30, night ? "#464491" : "#5abce1");
  for (let i = 0; i < 78; ++i) {
    rect(random() * width, 77 + random() * 25, random() * 8 + 1, 1, night ? "#8073c7" : "#a5e9f7");
  }
  const forest = night ? "#172657" : "#165761";
  function pine(x, y, size) {
    rect(x - 1, y - size, 2, size, "#482f56");
    for (let level = 0; level < 3; level++) {
      for (let k = 0; k < size * .42; k++) {
        const half = Math.floor((k + level) * .55);
        const top = y - size + level * size * .22 + k;
        rect(x - half, top, half * 2 + 1, 1, forest);
        rect(x - half, top, half, 1, night ? "#295086" : "#238583");
      }
    }
  }
  for (let x = 0; x < 93; x++) {
    const y = 66 + Math.floor(x * .12 + 1.5 * Math.sin(x * .19));
    rect(width - x, y, 1, 5, forest);
    rect(width - x, y - 2, 1, 3, night ? "#34827e" : "#97da69");
  }
  for (const [x, size] of [[121, 12], [128, 27], [138, 17], [183, 22], [199, 32], [206, 21]]) {
    pine(x, 74 - (x - 120) / 10, size);
  }
  rect(145, 54, 24, 16, "#693c62");
  rect(146, 54, 15, 15, night ? "#bb6177" : "#ffbd6a");
  rect(163, 42, 3, 10, "#683958");
  for (let i = 0; i < 12; i++) {
    rect(152 - i, 43 + i, 13 + 2 * i, 2, "#8e3358");
    rect(153 - i, 43 + i, 11 + 2 * i, 1, school ? "#4758dd" : "#ff6e52");
    rect(152 - i, 44 + i, i * 2 + 1, 1, "#ffce87");
  }
  rect(151, 59, 5, 11, "#633756");
  rect(163, 58, 4, 5, "#ffe986");
  rect(147, 58, 3, 4, "#fff5a5");
  rect(142, 69, 30, 2, forest);

  // A little sprout on the shore closes its eyes during a break.
  rect(174, 55, 1, 5, forest);
  rect(170, 54, 4, 2, "#aeff79");
  rect(175, 53, 4, 2, "#aeff79");
  rect(170, 58, 10, 9, "#fff5cf");
  rect(169, 60, 12, 6, "#fff5cf");
  for (const x of [172, 177]) rect(x, 61, resting ? 2 : 1, resting ? 1 : 2, "#241a54");
  rect(174, 64, 2, 1, "#dc573f");
  for (let i = 0; i < 10; i++) pine(width - i * 10, 114, 13 + random() * 14);
}
