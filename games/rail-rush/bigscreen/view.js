// RAIL RUSH on the big screen: vibrant 3-lane 3D Subway Surfers-style runner
// with sunlit city skyline, graffiti yard walls, trains, ramps, coins,
// Paint Jetpack, Coin Magnet, and Hoverboard!
import { blob, box, clamp, label, noise, shape } from '/draw.js';

const WIDTH = 128;
const HEIGHT = 64;
const MIDDLE = WIDTH / 2;

const TITLE = 0;
const HELP = 1;
const RUN = 2;
const GAME_OVER = 3;

const OBJ_TRAIN = 0;
const OBJ_RAMP_TRAIN = 1;
const OBJ_LOW_BARRIER = 2;
const OBJ_HIGH_BARRIER = 3;
const OBJ_COIN = 4;
const OBJ_MAGNET = 5;
const OBJ_JETPACK = 6;
const OBJ_BOARD = 7;

const TRAIN_PAINTS = [
  { body: '#2563eb', roof: '#93c5fd', stripe: '#facc15', dark: '#1e3a8a' },
  { body: '#dc2626', roof: '#fca5a5', stripe: '#fef08a', dark: '#7f1d1d' },
  { body: '#16a34a', roof: '#86efac', stripe: '#ffffff', dark: '#14532d' },
];

let game = { horizon: 18, rows: 46, power: 0.78, far: 18.0 };

function setup(info) {
  game = info || game;
}

function project(laneX, zAhead, elev = 0) {
  const z = Math.max(0.35, zAhead + 1.0);
  const scale = Math.pow(z, -game.power);
  return {
    x: MIDDLE + laneX * 36 * scale,
    y: game.horizon + game.rows * scale - elev * 20 * scale,
    scale,
  };
}

// ---------------- Sunny City & 3-Lane Railway Yard ----------------

