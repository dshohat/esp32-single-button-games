// Space Chickens on the big screen: draws the game in colour from what the kit reports.
// Positions are the kit's own, in its 128 by 64 units.
import { blob, box, clamp, label, noise, shape } from '/draw.js';

const WIDTH = 128;
const HEIGHT = 64;
const MIDDLE = WIDTH / 2;
const TITLE = 0;
const HELP = 1;
const PLAY = 2;
const OVER = 3;
const INTRO = 0;
const CLEARED = 2;
const FOOD = 1;

// One look for each row of the flock, and two for the boss.
const BREEDS = [
  { body: '#ffffff', shade: '#d5dbe6', wing: '#e9edf4' },
  { body: '#ffe27a', shade: '#f0bf3f', wing: '#ffd24d' },
  { body: '#d39a66', shade: '#a96d3d', wing: '#bd8250' },
];
const BOSS_BREED = { body: '#f4f1ff', shade: '#c3badf', wing: '#ddd6f5' };
const HURT_BREED = { body: '#ffb3b3', shade: '#f07c7c', wing: '#ff9c9c' };
const FEATHERS = ['#ffffff', '#f1f4f9', '#ffe9a8'];
const FIRE = ['#fff3b0', '#ffb300', '#ff6d00', '#ff3d3d'];

let game = null;      // the game's fixed facts
let before = null;    // the last report, to notice what has just happened
let lastTime = 0;
let shake = 0;        // seconds of screen shake left
const sparks = [];    // feathers and fire flying about
const notes = [];     // words that float up and fade

function setup(info) {
  game = info;
  before = null;
  sparks.length = 0;
  notes.length = 0;
}

function cellX(col, flockX) {
  return MIDDLE + (col - (game.cols - 1) / 2) * game.cellW + flockX;
}

function cellY(row, flockY) {
  return game.flockTop + row * game.cellH + flockY;
}

// ---------------- Effects ----------------

function burst(x, y, count, colours, speed, life, size) {
  for (let i = 0; i < count; i++) {
    const angle = Math.random() * Math.PI * 2;
    const push = speed * (0.35 + Math.random() * 0.65);
    sparks.push({
      x, y,
      vx: Math.cos(angle) * push,
      vy: Math.sin(angle) * push - speed * 0.25,
      age: 0,
      life: life * (0.6 + Math.random() * 0.4),
      size: size * (0.6 + Math.random() * 0.6),
      spin: (Math.random() - 0.5) * 14,
      colour: colours[i % colours.length],
    });
  }
}

function say(text, x, y, colour) {
  notes.push({ text, x: clamp(x, 16, WIDTH - 16), y, age: 0, colour });
}

// Compares this report with the last one and sets off the matching effects.
function notice(state) {
  const last = before;
  if (last && last.t === state.t) return;
  before = state;
  if (!last || last.st !== PLAY) return;
  if (state.lv < last.lv) {
    burst(last.x, game.shipY, 30, FIRE, 52, 0.8, 1.5);
    shake = 0.4;
  }
  if (state.st !== PLAY) return;
  if (state.wv === last.wv) {
    for (let row = 0; row < game.rows; row++) {
      const gone = last.ch[row] & ~state.ch[row];
      for (let col = 0; col < game.cols; col++) {
        if (gone >> col & 1) burst(cellX(col, last.fx), cellY(row, last.fy), 9, FEATHERS, 34, 0.7, 1.3);
      }
    }
    if (last.boss[2] > 0 && state.boss[2] <= 0) {
      burst(last.boss[0], last.boss[1], 46, FEATHERS, 60, 1.1, 2);
      burst(last.boss[0], last.boss[1], 30, FIRE, 46, 0.8, 1.6);
      shake = 0.45;
    } else if (state.boss[2] < last.boss[2]) {
      burst(last.boss[0] + (Math.random() - 0.5) * 14, last.boss[1] + 5, 2, FEATHERS, 26, 0.5, 1.1);
    }
  }
  if (state.lv > last.lv) say('EXTRA LIFE!', MIDDLE, 30, '#ff8fa3');
  if (state.ms > last.ms) say('+1 MISSILE', state.x, game.shipY - 8, '#ffd54a');
  if (state.pw > last.pw) say('POWER UP!', state.x, game.shipY - 8, '#5ce1ff');
  if (state.bl > last.bl) shake = 0.3;
}