function drawBackdrop(ctx, dist, time) {
  const h = game.horizon;
  // Bright blue sky + warm horizon
  const sky = ctx.createLinearGradient(0, 0, 0, h + 3);
  sky.addColorStop(0, '#0284c7');
  sky.addColorStop(0.6, '#38bdf8');
  sky.addColorStop(1, '#bae6fd');
  ctx.fillStyle = sky;
  ctx.fillRect(0, 0, WIDTH, h + 3);

  // Fluffy clouds
  ctx.fillStyle = 'rgba(255, 255, 255, 0.85)';
  for (let i = 0; i < 4; i++) {
    const cx = ((i * 36 + time * 1.2 + noise(i) * 14) % 150) - 12;
    const cy = 4 + noise(i + 10) * 5;
    blob(ctx, cx, cy, 6.5, 2.0);
    blob(ctx, cx - 3, cy - 1.2, 3.2, 1.8);
    blob(ctx, cx + 3, cy - 1.0, 3.6, 1.9);
  }

  // City skyline buildings along the horizon!
  for (let i = 0; i < 18; i++) {
    const bx = i * 7.4 - 1;
    const bh = 4 + noise(i + 77) * 9.5;
    ctx.fillStyle = i % 2 ? '#475569' : '#64748b';
    ctx.fillRect(bx, h - bh, 6.6, bh + 1);
    ctx.fillStyle = 'rgba(254, 240, 138, 0.55)';
    for (let wy = h - bh + 1.5; wy < h - 1; wy += 2.2) {
      if (noise(i * 19 + wy) > 0.45) ctx.fillRect(bx + 1.4, wy, 1.2, 1.0);
      if (noise(i * 23 + wy) > 0.45) ctx.fillRect(bx + 4.0, wy, 1.2, 1.0);
    }
  }

  // Gravel railway bed & graffiti brick side walls!
  const bed = ctx.createLinearGradient(0, h, 0, HEIGHT);
  bed.addColorStop(0, '#64748b');
  bed.addColorStop(1, '#334155');
  ctx.fillStyle = bed;
  ctx.fillRect(0, h, WIDTH, HEIGHT - h);

  // Side walls receding toward horizon
  for (const side of [-1, 1]) {
    const nearBot = project(side * 1.65, -0.1, 0);
    const farBot = project(side * 1.65, game.far, 0);
    const farTop = project(side * 1.65, game.far, 1.4);
    ctx.fillStyle = side < 0 ? '#9a3412' : '#7c2d12';
    shape(ctx, [
      side < 0 ? 0 : WIDTH, HEIGHT,
      nearBot.x, nearBot.y,
      farBot.x, farBot.y,
      farTop.x, farTop.y,
      side < 0 ? 0 : WIDTH, h - 6,
    ]);
  }

  // 3 parallel gravel track strips
  for (const ln of [-1, 0, 1]) {
    const fl = project(ln - 0.44, game.far, 0);
    const fr = project(ln + 0.44, game.far, 0);
    const nl = project(ln - 0.44, -0.15, 0);
    const nr = project(ln + 0.44, -0.15, 0);
    ctx.fillStyle = ln === 0 ? '#475569' : '#3f4959';
    shape(ctx, [fl.x, fl.y, fr.x, fr.y, nr.x, nr.y, nl.x, nl.y]);
  }

  // Rushing wooden railway sleepers!
  const tieGap = 0.85;
  const off = ((dist % tieGap) + tieGap) % tieGap;
  for (let z = tieGap - off; z < game.far; z += tieGap) {
    const p = project(0, z, 0);
    const hTie = Math.max(0.35, 1.15 * p.scale);
    ctx.fillStyle = '#78350f';
    for (const ln of [-1, 0, 1]) {
      const l = project(ln - 0.38, z, 0);
      const r = project(ln + 0.38, z, 0);
      ctx.fillRect(l.x, l.y - hTie / 2, r.x - l.x, hTie);
    }
  }

  // Gleaming steel rails for all 3 lanes!
  ctx.strokeStyle = '#cbd5e1';
  for (const ln of [-1, 0, 1]) {
    for (const rail of [-0.28, 0.28]) {
      const f = project(ln + rail, game.far, 0);
      const n = project(ln + rail, -0.15, 0);
      ctx.lineWidth = 0.65;
      ctx.beginPath();
      ctx.moveTo(f.x, f.y);
      ctx.lineTo(n.x, n.y);
      ctx.stroke();
    }
  }

  // Overhead steel catenary arches rushing past!
  const archGap = 8.0;
  const aOff = ((dist % archGap) + archGap) % archGap;
  for (let z = archGap - aOff; z < game.far; z += archGap) {
    const pl = project(-1.55, z, 0);
    const pr = project(1.55, z, 0);
    const tl = project(-1.55, z, 1.9);
    const tr = project(1.55, z, 1.9);
    ctx.strokeStyle = 'rgba(30, 41, 59, 0.72)';
    ctx.lineWidth = Math.max(0.4, 1.8 * pl.scale);
    ctx.beginPath();
    ctx.moveTo(pl.x, pl.y); ctx.lineTo(tl.x, tl.y);
    ctx.lineTo(tr.x, tr.y); ctx.lineTo(pr.x, pr.y);
    ctx.stroke();
  }
}

// ---------------- 3D Trains, Barriers, Coins, Power-ups & Runner ----------------

function drawTrain(ctx, o, time) {
  const [kind, lx, ah, len, , colIdx, moving] = o;
  const paint = TRAIN_PAINTS[colIdx % TRAIN_PAINTS.length];
  const zNear = Math.max(-0.25, ah);
  const zFar = Math.min(game.far + 0.5, ah + len);
  if (zFar <= zNear) return;

  const fl = project(lx - 0.42, zFar, 0);
  const fr = project(lx + 0.42, zFar, 0);
  const ftl = project(lx - 0.42, zFar, 1.0);
  const ftr = project(lx + 0.42, zFar, 1.0);

  const nl = project(lx - 0.42, zNear, 0);
  const nr = project(lx + 0.42, zNear, 0);
  const ntl = project(lx - 0.42, zNear, 1.0);
  const ntr = project(lx + 0.42, zNear, 1.0);

  // Side walls of the train car
  ctx.fillStyle = paint.dark;
  shape(ctx, [fl.x, fl.y, ftl.x, ftl.y, ntl.x, ntl.y, nl.x, nl.y]);
  shape(ctx, [fr.x, fr.y, ftr.x, ftr.y, ntr.x, ntr.y, nr.x, nr.y]);

  // Roof of the train car (flat surfable top!)
  ctx.fillStyle = paint.roof;
  shape(ctx, [ftl.x, ftl.y, ftr.x, ftr.y, ntr.x, ntr.y, ntl.x, ntl.y]);
  ctx.strokeStyle = 'rgba(15, 23, 42, 0.35)';
  ctx.lineWidth = 0.4;
  ctx.stroke();

  if (kind === OBJ_RAMP_TRAIN) {
    // Yellow striped boarding ramp sloping from ground up to roof!
    const zRampTop = Math.min(zFar, zNear + 1.5);
    const rtl = project(lx - 0.42, zRampTop, 1.0);
    const rtr = project(lx + 0.42, zRampTop, 1.0);
    ctx.fillStyle = '#facc15';
    shape(ctx, [nl.x, nl.y, nr.x, nr.y, rtr.x, rtr.y, rtl.x, rtl.y]);
    ctx.fillStyle = '#1e293b';
    const midL = [(nl.x + rtl.x) * 0.5, (nl.y + rtl.y) * 0.5];
    const midR = [(nr.x + rtr.x) * 0.5, (nr.y + rtr.y) * 0.5];
    ctx.strokeStyle = '#1e293b';
    ctx.lineWidth = Math.max(0.4, 1.2 * nl.scale);
    ctx.beginPath();
    ctx.moveTo(midL[0], midL[1]); ctx.lineTo(midR[0], midR[1]);
    ctx.stroke();
    return;
  }

  // Front face of the train car
  if (ah > -0.2) {
    const w = nr.x - nl.x;
    const h = nl.y - ntl.y;
    ctx.fillStyle = paint.body;
    box(ctx, nl.x, ntl.y, w, h, Math.max(0.6, 2.0 * nl.scale));
    // Dark windshield
    ctx.fillStyle = '#0f172a';
    box(ctx, nl.x + w * 0.12, ntl.y + h * 0.14, w * 0.76, h * 0.34, Math.max(0.4, 1.0 * nl.scale));
    // Accent stripe
    ctx.fillStyle = paint.stripe;
    ctx.fillRect(nl.x + w * 0.04, ntl.y + h * 0.56, w * 0.92, h * 0.14);
    // Headlights (blazing yellow on oncoming trains!)
    const lightCol = moving ? (Math.sin(time * 24) > 0 ? '#ffffff' : '#fde047') : '#94a3b8';
    ctx.fillStyle = lightCol;
    blob(ctx, nl.x + w * 0.22, ntl.y + h * 0.78, Math.max(0.7, 2.2 * nl.scale));
    blob(ctx, nl.x + w * 0.78, ntl.y + h * 0.78, Math.max(0.7, 2.2 * nl.scale));
  }
}

function drawObj(ctx, o, time) {
  const [kind, lx, ah, , elev] = o;
  if (kind === OBJ_TRAIN || kind === OBJ_RAMP_TRAIN) {
    drawTrain(ctx, o, time);
    return;
  }
  const p = project(lx, ah, elev);
  const s = p.scale;
  ctx.save();
  ctx.translate(p.x, p.y);

  if (kind === OBJ_LOW_BARRIER) {
    const w = 28 * s;
    const h = 8.5 * s;
    ctx.fillStyle = '#dc2626';
    box(ctx, -w / 2, -h, w, h * 0.62, 1.0 * s);
    ctx.fillStyle = '#ffffff';
    for (let i = -2; i <= 1; i += 2) ctx.fillRect(i * w * 0.22, -h, w * 0.22, h * 0.62);
    ctx.fillStyle = '#334155';
    ctx.fillRect(-w * 0.42, -h * 0.38, w * 0.12, h * 0.38);
    ctx.fillRect(w * 0.30, -h * 0.38, w * 0.12, h * 0.38);
  } else if (kind === OBJ_HIGH_BARRIER) {
    const w = 29 * s;
    const postH = 22 * s;
    ctx.fillStyle = '#475569';
    ctx.fillRect(-w / 2, -postH, 2.4 * s, postH);
    ctx.fillRect(w / 2 - 2.4 * s, -postH, 2.4 * s, postH);
    ctx.fillStyle = '#ef4444';
    box(ctx, -w / 2 - 1 * s, -postH, w + 2 * s, 6.5 * s, 1.0 * s);
    ctx.fillStyle = '#fef08a';
    for (let i = -2; i <= 2; i += 2) ctx.fillRect(i * w * 0.18 - w * 0.08, -postH + 1 * s, w * 0.16, 4.5 * s);
  } else if (kind === OBJ_COIN) {
    const spin = 0.35 + 0.65 * Math.abs(Math.cos(time * 7 + ah));
    const r = 4.2 * s;
    ctx.fillStyle = '#d97706';
    blob(ctx, 0, -5.5 * s, r * spin + 0.4 * s, r);
    ctx.fillStyle = '#fde047';
    blob(ctx, 0, -5.5 * s, r * spin, r * 0.88);
    ctx.fillStyle = '#fef9c3';
    blob(ctx, -0.5 * s * spin, -6.2 * s, r * 0.35 * spin, r * 0.45);
  } else {
    // Glowing floating Power-up (Magnet, Jetpack, or Hoverboard!)
    const bob = Math.sin(time * 7 + ah) * 2.2 * s;
    const col = kind === OBJ_MAGNET ? '#38bdf8' : kind === OBJ_JETPACK ? '#f97316' : '#a855f7';
    const glow = ctx.createRadialGradient(0, -8 * s + bob, 0.5 * s, 0, -8 * s + bob, 11 * s);
    glow.addColorStop(0, '#ffffff');
    glow.addColorStop(0.45, col);
    glow.addColorStop(1, 'rgba(0,0,0,0)');
    ctx.fillStyle = glow;
    blob(ctx, 0, -8 * s + bob, 11 * s);
    ctx.fillStyle = col;
    box(ctx, -5.5 * s, -13 * s + bob, 11 * s, 10 * s, 2.2 * s);
    const letter = kind === OBJ_MAGNET ? 'M' : kind === OBJ_JETPACK ? 'J' : 'B';
    label(ctx, letter, 0, -7.8 * s + bob, Math.max(2, 6.2 * s), { colour: '#ffffff', outline: 'none', weight: 900 });
  }
  ctx.restore();
}