function drawSparks(ctx, dt) {
  for (let i = sparks.length - 1; i >= 0; i--) {
    const spark = sparks[i];
    spark.age += dt;
    if (spark.age >= spark.life) {
      sparks.splice(i, 1);
      continue;
    }
    spark.x += spark.vx * dt;
    spark.y += spark.vy * dt;
    spark.vx *= 1 - 1.6 * dt;
    spark.vy += 26 * dt;
    ctx.globalAlpha = 1 - spark.age / spark.life;
    ctx.fillStyle = spark.colour;
    blob(ctx, spark.x, spark.y, spark.size, spark.size * 0.42, spark.spin * spark.age);
  }
  ctx.globalAlpha = 1;
}

function drawNotes(ctx, dt) {
  for (let i = notes.length - 1; i >= 0; i--) {
    const note = notes[i];
    note.age += dt;
    if (note.age >= 1.2) {
      notes.splice(i, 1);
      continue;
    }
    ctx.globalAlpha = clamp((1.2 - note.age) * 2.5, 0, 1);
    label(ctx, note.text, note.x, note.y - note.age * 9, 4.4, { colour: note.colour, weight: 900 });
  }
  ctx.globalAlpha = 1;
}

// ---------------- Space ----------------

function drawSpace(ctx, time) {
  const sky = ctx.createLinearGradient(0, 0, 0, HEIGHT);
  sky.addColorStop(0, '#070b24');
  sky.addColorStop(0.6, '#161a4a');
  sky.addColorStop(1, '#2b1a55');
  ctx.fillStyle = sky;
  ctx.fillRect(0, 0, WIDTH, HEIGHT);

  for (const [x, y, size, colour] of [[26, 18, 30, '120, 70, 200'], [98, 40, 36, '40, 110, 200']]) {
    const cloud = ctx.createRadialGradient(x, y, 1, x, y, size);
    cloud.addColorStop(0, `rgba(${colour}, 0.28)`);
    cloud.addColorStop(1, `rgba(${colour}, 0)`);
    ctx.fillStyle = cloud;
    blob(ctx, x, y, size);
  }

  // A ringed planet low on the right.
  const planet = ctx.createLinearGradient(100, 44, 116, 60);
  planet.addColorStop(0, '#ffb86b');
  planet.addColorStop(1, '#c0392b');
  ctx.fillStyle = planet;
  blob(ctx, 108, 52, 7.5);
  ctx.strokeStyle = 'rgba(255, 226, 170, 0.75)';
  ctx.lineWidth = 0.9;
  ctx.beginPath();
  ctx.ellipse(108, 52, 12.5, 2.6, -0.35, 0, Math.PI * 2);
  ctx.stroke();

  // Three layers of stars drifting down at different speeds.
  for (let i = 0; i < 90; i++) {
    const layer = i % 3;
    const x = noise(i) * WIDTH;
    const y = (noise(i + 500) * HEIGHT + time * (1.5 + layer * 2.5)) % HEIGHT;
    const twinkle = 0.55 + 0.45 * Math.sin(time * (1 + noise(i + 900) * 3) + i);
    ctx.fillStyle = `rgba(255, 255, 255, ${(0.35 + layer * 0.25) * twinkle})`;
    blob(ctx, x, y, 0.16 + layer * 0.1);
  }
}

// ---------------- Things ----------------
// Each is drawn around (0, 0) at its size in the kit's units.

// `flap` runs from -1 (wings down) to 1 (wings up).
function drawChicken(ctx, breed, flap, blink, angry) {
  ctx.fillStyle = '#ff9d2e';
  shape(ctx, [-1.9, 3.6, -1.2, 2.3, -0.5, 3.6]);
  shape(ctx, [0.5, 3.6, 1.2, 2.3, 1.9, 3.6]);
  for (const side of [-1, 1]) {
    ctx.save();
    ctx.translate(side * 2.4, 0.3);
    ctx.rotate(side * (0.25 - 0.85 * flap));
    ctx.fillStyle = breed.wing;
    blob(ctx, side * 1.5, 0, 2, 1.1);
    ctx.restore();
  }
  ctx.fillStyle = breed.body;
  blob(ctx, 0, 0.4, 3.3, 2.9);
  ctx.fillStyle = breed.shade;
  blob(ctx, 0, 2.1, 2.3, 1);
  ctx.fillStyle = '#e53935';
  blob(ctx, -0.9, -2.5, 0.75);
  blob(ctx, 0, -2.95, 0.85);
  blob(ctx, 0.9, -2.5, 0.75);
  ctx.fillStyle = '#1b1d24';
  if (blink) {
    ctx.fillRect(-1.65, -0.7, 1.1, 0.28);
    ctx.fillRect(0.55, -0.7, 1.1, 0.28);
  } else {
    blob(ctx, -1.1, -0.6, 0.58);
    blob(ctx, 1.1, -0.6, 0.58);
    ctx.fillStyle = '#ffffff';
    blob(ctx, -0.92, -0.8, 0.2);
    blob(ctx, 1.28, -0.8, 0.2);
  }
  if (angry) {
    ctx.fillStyle = '#1b1d24';
    shape(ctx, [-2, -1.75, -0.45, -1.15, -0.45, -0.8, -2, -1.35]);
    shape(ctx, [2, -1.75, 0.45, -1.15, 0.45, -0.8, 2, -1.35]);
  }
  ctx.fillStyle = '#ffb300';
  shape(ctx, [-0.75, 0.05, 0.75, 0.05, 0, 1.1]);
  ctx.fillStyle = '#e53935';
  blob(ctx, 0, 1.5, 0.42, 0.55);
}

// The Mother Hen: a very large chicken with a crown.
function drawBoss(ctx, flap, hurt) {
  ctx.save();
  ctx.scale(2.7, 2.7);
  drawChicken(ctx, hurt ? HURT_BREED : BOSS_BREED, flap, false, true);
  ctx.fillStyle = '#ffd54a';
  shape(ctx, [-1.6, -3.3, -1.6, -4.7, -0.8, -4, 0, -5, 0.8, -4, 1.6, -4.7, 1.6, -3.3]);
  ctx.fillStyle = '#ff5d8f';
  blob(ctx, 0, -3.75, 0.32);
  ctx.restore();
}

function drawShip(ctx, time, tilt) {
  ctx.save();
  ctx.rotate(tilt);
  const flame = 2.2 + noise(Math.floor(time * 30)) * 1.6;
  ctx.fillStyle = '#ff9d2e';
  shape(ctx, [-1.3, 3.1, 1.3, 3.1, 0, 3.1 + flame]);
  ctx.fillStyle = '#fff3b0';
  shape(ctx, [-0.6, 3.1, 0.6, 3.1, 0, 3.1 + flame * 0.6]);
  ctx.fillStyle = '#e53935';
  shape(ctx, [-5.5, 3.3, -1.2, -0.8, -1.2, 3.3]);
  shape(ctx, [5.5, 3.3, 1.2, -0.8, 1.2, 3.3]);
  ctx.fillStyle = '#9d1c18';
  ctx.fillRect(-5.5, 1.2, 0.9, 2.3);
  ctx.fillRect(4.6, 1.2, 0.9, 2.3);
  ctx.fillStyle = '#e6ecf3';
  shape(ctx, [0, -3.8, 1.5, -0.5, 1.7, 3.3, -1.7, 3.3, -1.5, -0.5]);
  ctx.fillStyle = '#aab4c4';
  shape(ctx, [0, -3.8, 1.5, -0.5, 1.7, 3.3, 0, 3.3]);
  ctx.fillStyle = '#35c8ff';
  blob(ctx, 0, -0.5, 0.85, 1.35);
  ctx.fillStyle = 'rgba(255, 255, 255, 0.75)';
  blob(ctx, -0.25, -0.95, 0.25, 0.45);
  ctx.restore();
}

function drawBullet(ctx, x, y) {
  ctx.fillStyle = 'rgba(80, 220, 255, 0.45)';
  box(ctx, x - 0.9, y - 2.4, 1.8, 4.8, 0.9);
  ctx.fillStyle = '#eaffff';
  box(ctx, x - 0.4, y - 1.9, 0.8, 3.8, 0.4);
}

function drawEgg(ctx, x, y, time) {
  ctx.save();
  ctx.translate(x, y);
  ctx.rotate(Math.sin(time * 9 + x) * 0.25);
  ctx.fillStyle = '#fff8ea';
  blob(ctx, 0, 0.2, 1.5, 1.95);
  ctx.fillStyle = 'rgba(190, 160, 120, 0.5)';
  blob(ctx, 0.45, 0.85, 0.85, 1);
  ctx.fillStyle = '#ffffff';
  blob(ctx, -0.45, -0.6, 0.4, 0.6);
  ctx.restore();
}