function drawRunner(ctx, state, time) {
  const ground = project(state.x, 0, Math.min(state.y, 1.0));
  const p = project(state.x, 0, state.y);

  // Ground shadow directly beneath runner
  ctx.fillStyle = 'rgba(0, 0, 0, 0.38)';
  blob(ctx, ground.x, ground.y - 0.5, 6.5 * clamp(1 - (state.y - Math.min(state.y, 1.0)) * 0.3, 0.35, 1), 1.7);

  ctx.save();
  ctx.translate(p.x, p.y);
  if (state.sf > 0 && Math.sin(time * 28) > 0) ctx.globalAlpha = 0.45;

  // Hoverboard under feet!
  if (state.bd > 0) {
    const glow = ctx.createRadialGradient(0, -1, 1, 0, -1, 11);
    glow.addColorStop(0, 'rgba(192, 132, 252, 0.85)');
    glow.addColorStop(1, 'rgba(168, 85, 247, 0)');
    ctx.fillStyle = glow;
    blob(ctx, 0, -1, 11, 3.5);
    ctx.fillStyle = '#a855f7';
    box(ctx, -8.5, -2.6, 17, 2.8, 1.4);
    ctx.fillStyle = '#38bdf8';
    box(ctx, -6.5, -2.1, 13, 1.2, 0.6);
  }

  // Paint Jetpack rainbow exhaust!
  if (state.jp > 0) {
    const colours = ['#ef4444', '#facc15', '#22c55e', '#38bdf8', '#a855f7'];
    for (let i = 0; i < 5; i++) {
      ctx.fillStyle = colours[i];
      const puff = 3 + Math.sin(time * 25 + i) * 1.4;
      blob(ctx, -3.2 + (i - 2) * 0.4, -2 + i * 2.4, puff * 0.7);
      blob(ctx, 3.2 + (i - 2) * 0.4, -2 + i * 2.4, puff * 0.7);
    }
  }

  // Magnet aura rings!
  if (state.mg > 0) {
    ctx.strokeStyle = 'rgba(56, 189, 248, 0.8)';
    ctx.lineWidth = 0.6;
    ctx.beginPath();
    ctx.arc(0, -9, 10 + (time * 16) % 5, 0, Math.PI * 2);
    ctx.stroke();
  }

  const stride = Math.sin(time * 18);
  const rolling = state.rl > 0;
  if (rolling) {
    // Tucked rolling skater ball!
    ctx.fillStyle = '#ef4444';
    blob(ctx, 0, -5.2, 5.4);
    ctx.fillStyle = '#facc15';
    blob(ctx, 0, -5.2, 3.0);
  } else {
    // Pumping sneakers & jeans
    ctx.fillStyle = '#1e3a8a';
    box(ctx, -3.8, -6.5 + stride * 1.4, 3.1, 6.2, 1.0);
    box(ctx, 0.7, -6.5 - stride * 1.4, 3.1, 6.2, 1.0);
    ctx.fillStyle = '#f8fafc';
    box(ctx, -4.1, -1.6 + stride * 1.4, 3.6, 1.9, 0.7);
    box(ctx, 0.5, -1.6 - stride * 1.4, 3.6, 1.9, 0.7);
    // Red hoodie jacket
    ctx.fillStyle = '#ef4444';
    box(ctx, -4.8, -13.5, 9.6, 7.8, 2.0);
    // Jetpack canister on back
    if (state.jp > 0) {
      ctx.fillStyle = '#f97316';
      box(ctx, -4.4, -12.5, 3.2, 6.5, 1.0);
      box(ctx, 1.2, -12.5, 3.2, 6.5, 1.0);
    } else {
      // Backpack
      ctx.fillStyle = '#f59e0b';
      box(ctx, -3.2, -12.2, 6.4, 5.4, 1.4);
    }
    // Head & backwards graffiti cap!
    ctx.fillStyle = '#f1c27d';
    blob(ctx, 0, -16.2, 3.2);
    ctx.fillStyle = '#2563eb';
    blob(ctx, 0, -17.0, 3.4, 2.2);
    box(ctx, -1.8, -16.6, 5.6, 1.2, 0.6);
  }
  ctx.restore();
}