function drawFood(ctx) {
  ctx.fillStyle = '#f4f0e6';
  box(ctx, -0.45, 0.2, 0.9, 2.6, 0.4);
  blob(ctx, -0.5, 2.9, 0.6);
  blob(ctx, 0.5, 2.9, 0.6);
  ctx.fillStyle = '#b5651d';
  blob(ctx, 0, -0.9, 1.9, 2.2);
  ctx.fillStyle = '#dd9242';
  blob(ctx, -0.5, -1.5, 0.9, 1.1);
}

function drawGift(ctx) {
  const glow = ctx.createRadialGradient(0, 0, 1, 0, 0, 6);
  glow.addColorStop(0, 'rgba(255, 232, 130, 0.6)');
  glow.addColorStop(1, 'rgba(255, 232, 130, 0)');
  ctx.fillStyle = glow;
  blob(ctx, 0, 0, 6);
  ctx.fillStyle = '#e53935';
  box(ctx, -2.4, -1.5, 4.8, 4, 0.5);
  ctx.fillStyle = '#b71c1c';
  box(ctx, -2.7, -2.3, 5.4, 1.4, 0.4);
  ctx.fillStyle = '#ffd54a';
  ctx.fillRect(-0.45, -2.3, 0.9, 4.8);
  blob(ctx, -0.85, -2.85, 0.85, 0.5, 0.5);
  blob(ctx, 0.85, -2.85, 0.85, 0.5, -0.5);
}

function drawHeart(ctx, x, y, size) {
  ctx.beginPath();
  ctx.moveTo(x, y + size * 0.9);
  ctx.bezierCurveTo(x - size * 1.5, y - size * 0.2, x - size * 0.6, y - size * 1.15, x, y - size * 0.35);
  ctx.bezierCurveTo(x + size * 0.6, y - size * 1.15, x + size * 1.5, y - size * 0.2, x, y + size * 0.9);
  ctx.fill();
}

function drawRocket(ctx, x, y) {
  ctx.fillStyle = '#ff5252';
  shape(ctx, [x - 1.5, y + 2.4, x - 0.7, y + 0.6, x - 0.7, y + 2.4]);
  shape(ctx, [x + 1.5, y + 2.4, x + 0.7, y + 0.6, x + 0.7, y + 2.4]);
  shape(ctx, [x - 0.8, y - 1.1, x, y - 2.5, x + 0.8, y - 1.1]);
  ctx.fillStyle = '#e6ecf3';
  ctx.fillRect(x - 0.8, y - 1.1, 1.6, 3.3);
}

// ---------------- The game ----------------