// ---------------- HUD & Screens ----------------

function drawHud(ctx, state, time) {
  label(ctx, String(state.sc), WIDTH - 3, 4.8, 5.8, { align: 'right', colour: '#ffffff', italic: true, weight: 900 });
  // Gold coin icon + count
  ctx.fillStyle = '#fde047';
  blob(ctx, 5.5, 4.8, 2.3);
  ctx.fillStyle = '#f59e0b';
  blob(ctx, 5.5, 4.8, 1.4);
  label(ctx, String(state.cn), 9.5, 4.9, 4.6, { align: 'left', colour: '#fde047', weight: 900 });

  // Active power-up timers stacked cleanly at top-left!
  let py = 10.2;
  const powers = [
    [state.jp, 6.0, 'JETPACK', '#f97316'],
    [state.mg, 8.0, 'MAGNET', '#38bdf8'],
    [state.bd, 10.0, 'HOVERBOARD', '#a855f7'],
  ];
  for (const [left, maxT, name, col] of powers) {
    if (left <= 0) continue;
    ctx.fillStyle = 'rgba(10, 14, 30, 0.85)';
    box(ctx, 2.6, py, 28, 4.6, 1.2);
    ctx.fillStyle = col;
    box(ctx, 3.2, py + 2.8, 26.8 * clamp(left / maxT, 0, 1), 1.2, 0.5);
    label(ctx, name, 4.0, py + 1.5, 2.0, { align: 'left', colour: col, outline: 'none', weight: 900 });
    py += 5.4;
  }

  if (state.bf > 0 && state.bn) {
    label(ctx, state.bn, MIDDLE, 25, 9.5 + Math.sin(time * 12) * 0.4,
          { colour: '#fde047', italic: true, weight: 900 });
  }
  if (state.fl > 0) {
    ctx.fillStyle = `rgba(192, 132, 252, ${clamp(state.fl * 2, 0, 0.45)})`;
    ctx.fillRect(0, 0, WIDTH, HEIGHT);
  }
}

function promptText(ctx, text, y, size, time) {
  ctx.globalAlpha = 0.65 + 0.35 * Math.sin(time * 5);
  label(ctx, text, MIDDLE, y, size);
  ctx.globalAlpha = 1;
}