function drawFight(ctx, state, ahead, time) {
  const flockX = state.fx + state.fvx * ahead;
  for (let row = 0; row < game.rows; row++) {
    for (let col = 0; col < game.cols; col++) {
      if (!(state.ch[row] >> col & 1)) continue;
      const seed = row * game.cols + col;
      ctx.save();
      ctx.translate(cellX(col, flockX), cellY(row, state.fy) + Math.sin(time * 3 + seed) * 0.35);
      const blink = (time * 0.9 + noise(seed) * 7) % 3.1 < 0.13;
      drawChicken(ctx, BREEDS[row % BREEDS.length], Math.sin(time * 11 + seed * 1.7), blink, false);
      ctx.restore();
    }
  }
  const [bossX, bossY, bossHp, bossMax, bossVx, bossHurt] = state.boss;
  if (state.bs && bossHp > 0) {
    ctx.save();
    ctx.translate(bossX + bossVx * ahead, bossY);
    drawBoss(ctx, Math.sin(time * 7), bossHurt);
    ctx.restore();
    ctx.fillStyle = 'rgba(6, 10, 22, 0.8)';
    box(ctx, MIDDLE - 23, 9.2, 46, 2.6, 1.3);
    ctx.fillStyle = bossHp > bossMax / 3 ? '#ff5d8f' : '#ff3d3d';
    box(ctx, MIDDLE - 22.4, 9.8, 44.8 * bossHp / bossMax, 1.4, 0.7);
  }

  for (const [x, y] of state.b) drawBullet(ctx, x, y - game.bulletSpeed * ahead);
  for (const [x, y] of state.e) drawEgg(ctx, x, y + state.es * ahead, time);
  for (const [x, y, kind] of state.dr) {
    ctx.save();
    ctx.translate(x, y + game.dropSpeed * ahead);
    if (kind === FOOD) {
      ctx.rotate(time * 3 + x);
      drawFood(ctx);
    } else {
      const pulse = 1 + Math.sin(time * 8) * 0.08;
      ctx.scale(pulse, pulse);
      drawGift(ctx);
    }
    ctx.restore();
  }

  const shipX = clamp(state.x + state.vx * ahead, game.shipMin, game.shipMax);
  if (state.lv > 0) {
    ctx.save();
    ctx.translate(shipX, game.shipY);
    if (state.inv > 0) {
      ctx.strokeStyle = 'rgba(120, 230, 255, 0.7)';
      ctx.lineWidth = 0.5;
      ctx.beginPath();
      ctx.arc(0, 0, 7, 0, Math.PI * 2);
      ctx.stroke();
      ctx.globalAlpha = Math.sin(time * 28) > 0 ? 1 : 0.35;
    }
    drawShip(ctx, time, clamp(state.vx / 450, -0.2, 0.2));
    ctx.restore();
  }

  // A missile going off: a ring racing outwards and a flash.
  if (state.st === PLAY && state.bl > 0) {
    const spread = 1 - state.bl / game.blast;
    ctx.strokeStyle = `rgba(255, 240, 200, ${1 - spread})`;
    ctx.lineWidth = 3 * (1 - spread) + 0.5;
    ctx.beginPath();
    ctx.arc(shipX, game.shipY, spread * 140, 0, Math.PI * 2);
    ctx.stroke();
    ctx.fillStyle = `rgba(255, 255, 255, ${(1 - spread) * (1 - spread) * 0.5})`;
    ctx.fillRect(0, 0, WIDTH, HEIGHT);
  }
}

function drawHud(ctx, state) {
  label(ctx, String(state.sc), 3, 4.8, 5.6, { align: 'left' });
  // How many shots the gun fires at once.
  for (let i = 0; i < game.maxPower; i++) {
    ctx.fillStyle = i < state.pw ? '#5ce1ff' : 'rgba(255, 255, 255, 0.18)';
    box(ctx, 33 + i * 2.6, 2.6, 1.5, 4.2, 0.7);
  }
  // Food caught towards the next missile.
  for (let i = 0; i < game.foodPerMissile - 1; i++) {
    ctx.save();
    ctx.translate(55 + i * 5.2, 4.4);
    ctx.scale(0.72, 0.72);
    ctx.globalAlpha = i < state.fd ? 1 : 0.22;
    drawFood(ctx);
    ctx.restore();
  }
  let x = WIDTH - 4.5;
  ctx.fillStyle = '#ff4d6d';
  for (let i = 0; i < state.lv; i++, x -= 5.6) drawHeart(ctx, x, 4.6, 2.2);
  x -= 1.5;
  for (let i = 0; i < state.ms; i++, x -= 4.6) drawRocket(ctx, x, 4.8);
}

// Words that fade in and out to ask for a press.
function drawPrompt(ctx, text, y, time) {
  ctx.globalAlpha = 0.675 + 0.325 * Math.sin(time * 5);
  label(ctx, text, MIDDLE, y, 5.2);
  ctx.globalAlpha = 1;
}

function drawTitle(ctx, state, time) {
  for (let i = 0; i < 6; i++) {
    ctx.save();
    ctx.translate(14 + i * 20, 7 + Math.sin(time * 2 + i) * 1.5);
    drawChicken(ctx, BREEDS[i % BREEDS.length], Math.sin(time * 11 + i * 1.7), false, false);
    ctx.restore();
  }
  const gold = ctx.createLinearGradient(0, 14, 0, 27);
  gold.addColorStop(0, '#fff176');
  gold.addColorStop(0.55, '#ffb300');
  gold.addColorStop(1, '#ff6d00');
  label(ctx, 'SPACE CHICKENS', MIDDLE, 21, 13, { colour: gold, italic: true, weight: 900, outline: '#1a0f40' });
  if (state.best) label(ctx, 'BEST ' + state.best, MIDDLE, 33.5, 5, { colour: '#ffe14d' });
  drawPrompt(ctx, 'PRESS SPACE TO START', 43, time);
  ctx.save();
  ctx.translate(MIDDLE + Math.sin(time * 0.8) * 34, game.shipY - 2);
  drawShip(ctx, time, Math.cos(time * 0.8) * 0.12);
  ctx.restore();
}

function drawHelp(ctx, time) {
  ctx.fillStyle = 'rgba(6, 9, 28, 0.6)';
  ctx.fillRect(0, 0, WIDTH, HEIGHT);
  label(ctx, 'HOW TO PLAY', MIDDLE, 6.5, 7, { colour: '#ffe14d', italic: true, weight: 900 });
  const lines = [
    [() => { ctx.scale(0.75, 0.75); drawShip(ctx, time, 0); }, '←  →  or the mouse move the ship'],
    [() => { ctx.scale(1.2, 1.2); drawRocket(ctx, 0, 0); }, 'SPACE or a click launches a missile'],
    [() => { ctx.translate(-3, 0); drawFood(ctx); ctx.translate(6.5, 0.4); ctx.scale(0.75, 0.75); drawGift(ctx); },
      'Catch the food and the gifts'],
    [() => { ctx.scale(1.3, 1.3); drawEgg(ctx, 0, 0, time); }, 'Dodge the eggs'],
  ];
  lines.forEach(([picture, text], i) => {
    const y = 16.5 + i * 8.6;
    ctx.save();
    ctx.translate(26, y);
    picture();
    ctx.restore();
    label(ctx, text, 36, y, 4.6, { align: 'left', weight: 700 });
  });
  label(ctx, 'On the kit: a tap turns the ship round, holding the button launches a missile', MIDDLE, 50.5, 2.9,
        { colour: '#aab6d6', weight: 600 });
  drawPrompt(ctx, 'PRESS SPACE TO START', 58, time);
}

function drawOver(ctx, state, time) {
  ctx.fillStyle = 'rgba(6, 9, 28, 0.72)';
  ctx.fillRect(0, 0, WIDTH, HEIGHT);
  label(ctx, 'GAME OVER', MIDDLE, 14, 14, { colour: '#ff6b6b', italic: true, weight: 900 });
  label(ctx, 'SCORE ' + state.sc, MIDDLE, 30, 8);
  if (state.nb) {
    label(ctx, 'NEW BEST!', MIDDLE, 40, 5.6, { colour: Math.sin(time * 8) > 0 ? '#ffe14d' : '#ff9f1c' });
  } else if (state.best) {
    label(ctx, 'BEST ' + state.best, MIDDLE, 40, 5, { colour: '#b9c6d8' });
  }
  if (state.in > 1200) drawPrompt(ctx, 'PRESS SPACE TO PLAY AGAIN', 53, time);
}

function draw(ctx, state, ahead, screen) {
  const time = screen.time;
  const dt = clamp(time - lastTime, 0, 0.1);
  lastTime = time;
  notice(state);
  drawSpace(ctx, time);
  if (state.st === TITLE) {
    drawTitle(ctx, state, time);
    return;
  }
  if (state.st === HELP) {
    drawHelp(ctx, time);
    return;
  }

  ctx.save();
  if (shake > 0) {
    shake -= dt;
    ctx.translate((Math.random() - 0.5) * 2.4, (Math.random() - 0.5) * 2.4);
  }
  drawFight(ctx, state, state.st === PLAY ? ahead : 0, time);
  drawSparks(ctx, dt);
  ctx.restore();
  drawHud(ctx, state);
  drawNotes(ctx, dt);

  if (state.st === OVER) {
    drawOver(ctx, state, time);
  } else if (state.ph === INTRO) {
    ctx.globalAlpha = clamp(state.pt * 4, 0, 1);
    label(ctx, state.bs ? 'MOTHER HEN!' : 'WAVE ' + state.wv, MIDDLE, 40, 10,
          { colour: state.bs ? '#ff6b6b' : '#ffe14d', italic: true, weight: 900 });
    ctx.globalAlpha = 1;
  } else if (state.ph === CLEARED) {
    label(ctx, state.bs ? 'MOTHER HEN DEFEATED!' : 'WAVE CLEARED!', MIDDLE, 36, 8,
          { colour: '#7dff6b', italic: true, weight: 900 });
  }
}

export default {
  version: 1,
  hints: '← → or the mouse move the ship · Space or a click launches a missile',
  setup,
  draw,
};