function drawTitle(ctx, state, time) {
  drawBackdrop(ctx, state.d || 0, time);
  const dusk = ctx.createLinearGradient(0, 0, 0, 28);
  dusk.addColorStop(0, 'rgba(10, 14, 36, 0.80)');
  dusk.addColorStop(1, 'rgba(10, 14, 36, 0)');
  ctx.fillStyle = dusk;
  ctx.fillRect(0, 0, WIDTH, 28);

  const grad = ctx.createLinearGradient(0, 4, 0, 20);
  grad.addColorStop(0, '#fef08a');
  grad.addColorStop(0.5, '#f97316');
  grad.addColorStop(1, '#ef4444');
  label(ctx, 'RAIL RUSH', MIDDLE, 12, 15.5, { colour: grad, italic: true, weight: 900, outline: '#1e1b4b' });
  label(ctx, '3-LANE SUBWAY RUNNER', MIDDLE, 23.2, 3.8, { colour: '#bae6fd', weight: 800 });
  if (state.bs > 0) label(ctx, `BEST SCORE  ${state.bs}`, MIDDLE, 31.5, 4.2, { colour: '#fde047', weight: 900 });
  promptText(ctx, 'PRESS BUTTON OR SPACE TO RUN!', 54.5, 4.6, time);
}

function drawHelp(ctx, time) {
  ctx.fillStyle = '#0f172a';
  ctx.fillRect(0, 0, WIDTH, HEIGHT);
  label(ctx, 'HOW TO PLAY', MIDDLE, 7.0, 6.8, { colour: '#fde047', italic: true, weight: 900 });
  const rows = [
    ['ONE BUTTON (Kit / Space / Click)', 'Tap = switch lane · Hold = JUMP onto trains!', '#38bdf8'],
    ['KEYBOARD (Big Screen)', '← → switch lane · W = Jump · S = Roll / Fast-drop', '#4ade80'],
    ['SURF TRAINS & RAMPS', 'Ride yellow ramps onto train roofs for coin trails!', '#facc15'],
    ['POWER-UPS', 'Jetpack (fly!) · Magnet (all coins!) · Hoverboard (shield!)', '#c084fc'],
  ];
  rows.forEach(([title, desc, col], i) => {
    const y = 17.5 + i * 9.5;
    ctx.fillStyle = 'rgba(255, 255, 255, 0.06)';
    box(ctx, 8, y - 4.0, 112, 8.0, 1.8);
    label(ctx, title, 12, y - 1.4, 3.1, { align: 'left', colour: col, weight: 900 });
    label(ctx, desc, 12, y + 1.8, 2.45, { align: 'left', colour: '#e2e8f0', weight: 600 });
  });
  promptText(ctx, 'PRESS BUTTON OR SPACE TO RUN', 58.6, 4.3, time);
}

function drawGameOver(ctx, state, time) {
  drawBackdrop(ctx, state.d || 0, time);
  ctx.fillStyle = 'rgba(15, 23, 42, 0.84)';
  ctx.fillRect(0, 0, WIDTH, HEIGHT);
  label(ctx, 'BUSTED!', MIDDLE, 13.5, 14.0, { colour: '#ef4444', italic: true, weight: 900 });
  label(ctx, `SCORE   ${state.sc}`, MIDDLE, 28.5, 6.2, { colour: '#ffffff', weight: 900 });
  label(ctx, `COINS   ${state.cn}`, MIDDLE, 37.0, 4.8, { colour: '#fde047', weight: 800 });
  if (state.nb) label(ctx, 'NEW HIGH SCORE!', MIDDLE, 45.2, 4.8, { colour: '#4ade80', weight: 900 });
  else if (state.bs > 0) label(ctx, `BEST   ${state.bs}`, MIDDLE, 45.2, 4.0, { colour: '#cbd5e1', weight: 700 });
  if (state.in > 900) promptText(ctx, 'PRESS BUTTON OR SPACE TO RUN AGAIN', 56.5, 4.2, time);
}

function draw(ctx, state, ahead, screen) {
  const time = screen.time;
  if (state.st === TITLE) {
    drawTitle(ctx, state, time);
    return;
  }
  if (state.st === HELP) {
    drawHelp(ctx, time);
    return;
  }
  if (state.st === GAME_OVER) {
    drawGameOver(ctx, state, time);
    return;
  }

  drawBackdrop(ctx, state.d || 0, time);
  const objs = (state.o || []).slice().sort((a, b) => b[2] - a[2]);
  let drawnRunner = false;
  for (const o of objs) {
    if (!drawnRunner && o[2] < 0) {
      drawRunner(ctx, state, time);
      drawnRunner = true;
    }
    drawObj(ctx, o, time);
  }
  if (!drawnRunner) drawRunner(ctx, state, time);
  drawHud(ctx, state, time);
}

export default {
  version: 1,
  hints: '← → switch lane · W jump · S roll/drop · One-button (kit / Space): tap lane, hold jump · F: full screen',
  setup,
  draw,
};
