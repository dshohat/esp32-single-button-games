// Dojo Duel on the big screen: draws the fight in colour from what the kit reports.
// The kit sends each fighter as eleven points; here they get bodies.
import { blob, box, clamp, label, noise, shape } from '/draw.js';

const WIDTH = 128;
const HEIGHT = 64;
const MIDDLE = WIDTH / 2;
const TITLE = 0;
const HELP = 1;
const FIGHT = 3;
const MATCH_END = 5;
// What a fighter is doing.
const HURT = 4;
const SPECIAL = 5;
const DOWN = 6;
const UPPERCUT = 10;
const DASH = 11;
// The kinds of blow.
const KICKED = 2;
const BLASTED = 3;
const BLOCKED = 4;
const UPPERED = 5;
const COUNTERED = 6;
const DASHED = 7;
const STORMED = 8;
// Ability badge colours (Uppercut, Counter, Drain, Fury, Mega Blast, Phoenix, Sky Storm).
const ABILITY_COLOURS = ['#ff7849', '#38bdf8', '#4ade80', '#facc15', '#c084fc', '#fb923c', '#67e8f9'];
const AB_FURY = 1 << 3;
// The points of a fighter, in the order the kit sends them. F is the arm and the
// leg nearer the rival, B the ones behind.
const HEAD = 0;
const NECK = 1;
const HIP = 2;
const ELBOW_F = 3;
const HAND_F = 4;
const ELBOW_B = 5;
const HAND_B = 6;
const KNEE_F = 7;
const FOOT_F = 8;
const KNEE_B = 9;
const FOOT_B = 10;
const POINTS = 11;
// A fighter's report starts with its place, health, special bar, rounds won,
// move, time in that move, blows taken and the kind of the last one.
const FACTS = 8;

const EDGE = '#1b1325';
const HERO = {
  gi: '#f6f2ea', giShade: '#c9c2b4', belt: '#d8392e', band: '#d8392e', skin: '#f1c27d', skinShade: '#cf9f5c',
  hair: '#3a2a1e', power: ['#ffffff', '#9fe8ff', '#35c8ff', '#2f7fe0'],
};
const CHALLENGER = {
  gi: '#2f7fe0', giShade: '#1f58a3', belt: '#ffffff', band: '#ffffff', skin: '#e0ac69', skinShade: '#bb8a4c',
  hair: '#16181f', power: ['#ffffff', '#ffe9a8', '#ffb347', '#ff5e62'],
};
// One look for each of the computer's fighters, in the kit's order.
const RIVALS = [
  { gi: '#a7b0bb', giShade: '#7b8591', belt: '#3fb950', band: '#3fb950', skin: '#f1c27d', skinShade: '#cf9f5c', hair: '#7a5230' },
  { gi: '#f08a24', giShade: '#bd6a13', belt: '#1b1d24', band: '#1b1d24', skin: '#c68642', skinShade: '#a36a2e', hair: '#16181f' },
  { gi: '#3b8f5a', giShade: '#2a6a41', belt: '#f7c531', band: '#f7c531', skin: '#e0ac69', skinShade: '#bb8a4c', hair: '#2d2d2d' },
  { gi: '#7a4fd0', giShade: '#56359a', belt: '#7dff6b', band: '#7dff6b', skin: '#f1c27d', skinShade: '#cf9f5c', hair: '#0f3d2e' },
  { gi: '#2a2d38', giShade: '#15171d', belt: '#ffd54a', band: '#ffd54a', skin: '#e8b98a', skinShade: '#c2946a', hair: '#e9edf4' },
  { gi: '#991b1b', giShade: '#5f0f0f', belt: '#facc15', band: '#facc15', skin: '#f1c27d', skinShade: '#cf9f5c', hair: '#0f172a' },
].map((look) => ({ ...look, power: ['#ffffff', '#ffe9a8', '#ffb347', '#ff5e62'] }));
// A fighter flashes white for a moment when it is struck.
const FLASH = { gi: '#ffffff', giShade: '#ffffff', belt: '#ffffff', band: '#ffffff', skin: '#ffffff', skinShade: '#ffffff', hair: '#ffffff' };

let game = null;        // the game's fixed facts
let older = null;       // the report before the newest one
let newer = null;       // the newest report, taken apart
let lastTime = 0;
let fraction = 1;       // how far the picture has moved from the older report to the newer one
let shake = 0;          // seconds of screen shake left
let bannerText = '';
let bannerSince = 0;
const flashUntil = [0, 0];
const hurtAt = [0, 0];
const ghost = [100, 100]; // the health each bar still shows, catching up with the real one
const sparks = [];
const rings = [];

function setup(info) {
  game = info;
  older = newer = null;
  sparks.length = rings.length = 0;
  bannerText = '';
}

function toward(side) {
  return side === 0 ? 1 : -1;
}

// Whoever beats the last rival meets it again.
function rivalName(stage) {
  return game.names[Math.min(stage, game.names.length - 1)];
}

function read(report) {
  const points = [];
  for (let i = 0; i < POINTS; i++) points.push([report[FACTS + i * 2], report[FACTS + i * 2 + 1]]);
  return {
    x: report[0], health: report[1], charge: report[2], wins: report[3], act: report[4], actTime: report[5],
    hurts: report[6], hurtKind: report[7], points,
  };
}

// ---------------- Effects ----------------

function burst(x, y, count, colours, speed, life, size) {
  for (let i = 0; i < count; i++) {
    const angle = Math.random() * Math.PI * 2;
    const push = speed * (0.3 + Math.random() * 0.7);
    sparks.push({
      x, y, vx: Math.cos(angle) * push, vy: Math.sin(angle) * push, age: 0,
      life: life * (0.6 + Math.random() * 0.4), size: size * (0.6 + Math.random() * 0.6), colour: colours[i % colours.length],
    });
  }
}

// What a blow that has just reached the fighter on `side` looks like.
function struck(side, fighter, power, time) {
  const face = toward(side);
  const guard = fighter.points[HAND_F];
  if (fighter.hurtKind === BLOCKED) {
    const x = fighter.x + face * guard[0];
    const y = game.floor - guard[1];
    burst(x, y, 9, ['#ffffff', '#9fe8ff', '#5ce1ff'], 34, 0.3, 0.7);
    rings.push({ x, y, age: 0, life: 0.25, reach: 7, colour: '160, 230, 255' });
    return;
  }
  if (fighter.hurtKind === COUNTERED || fighter.hurtKind === DASHED || fighter.hurtKind === STORMED) {
    const x = fighter.x + face * 3;
    const y = game.floor - 20;
    const cols = fighter.hurtKind === STORMED ? ['#ffffff', '#fef08a', '#38bdf8'] : ['#ffffff', '#9fe8ff', '#38bdf8', '#0284c7'];
    burst(x, y, fighter.hurtKind === STORMED ? 32 : 24, cols, 62, 0.5, 1.1);
    rings.push({ x, y, age: 0, life: 0.35, reach: 16, colour: '80, 220, 255' });
    flashUntil[side] = time + 0.1;
    hurtAt[side] = time;
    shake = Math.max(shake, fighter.hurtKind === STORMED ? 0.30 : 0.20);
    return;
  }
  const blasted = fighter.hurtKind === BLASTED;
  const uppered = fighter.hurtKind === UPPERED;
  const x = fighter.x + face * 3;
  const y = game.floor - (fighter.hurtKind === KICKED ? 16 : uppered ? 27 : 22);
  burst(x, y, blasted ? 46 : uppered ? 26 : fighter.hurtKind === KICKED ? 18 : 11,
        blasted ? power : uppered ? ['#ffffff', '#fde047', '#fb923c', '#ef4444'] : ['#ffffff', '#fff3b0', '#ffb347'],
        blasted ? 75 : uppered ? 58 : 46, blasted ? 0.8 : uppered ? 0.48 : 0.35, blasted ? 1.5 : uppered ? 1.15 : 0.9);
  rings.push({ x, y, age: 0, life: blasted ? 0.45 : uppered ? 0.3 : 0.2, reach: blasted ? 30 : uppered ? 14 : 8,
               colour: uppered ? '255, 195, 110' : '255, 244, 200' });
  flashUntil[side] = time + 0.08;
  hurtAt[side] = time;
  shake = Math.max(shake, blasted ? 0.4 : uppered ? 0.24 : fighter.hurtKind === KICKED ? 0.16 : 0.08);
  if (fighter.health <= 0) {
    burst(x, y, 30, ['#ffffff', '#fff3b0', '#ff5e62'], 60, 0.9, 1.3);
    shake = 0.5;
  }
}

// Takes in a new report and sets off what has just happened.
function follow(state, time, looks) {
  if (newer && newer.t === state.t) return;
  older = newer;
  newer = { t: state.t, st: state.st, fighters: [read(state.a), read(state.b)], blast: state.bl };
  if (state.bn !== bannerText) {
    bannerText = state.bn;
    bannerSince = time;
  }
  if (!older) return;
  for (let side = 0; side < 2; side++) {
    const fighter = newer.fighters[side];
    const prev = older.fighters[side];
    if (fighter.hurts !== prev.hurts) struck(side, fighter, looks[side ^ 1].power, time);
    // Drain ability: green healing sparkles whenever health rises during a fight.
    if (state.st === FIGHT && older.st === FIGHT && fighter.health > prev.health) {
      for (let i = 0; i < 8; i++) {
        sparks.push({
          x: fighter.x + (Math.random() - 0.5) * 10,
          y: game.floor - 6 - Math.random() * 18,
          vx: (Math.random() - 0.5) * 8,
          vy: -14 - Math.random() * 16,
          age: 0,
          life: 0.55 + Math.random() * 0.25,
          size: 0.7 + Math.random() * 0.5,
          colour: i % 2 ? '#4ade80' : '#bbf7d0',
        });
      }
    }
  }
}

// The fighters as they are between the last two reports, `ahead` seconds after the newest.
function between(ahead) {
  fraction = 1;
  if (!older || older.st !== newer.st) return newer.fighters;
  const gap = (newer.t - older.t) / 1000;
  const part = gap > 0 && gap < 0.2 ? clamp(ahead / gap, 0, 1) : 1;
  fraction = part;
  return newer.fighters.map((to, side) => {
    const from = older.fighters[side];
    // A fighter that is put somewhere else, as at the start of a round, does not slide there.
    const mix = Math.abs(to.x - from.x) > 6 ? 1 : part;
    return {
      ...to,
      x: from.x + (to.x - from.x) * mix,
      points: to.points.map(([x, y], i) => [from.points[i][0] + (x - from.points[i][0]) * mix,
                                           from.points[i][1] + (y - from.points[i][1]) * mix]),
    };
  });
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
    spark.vx *= 1 - 3 * dt;
    spark.vy = spark.vy * (1 - 3 * dt) + 40 * dt;
    ctx.globalAlpha = 1 - spark.age / spark.life;
    ctx.fillStyle = spark.colour;
    blob(ctx, spark.x, spark.y, spark.size * (1 - 0.5 * spark.age / spark.life));
  }
  for (let i = rings.length - 1; i >= 0; i--) {
    const ring = rings[i];
    ring.age += dt;
    if (ring.age >= ring.life) {
      rings.splice(i, 1);
      continue;
    }
    const part = ring.age / ring.life;
    ctx.globalAlpha = 1;
    ctx.strokeStyle = `rgba(${ring.colour}, ${1 - part})`;
    ctx.lineWidth = 1.6 * (1 - part) + 0.2;
    ctx.beginPath();
    ctx.arc(ring.x, ring.y, 1 + ring.reach * (1 - (1 - part) * (1 - part)), 0, Math.PI * 2);
    ctx.stroke();
  }
  ctx.globalAlpha = 1;
}

// ---------------- The hall ----------------

// A zigzag between 0 and 1 that peaks once for every 1 that `value` grows.
function ridge(value) {
  const part = value - Math.floor(value);
  return 1 - Math.abs(part * 2 - 1);
}

// A tower with three roofs, standing on (x, base).
function drawTower(ctx, x, base, size) {
  ctx.save();
  ctx.translate(x, base);
  ctx.scale(size, size);
  for (let tier = 0; tier < 3; tier++) {
    const y = -tier * 9;
    const half = 9 - tier * 2.2;
    ctx.fillRect(-half + 1.5, y - 8, (half - 1.5) * 2, 8);
    shape(ctx, [-half - 4, y - 6.2, -half - 2.2, y - 7.8, -half + 2, y - 10.4, half - 2, y - 10.4,
                half + 2.2, y - 7.8, half + 4, y - 6.2, half + 1, y - 6.8, -half - 1, y - 6.8]);
  }
  ctx.fillRect(-0.5, -34, 1, 6);
  ctx.restore();
}

function drawHall(ctx, time) {
  const floor = game.floor;
  const wall = floor - 9; // where the floor ends, behind the fighters

  const sky = ctx.createLinearGradient(0, 0, 0, wall);
  sky.addColorStop(0, '#1a1245');
  sky.addColorStop(0.5, '#70296d');
  sky.addColorStop(1, '#ff9d5c');
  ctx.fillStyle = sky;
  ctx.fillRect(0, 0, WIDTH, wall);

  // The setting sun, with bars of sky across its lower half.
  const sunY = wall - 9;
  const sun = ctx.createLinearGradient(0, sunY - 16, 0, sunY + 16);
  sun.addColorStop(0, '#fff3b0');
  sun.addColorStop(0.55, '#ffb347');
  sun.addColorStop(1, '#ff5e62');
  ctx.fillStyle = sun;
  blob(ctx, MIDDLE, sunY, 16);
  ctx.fillStyle = 'rgba(150, 52, 110, 0.6)';
  for (let i = 0; i < 4; i++) ctx.fillRect(MIDDLE - 17, sunY + 1.5 + i * 3.4, 34, 0.7 + i * 0.4);

  ctx.fillStyle = '#54276e';
  ctx.beginPath();
  ctx.moveTo(0, wall);
  for (let x = 0; x <= WIDTH; x += 1) ctx.lineTo(x, wall - 4 - 9 * ridge(x / 53 + 0.15) - 4 * ridge(x / 21 + 0.5));
  ctx.lineTo(WIDTH, wall);
  ctx.fill();
  ctx.fillStyle = '#2b1447';
  drawTower(ctx, 15, wall, 1);
  drawTower(ctx, 113, wall, 0.8);
  ctx.fillRect(0, wall - 1.5, WIDTH, 1.5);

  // The boards of the floor run away from the viewer.
  const boards = ctx.createLinearGradient(0, wall, 0, HEIGHT);
  boards.addColorStop(0, '#5f351c');
  boards.addColorStop(1, '#b0703f');
  ctx.fillStyle = boards;
  ctx.fillRect(0, wall, WIDTH, HEIGHT - wall);
  ctx.strokeStyle = 'rgba(38, 18, 6, 0.4)';
  ctx.lineWidth = 0.25;
  ctx.beginPath();
  for (let i = -9; i <= 9; i++) {
    ctx.moveTo(MIDDLE + i * 9, wall);
    ctx.lineTo(MIDDLE + i * 24, HEIGHT);
  }
  ctx.stroke();
  ctx.fillStyle = 'rgba(255, 214, 160, 0.35)';
  ctx.fillRect(0, wall, WIDTH, 0.4);

  // Two lanterns swing on long cords, below the bars of the fight.
  for (const [x, phase] of [[9, 0], [119, 2]]) {
    ctx.save();
    ctx.translate(x, 0);
    ctx.rotate(Math.sin(time * 1.3 + phase) * 0.05);
    ctx.fillStyle = EDGE;
    ctx.fillRect(-0.15, 0, 0.3, 17);
    ctx.translate(0, 13);
    const glow = ctx.createRadialGradient(0, 7, 0.5, 0, 7, 9);
    glow.addColorStop(0, 'rgba(255, 190, 90, 0.55)');
    glow.addColorStop(1, 'rgba(255, 190, 90, 0)');
    ctx.fillStyle = glow;
    blob(ctx, 0, 7, 9);
    ctx.fillStyle = '#d8392e';
    blob(ctx, 0, 7, 2.6, 3.1);
    ctx.fillStyle = '#ffd98a';
    blob(ctx, 0, 7, 1.1, 2.2);
    ctx.fillStyle = EDGE;
    ctx.fillRect(-1.3, 3.6, 2.6, 0.7);
    ctx.fillRect(-1.3, 9.8, 2.6, 0.7);
    ctx.restore();
  }

  // Petals drift across.
  ctx.fillStyle = 'rgba(255, 190, 215, 0.75)';
  for (let i = 0; i < 14; i++) {
    const x = (noise(i) * 140 + time * (3 + noise(i + 50) * 5)) % 140 - 6;
    const y = (noise(i + 100) * HEIGHT + time * (3 + noise(i + 150) * 4)) % HEIGHT;
    blob(ctx, x + Math.sin(time * 1.7 + i) * 1.5, y, 0.75, 0.4, time * 2 + i);
  }
}

// ---------------- Fighters ----------------

function mix(a, b, part) {
  return [a[0] + (b[0] - a[0]) * part, a[1] + (b[1] - a[1]) * part];
}

// A thick line through the points, with a dark edge.
function limb(ctx, points, width, colour) {
  ctx.beginPath();
  ctx.moveTo(points[0][0], points[0][1]);
  for (let i = 1; i < points.length; i++) ctx.lineTo(points[i][0], points[i][1]);
  ctx.lineWidth = width + 0.9;
  ctx.strokeStyle = EDGE;
  ctx.stroke();
  ctx.lineWidth = width;
  ctx.strokeStyle = colour;
  ctx.stroke();
}

function knob(ctx, at, radius, colour) {
  ctx.fillStyle = EDGE;
  blob(ctx, at[0], at[1], radius + 0.45);
  ctx.fillStyle = colour;
  blob(ctx, at[0], at[1], radius);
}

// A bare foot at the end of a shin, with the toes turned to the front.
function foot(ctx, knee, ankle, colour) {
  const length = Math.hypot(ankle[0] - knee[0], ankle[1] - knee[1]) || 1;
  const toesX = -(ankle[1] - knee[1]) / length;
  const toesY = (ankle[0] - knee[0]) / length;
  const turn = Math.atan2(toesY, toesX);
  ctx.fillStyle = EDGE;
  blob(ctx, ankle[0] + toesX, ankle[1] + toesY, 2.55, 1.6, turn);
  ctx.fillStyle = colour;
  blob(ctx, ankle[0] + toesX, ankle[1] + toesY, 2.1, 1.15, turn);
}

// Draws a fighter that looks to the right, with (0, 0) between its feet and up as up.
function drawBody(ctx, p, look, time, dazed) {
  ctx.lineCap = 'round';
  ctx.lineJoin = 'round';

  // The far arm and leg.
  limb(ctx, [p[NECK], p[ELBOW_B]], 2.6, look.giShade);
  limb(ctx, [p[ELBOW_B], p[HAND_B]], 2.1, look.skinShade);
  knob(ctx, p[HAND_B], 1.6, look.skinShade);
  foot(ctx, p[KNEE_B], p[FOOT_B], look.skinShade);
  limb(ctx, [p[HIP], p[KNEE_B], mix(p[KNEE_B], p[FOOT_B], 0.82)], 3.2, look.giShade);

  // The neck, the jacket and the belt.
  limb(ctx, [p[NECK], mix(p[NECK], p[HEAD], 0.6)], 1.9, look.skin);
  limb(ctx, [p[NECK], p[HIP]], 6.4, look.gi);
  const length = Math.hypot(p[HIP][0] - p[NECK][0], p[HIP][1] - p[NECK][1]) || 1;
  const down = [(p[HIP][0] - p[NECK][0]) / length, (p[HIP][1] - p[NECK][1]) / length];
  const front = [-down[1], down[0]];
  const along = (from, forward, lower) => [from[0] + front[0] * forward + down[0] * lower,
                                          from[1] + front[1] * forward + down[1] * lower];
  ctx.strokeStyle = look.giShade;
  ctx.lineWidth = 0.6;
  ctx.beginPath();
  ctx.moveTo(...along(p[NECK], 2.4, 0.3));
  ctx.lineTo(...along(p[NECK], -0.6, length * 0.62));
  ctx.stroke();
  const waist = mix(p[NECK], p[HIP], 0.8);
  ctx.lineCap = 'butt';
  for (const [colour, width, half] of [[EDGE, 2.3, 3.4], [look.belt, 1.5, 3.3]]) {
    ctx.strokeStyle = colour;
    ctx.lineWidth = width;
    ctx.beginPath();
    ctx.moveTo(...along(waist, -half, 0));
    ctx.lineTo(...along(waist, half, 0));
    ctx.stroke();
  }
  ctx.lineCap = 'round';
  ctx.lineWidth = 0.9;
  ctx.beginPath();
  ctx.moveTo(...along(waist, 2.4, 0.2));
  ctx.lineTo(...along(waist, 3.4, 3));
  ctx.moveTo(...along(waist, 2.4, 0.2));
  ctx.lineTo(...along(waist, 1.7, 3.2));
  ctx.stroke();

  // The head, turned the way the neck leans.
  ctx.save();
  ctx.translate(p[HEAD][0], p[HEAD][1]);
  ctx.rotate(Math.atan2(p[HEAD][1] - p[NECK][1], p[HEAD][0] - p[NECK][0]) - Math.PI / 2);
  knob(ctx, [0, 0], 3.4, look.skin);
  ctx.fillStyle = look.hair;
  ctx.beginPath();
  ctx.arc(0, 0, 3.45, 0.7, 3.65);
  ctx.closePath();
  ctx.fill();
  // The headband, with its ends flying behind.
  const wave = Math.sin(time * 7);
  ctx.strokeStyle = look.band;
  ctx.lineWidth = 1.05;
  ctx.lineCap = 'butt';
  ctx.beginPath();
  ctx.moveTo(3.3, 0.9);
  ctx.lineTo(-3.3, 0.5);
  ctx.stroke();
  ctx.lineCap = 'round';
  ctx.lineWidth = 0.8;
  ctx.beginPath();
  ctx.moveTo(-3.2, 0.5);
  ctx.quadraticCurveTo(-5.4, 1 + wave * 0.6, -7.2, -0.4 + wave);
  ctx.moveTo(-3.2, 0.5);
  ctx.quadraticCurveTo(-5, -0.7 + wave * 0.5, -6.4, -2.2 - wave * 0.8);
  ctx.stroke();
  // The eye, screwed shut when hurt.
  ctx.fillStyle = EDGE;
  ctx.strokeStyle = EDGE;
  ctx.lineWidth = 0.45;
  if (dazed) {
    ctx.beginPath();
    ctx.moveTo(1.2, 0.1);
    ctx.lineTo(2.5, -0.7);
    ctx.moveTo(1.2, -0.7);
    ctx.lineTo(2.5, 0.1);
    ctx.stroke();
  } else {
    blob(ctx, 1.9, -0.4, 0.42, 0.62);
  }
  ctx.restore();

  // The near leg and arm.
  foot(ctx, p[KNEE_F], p[FOOT_F], look.skin);
  limb(ctx, [p[HIP], p[KNEE_F], mix(p[KNEE_F], p[FOOT_F], 0.82)], 3.4, look.gi);
  limb(ctx, [p[NECK], p[ELBOW_F]], 2.9, look.gi);
  limb(ctx, [p[ELBOW_F], p[HAND_F]], 2.3, look.skin);
  knob(ctx, p[HAND_F], 1.9, look.skin);
  ctx.strokeStyle = look.band;
  ctx.lineWidth = 2.3;
  ctx.lineCap = 'butt';
  ctx.beginPath();
  ctx.moveTo(...mix(p[ELBOW_F], p[HAND_F], 0.58));
  ctx.lineTo(...mix(p[ELBOW_F], p[HAND_F], 0.76));
  ctx.stroke();
}

function drawFighter(ctx, fighter, side, look, time) {
  const lying = fighter.points[HEAD][1] < 9;
  ctx.fillStyle = 'rgba(20, 8, 4, 0.32)';
  blob(ctx, fighter.x - toward(side) * (lying ? 4 : 0), game.floor + 0.7, lying ? 15 : 8.5, 1.5);
  ctx.save();
  ctx.translate(fighter.x, game.floor);
  ctx.scale(toward(side), -1);
  drawBody(ctx, fighter.points, time < flashUntil[side] ? FLASH : look, time, fighter.act === HURT || fighter.act === DOWN);
  ctx.restore();
}

// The glow that gathers in a fighter's hands before its special.
function drawGathering(ctx, fighter, side, power, time) {
  if (fighter.act !== SPECIAL || fighter.actTime >= game.fires) return;
  const hand = fighter.points[HAND_B];
  const x = fighter.x + toward(side) * hand[0];
  const y = game.floor - hand[1];
  const reach = 3 + 7 * fighter.actTime / game.fires;
  const glow = ctx.createRadialGradient(x, y, 0.3, x, y, reach);
  glow.addColorStop(0, power[0]);
  glow.addColorStop(0.35, power[1]);
  glow.addColorStop(1, 'rgba(255, 255, 255, 0)');
  ctx.fillStyle = glow;
  blob(ctx, x, y, reach);
  // Specks fly in from all around.
  ctx.fillStyle = power[1];
  for (let i = 0; i < 10; i++) {
    const angle = noise(i) * Math.PI * 2 + time * 2;
    const far = 14 * (1 - (time * 2.2 + noise(i + 30)) % 1);
    blob(ctx, x + Math.cos(angle) * far, y + Math.sin(angle) * far, 0.45);
  }
}

// Subtle power aura behind a powered-up fighter (round 2+ bot or Fury player).
function drawAura(ctx, fighter, colours, time, intensity = 1) {
  const cx = fighter.x;
  const cy = game.floor - 15;
  const glow = ctx.createRadialGradient(cx, cy, 1, cx, cy, 14 * intensity);
  glow.addColorStop(0, colours[0]);
  glow.addColorStop(1, 'rgba(0, 0, 0, 0)');
  ctx.fillStyle = glow;
  blob(ctx, cx, cy, 13 * intensity, 16 * intensity);
  ctx.fillStyle = colours[1];
  for (let i = 0; i < 6; i++) {
    const cycle = (time * 1.6 + noise(i + 17)) % 1;
    const ex = cx + (noise(i + 41) - 0.5) * 14 + Math.sin(time * 5 + i) * 1.2;
    const ey = game.floor - 2 - cycle * 28;
    ctx.globalAlpha = (1 - cycle) * 0.75;
    blob(ctx, ex, ey, 0.55 + (1 - cycle) * 0.45);
  }
  ctx.globalAlpha = 1;
}

// Electric speed streaks during a 50% Lightning Dash!
function drawDashTrail(ctx, fighter, side, time) {
  if (fighter.act !== DASH || fighter.actTime > 0.30) return;
  const x = fighter.x;
  const y = game.floor - 18;
  const dir = toward(side);
  ctx.strokeStyle = '#38bdf8';
  ctx.lineWidth = 1.4;
  for (let i = 0; i < 4; i++) {
    const ly = y - 6 + i * 4.5 + Math.sin(time * 40 + i) * 0.6;
    ctx.beginPath();
    ctx.moveTo(x - dir * 24, ly);
    ctx.lineTo(x + dir * 10, ly);
    ctx.stroke();
  }
  const glow = ctx.createRadialGradient(x + dir * 12, y, 0.5, x + dir * 12, y, 8);
  glow.addColorStop(0, '#ffffff');
  glow.addColorStop(0.5, 'rgba(56, 189, 248, 0.8)');
  glow.addColorStop(1, 'rgba(56, 189, 248, 0)');
  ctx.fillStyle = glow;
  blob(ctx, x + dir * 12, y, 8);
}

// Sky Storm lightning bolt crashing down from the ceiling!
function drawStormBolt(ctx, x, left) {
  if (left <= 0) return;
  ctx.save();
  ctx.globalAlpha = clamp(left / 0.36, 0, 1);
  ctx.strokeStyle = '#38bdf8';
  ctx.lineWidth = 3.2;
  ctx.beginPath();
  ctx.moveTo(x, 0); ctx.lineTo(x - 4, 16); ctx.lineTo(x + 4, 29); ctx.lineTo(x - 2, 42); ctx.lineTo(x, game.floor);
  ctx.stroke();
  ctx.strokeStyle = '#ffffff';
  ctx.lineWidth = 1.3;
  ctx.stroke();
  ctx.restore();
}

// Flame trail on the fist during an Uppercut.
function drawUppercutFlame(ctx, fighter, side, time) {
  if (fighter.act !== UPPERCUT || fighter.actTime < 0.06 || fighter.actTime > 0.34) return;
  const hand = fighter.points[HAND_F];
  const x = fighter.x + toward(side) * hand[0];
  const y = game.floor - hand[1];
  const glow = ctx.createRadialGradient(x, y, 0.5, x, y, 7.5);
  glow.addColorStop(0, '#ffffff');
  glow.addColorStop(0.35, '#fde047');
  glow.addColorStop(0.7, 'rgba(249, 115, 22, 0.65)');
  glow.addColorStop(1, 'rgba(239, 68, 68, 0)');
  ctx.fillStyle = glow;
  blob(ctx, x, y, 7.5);
  // Rising flame arc below the fist.
  ctx.strokeStyle = 'rgba(255, 180, 60, 0.85)';
  ctx.lineWidth = 2.1;
  ctx.lineCap = 'round';
  ctx.beginPath();
  ctx.moveTo(x - toward(side) * 3, y + 11);
  ctx.quadraticCurveTo(x + toward(side) * 2.5, y + 5, x, y);
  ctx.stroke();
  ctx.fillStyle = '#fff7c2';
  for (let i = 0; i < 4; i++) {
    const shift = ((time * 12 + i * 0.25) % 1);
    blob(ctx, x - toward(side) * shift * 2.5 + Math.sin(time * 30 + i) * 0.8, y + shift * 9, 0.7 * (1 - shift));
  }
}

// The special on its way: a ball of light with a tail back to the hands that threw it.
function drawBlast(ctx, x, age, owner, mega, fighters, power, time) {
  const y = game.floor - 19;
  const scale = mega ? 1.55 : 1.0;
  const radius = (4.5 + age * 9) * scale;
  const from = fighters[owner].x + toward(owner) * 15;
  ctx.fillStyle = mega ? '#a855f7' : power[2];
  for (let i = 0; i < 7; i++) {
    const part = i / 7;
    ctx.globalAlpha = 0.25 + part * 0.5;
    blob(ctx, from + (x - from) * part, y + Math.sin(time * 40 + i) * (mega ? 1.0 : 0.6),
         radius * (0.35 + part * 0.5));
  }
  ctx.globalAlpha = 1;
  const glow = ctx.createRadialGradient(x, y, 0.5, x, y, radius * 2.0);
  glow.addColorStop(0, power[0]);
  glow.addColorStop(0.28, mega ? '#e9d5ff' : power[1]);
  glow.addColorStop(0.58, mega ? '#38bdf8' : power[2]);
  glow.addColorStop(1, 'rgba(255, 255, 255, 0)');
  ctx.fillStyle = glow;
  blob(ctx, x, y, radius * 2.0);
  if (mega) {
    ctx.strokeStyle = 'rgba(255, 255, 255, 0.85)';
    ctx.lineWidth = 0.55;
    ctx.beginPath();
    ctx.ellipse(x, y, radius * 1.15, radius * 0.55, time * 8, 0, Math.PI * 2);
    ctx.stroke();
  }
  ctx.fillStyle = power[0];
  blob(ctx, x, y, radius * 0.48);
}

// ---------------- Writing on top ----------------

// Words that fade in and out to ask for a press.
function prompt(ctx, text, y, size, time) {
  ctx.globalAlpha = 0.675 + 0.325 * Math.sin(time * 5);
  label(ctx, text, MIDDLE, y, size);
  ctx.globalAlpha = 1;
}

function drawHud(ctx, state, fighters, looks, time, dt) {
  const names = state.two ? ['PLAYER 1', 'PLAYER 2'] : ['YOU', rivalName(state.stg)];
  const abMask = state.ab || 0;
  const abilities = game.abilities || [];

  // -------- Top HUD: Health bars, timer, round gems, names & status badges --------
  for (let side = 0; side < 2; side++) {
    const fighter = fighters[side];
    // Each health bar starts next to the clock and runs outwards.
    const inner = MIDDLE - toward(side) * 7.2;
    const span = (length, y, height) => ctx.fillRect(side === 0 ? inner - length : inner, y, length, height);
    const full = 53.5;

    // The white part shows what a blow has just taken away.
    if (fighter.health > ghost[side]) ghost[side] = fighter.health;
    else if (time - hurtAt[side] > 0.35) ghost[side] = Math.max(fighter.health, ghost[side] - 45 * dt);
    const frameX = (side === 0 ? inner - full : inner) - 0.8;
    ctx.fillStyle = 'rgba(8, 6, 18, 0.92)';
    box(ctx, frameX, 1.9, full + 1.6, 5.2, 1.2);
    ctx.strokeStyle = 'rgba(255, 255, 255, 0.25)';
    ctx.lineWidth = 0.35;
    ctx.beginPath();
    ctx.roundRect(frameX, 1.9, full + 1.6, 5.2, 1.2);
    ctx.stroke();

    ctx.fillStyle = '#4c1420';
    span(full, 2.6, 3.8);
    ctx.fillStyle = '#ffffff';
    span(full * ghost[side] / game.health, 2.6, 3.8);
    const hpGrad = ctx.createLinearGradient(0, 2.6, 0, 6.4);
    if (fighter.health > 50) {
      hpGrad.addColorStop(0, '#86efac');
      hpGrad.addColorStop(1, '#22c55e');
    } else if (fighter.health > 25) {
      hpGrad.addColorStop(0, '#fef08a');
      hpGrad.addColorStop(1, '#f59e0b');
    } else {
      hpGrad.addColorStop(0, '#fca5a5');
      hpGrad.addColorStop(1, '#ef4444');
    }
    ctx.fillStyle = hpGrad;
    span(full * fighter.health / game.health, 2.6, 3.8);
    ctx.fillStyle = 'rgba(255, 255, 255, 0.30)';
    span(full * fighter.health / game.health, 2.6, 1.2);

    // Fighter name cleanly below the health bar.
    label(ctx, names[side], side === 0 ? 3.0 : WIDTH - 3.0, 9.7, 3.1, { align: side === 0 ? 'left' : 'right' });

    // One light for each round won, tucked under the health bar clear of the clock.
    for (let i = 0; i < game.rounds; i++) {
      const lx = side === 0 ? 54.0 - i * 3.8 : 74.0 + i * 3.8;
      ctx.fillStyle = EDGE;
      blob(ctx, lx, 9.7, 1.55);
      ctx.fillStyle = i < fighter.wins ? '#ffd54a' : 'rgba(255, 255, 255, 0.16)';
      blob(ctx, lx, 9.7, 1.1);
    }
  }

  // Player 1 unlocked ability pills (compact row fitting up to 7 abilities cleanly!).
  if (!state.two && abMask > 0) {
    let bx = 11.4;
    for (let i = 0; i < abilities.length; i++) {
      if (!(abMask & (1 << i))) continue;
      const col = ABILITY_COLOURS[i % ABILITY_COLOURS.length];
      ctx.fillStyle = 'rgba(10, 8, 22, 0.88)';
      box(ctx, bx, 8.2, 5.2, 2.9, 0.7);
      ctx.strokeStyle = col;
      ctx.lineWidth = 0.32;
      ctx.beginPath();
      ctx.roundRect(bx, 8.2, 5.2, 2.9, 0.7);
      ctx.stroke();
      label(ctx, abilities[i][1], bx + 2.6, 9.7, 1.55, { colour: col, outline: 'none', weight: 900 });
      bx += 5.55;
    }
  }

  // Harder-bot badge in Round 2+ (single-player), clear of round gems and rival name.
  if (!state.two && state.rd >= 2) {
    const furious = state.rd >= 3;
    const badgeText = furious ? 'FURIOUS' : 'HARDER';
    const badgeCol = furious ? '#ff3b6b' : '#ff7849';
    const pulse = 0.82 + 0.18 * Math.sin(time * 9);
    ctx.globalAlpha = pulse;
    ctx.fillStyle = 'rgba(24, 6, 14, 0.9)';
    box(ctx, 82.0, 8.1, 17.5, 3.2, 0.9);
    ctx.strokeStyle = badgeCol;
    ctx.lineWidth = 0.4;
    ctx.beginPath();
    ctx.roundRect(82.0, 8.1, 17.5, 3.2, 0.9);
    ctx.stroke();
    label(ctx, badgeText, 90.75, 9.75, 2.2, { colour: badgeCol, outline: 'none', weight: 900 });
    ctx.globalAlpha = 1;
  }

  // Central countdown clock.
  const last = state.tm <= 10;
  ctx.fillStyle = 'rgba(8, 6, 18, 0.92)';
  box(ctx, MIDDLE - 6.2, 1.2, 12.4, 8.2, 1.6);
  ctx.strokeStyle = last ? 'rgba(255, 82, 82, 0.7)' : 'rgba(255, 255, 255, 0.25)';
  ctx.lineWidth = 0.35;
  ctx.beginPath();
  ctx.roundRect(MIDDLE - 6.2, 1.2, 12.4, 8.2, 1.6);
  ctx.stroke();
  label(ctx, String(Math.ceil(state.tm)).padStart(2, '0'), MIDDLE, 5.4, 6.8,
        { colour: last && Math.sin(time * 10) > 0 ? '#ff5252' : '#ffffff', outline: 'none', weight: 900 });

  // -------- Bottom HUD: Separate Special Ability bars (completely separate from health!) --------
  const spWidth = 53.0;
  const spBarY = 59.2;
  const spBarH = 3.2;
  for (let side = 0; side < 2; side++) {
    const fighter = fighters[side];
    const power = looks[side].power;
    const ratio = clamp(fighter.charge / game.charge, 0, 1);
    const charged = ratio >= 1;
    const pulse = Math.sin(time * 14) > 0;
    const barLeft = side === 0 ? 2.8 : WIDTH - 2.8 - spWidth;

    // Outer casing.
    ctx.fillStyle = 'rgba(8, 6, 18, 0.92)';
    box(ctx, barLeft - 0.8, spBarY - 0.7, spWidth + 1.6, spBarH + 1.4, 1.1);
    ctx.strokeStyle = charged ? (pulse ? '#ffffff' : power[1]) : 'rgba(255, 255, 255, 0.25)';
    ctx.lineWidth = charged ? 0.5 : 0.32;
    ctx.beginPath();
    ctx.roundRect(barLeft - 0.8, spBarY - 0.7, spWidth + 1.6, spBarH + 1.4, 1.1);
    ctx.stroke();

    // Dark track.
    ctx.fillStyle = 'rgba(255, 255, 255, 0.08)';
    ctx.fillRect(barLeft, spBarY, spWidth, spBarH);

    // Energy fill (left fighter fills left-to-right, right fighter fills right-to-left).
    const fillW = spWidth * ratio;
    const fillX = side === 0 ? barLeft : barLeft + spWidth - fillW;
    if (fillW > 0.1) {
      const spGrad = ctx.createLinearGradient(barLeft, spBarY, barLeft + spWidth, spBarY);
      if (side === 0) {
        spGrad.addColorStop(0, '#1d4ed8');
        spGrad.addColorStop(0.6, power[2]);
        spGrad.addColorStop(1, charged && pulse ? '#ffffff' : power[1]);
      } else {
        spGrad.addColorStop(0, charged && pulse ? '#ffffff' : power[1]);
        spGrad.addColorStop(0.4, power[2]);
        spGrad.addColorStop(1, '#c2410c');
      }
      ctx.fillStyle = spGrad;
      ctx.fillRect(fillX, spBarY, fillW, spBarH);
      ctx.fillStyle = 'rgba(255, 255, 255, 0.32)';
      ctx.fillRect(fillX, spBarY, fillW, 0.95);
    }

    // Quarter-bar segment ticks (bright gold 50% tick shows Lightning Dash threshold!).
    for (let t = 1; t < 4; t++) {
      ctx.fillStyle = t === 2 ? '#fde047' : 'rgba(8, 6, 18, 0.55)';
      ctx.fillRect(barLeft + (spWidth * t) / 4 - (t === 2 ? 0.25 : 0.18), spBarY, t === 2 ? 0.5 : 0.36, spBarH);
    }

    // Clear label right above the bottom bar.
    const dashReady = !charged && ratio >= 0.5;
    const b2Tag = (state.b2 !== undefined && state.b2 >= 0) ? `BTN2(D${state.b2})` : 'BTN2';
    const labelText = charged
      ? (side === 0 ? `ULTIMATE!  [${b2Tag} / W]` : (state.two ? 'ULTIMATE!  [I]' : 'ULTIMATE READY!'))
      : dashReady
        ? (side === 0 ? `DASH READY!  [${b2Tag} / Q]` : (state.two ? 'DASH READY!  [U]' : 'DASH READY!'))
        : (side === 0 && state.b2d ? `${b2Tag} PRESSED!` : 'SPECIAL');
    label(ctx, labelText, side === 0 ? barLeft : barLeft + spWidth, spBarY - 2.0, 2.25, {
      align: side === 0 ? 'left' : 'right',
      colour: charged ? (pulse ? '#ffffff' : power[1]) : dashReady ? '#38bdf8' : (side === 0 && state.b2d ? '#4ade80' : '#cbd5e1'),
      weight: 900,
    });
    const pct = charged ? 'MAX' : Math.floor(ratio * 100) + '%';
    label(ctx, pct, side === 0 ? barLeft + spWidth : barLeft, spBarY - 2.0, 2.2, {
      align: side === 0 ? 'right' : 'left',
      colour: charged ? '#ffe14d' : '#94a3b8',
      weight: 800,
    });
  }

  // Center SP divider badge between the two bottom special bars.
  ctx.fillStyle = 'rgba(8, 6, 18, 0.9)';
  box(ctx, MIDDLE - 4.4, spBarY - 0.7, 8.8, spBarH + 1.4, 1.1);
  label(ctx, 'SP', MIDDLE, spBarY + spBarH / 2 + 0.1, 2.7, { colour: '#ffe14d', outline: 'none', weight: 900 });
}

// The words the kit puts over the fight, as they appear there.
function drawBanner(ctx, state, time) {
  if (!bannerText) return;
  const pop = clamp((time - bannerSince) / 0.14, 0, 1);
  let colour = '#ffffff';
  if (bannerText === 'K.O.') {
    colour = ctx.createLinearGradient(0, 17, 0, 32);
    colour.addColorStop(0, '#fff176');
    colour.addColorStop(1, '#ff3d3d');
  } else if (bannerText === 'FIGHT!') {
    colour = '#ffe14d';
  } else if (bannerText === 'TIME UP') {
    colour = '#ffb347';
  } else if (bannerText.includes('WIN')) {
    colour = '#7dff6b';
  } else if (bannerText.includes('LOSE')) {
    colour = '#ff6b6b';
  } else if (bannerText === 'DRAW') {
    colour = '#b9c6d8';
  }
  // Each one drops into place from a larger size.
  ctx.globalAlpha = pop;
  label(ctx, bannerText, MIDDLE, 23.0, (bannerText.length <= 6 ? 15 : 11.5) * (1.7 - 0.7 * pop),
        { colour, italic: true, weight: 900 });
  if (bannerText.startsWith('ROUND ') && !state.two && state.rd >= 2) {
    label(ctx, state.rd >= 3 ? 'BOT AT FULL FURY!' : 'BOT IS HARDER!', MIDDLE, 33.5, 4.4,
          { colour: state.rd >= 3 ? '#ff3b6b' : '#ff7849', italic: true, weight: 900 });
  }
  ctx.globalAlpha = 1;
}

function drawDusk(ctx) {
  const dusk = ctx.createLinearGradient(0, 0, 0, 30);
  dusk.addColorStop(0, 'rgba(10, 6, 30, 0.75)');
  dusk.addColorStop(1, 'rgba(10, 6, 30, 0)');
  ctx.fillStyle = dusk;
  ctx.fillRect(0, 0, WIDTH, 30);
}

function drawTitle(ctx, state, time) {
  drawDusk(ctx);
  const gold = ctx.createLinearGradient(0, 3, 0, 17);
  gold.addColorStop(0, '#fff7c2');
  gold.addColorStop(0.5, '#ffb300');
  gold.addColorStop(1, '#e53935');
  label(ctx, 'DOJO DUEL', MIDDLE, 9.8, 15.2, { colour: gold, italic: true, weight: 900, outline: '#2a0a12' });
  prompt(ctx, 'PRESS SPACE TO START', 20.5, 4.3, time);
  if (state.best) label(ctx, 'BEST STREAK ' + state.best, 2.8, 59.5, 3.1, { align: 'left', colour: '#ffe14d' });
  if (state.b2d || (state.b2 !== undefined && state.b2 >= 0)) {
    const active = Boolean(state.b2d);
    const pin = state.b2 >= 0 ? `D${state.b2}` : 'OK';
    label(ctx, active ? `BTN 2 (${pin}) PRESSED!` : `BTN 2 READY (${pin})`, MIDDLE, 59.5, 2.9,
          { colour: active ? '#4ade80' : '#7dd3fc', weight: 900 });
  }
  label(ctx, 'J K L I : player 2 joins', WIDTH - 2.8, 59.5, 3.1, { align: 'right', colour: '#d9e2f2' });
}

function keycap(ctx, x, y, letter) {
  ctx.fillStyle = '#8f99ab';
  box(ctx, x - 2.7, y - 2.2, 5.4, 5.4, 1.1);
  ctx.fillStyle = '#eef1f6';
  box(ctx, x - 2.7, y - 2.9, 5.4, 5.2, 1.1);
  label(ctx, letter, x, y - 0.2, 3.7, { colour: '#1b1d24', outline: 'none', weight: 900 });
}

function drawHelp(ctx, time) {
  ctx.fillStyle = 'rgba(12, 8, 30, 0.86)';
  ctx.fillRect(0, 0, WIDTH, HEIGHT);
  label(ctx, 'HOW TO PLAY', MIDDLE, 5.8, 6.4, { colour: '#ffe14d', italic: true, weight: 900 });
  label(ctx, 'PLAYER 1', 76, 11.8, 2.8, { colour: '#ff8a80' });
  label(ctx, 'PLAYER 2', 100, 11.8, 2.8, { colour: '#82b1ff' });
  const rows = [['PUNCH', 'A', 'J'], ['KICK', 'S', 'K'], ['BLOCK  (hold it)', 'D', 'L'], ['SPECIAL  (bottom bar full)', 'W', 'I']];
  rows.forEach(([name, one, two], i) => {
    const y = 17.5 + i * 6.4;
    label(ctx, name, 19, y, 4.0, { align: 'left', weight: 700 });
    keycap(ctx, 76, y, one);
    keycap(ctx, 100, y, two);
  });
  const quiet = { colour: '#c9d3e6', weight: 600 };
  label(ctx, 'Left button (Space / click / D4): tap = punch, tap tap = punch + kick, hold = block', MIDDLE, 43.2, 2.65, quiet);
  label(ctx, 'Right button (D16): 50% bar = Lightning Dash · 100% bar = Ultimate · <50% = Uppercut', MIDDLE, 47.0, 2.6, quiet);
  label(ctx, 'Bot gets harder after Round 1 · Win matches to unlock 7 stacking abilities!', MIDDLE, 51.2, 2.65,
        { colour: '#ffe14d', weight: 700 });
  prompt(ctx, 'PRESS SPACE TO START', 58.2, 4.8, time);
}

function drawConfetti(ctx, time) {
  const colours = ['#ff5252', '#ffd54a', '#5ce1ff', '#7dff6b', '#ff8ad8'];
  for (let i = 0; i < 46; i++) {
    const fall = 9 + noise(i + 50) * 14;
    ctx.save();
    ctx.translate(noise(i) * WIDTH + Math.sin(time * 2 + i) * 2, (time * fall + noise(i + 99) * 70) % 70 - 3);
    ctx.rotate(time * (2 + noise(i + 7) * 4) + i);
    ctx.fillStyle = colours[i % colours.length];
    ctx.fillRect(-0.9, -0.5, 1.8, 1);
    ctx.restore();
  }
}

function drawMatchEnd(ctx, state, time) {
  drawDusk(ctx);
  let title;
  let colour;
  let line;
  let subLine = '';
  let subColour = '#e2e8f0';
  let invitation;
  const abilities = game.abilities || [];
  if (state.two) {
    title = state.mw === 0 ? 'PLAYER 1 WINS!' : 'PLAYER 2 WINS!';
    colour = state.mw === 0 ? '#ff8a80' : '#82b1ff';
    line = 'ROUNDS  ' + newer.fighters[0].wins + ' - ' + newer.fighters[1].wins;
    invitation = 'J K L I: REMATCH      SPACE: BACK TO THE TITLE';
  } else if (state.mw === 0) {
    title = 'YOU WIN!';
    colour = '#7dff6b';
    if (state.ua >= 0 && abilities[state.ua]) {
      const gained = abilities[state.ua];
      const col = ABILITY_COLOURS[state.ua % ABILITY_COLOURS.length];
      line = 'NEW ABILITY: ' + gained[0] + '!';
      subLine = gained[2] + '  ·  NEXT RIVAL: ' + rivalName(state.stg + 1);
      subColour = col;
    } else {
      line = (state.nb ? 'NEW BEST STREAK!   ' : '') + 'NEXT RIVAL: ' + rivalName(state.stg + 1);
    }
    invitation = 'PRESS SPACE FOR THE NEXT FIGHT';
  } else {
    title = 'GAME OVER';
    colour = '#ff6b6b';
    line = 'STREAK ' + state.run + '      BEST ' + state.best;
    invitation = 'PRESS SPACE';
  }
  if (state.two || state.mw === 0) drawConfetti(ctx, time);
  label(ctx, title, MIDDLE, 9.2, title.length > 10 ? 10.5 : 14, { colour, italic: true, weight: 900 });
  label(ctx, line, MIDDLE, 18.8, 4.3, { colour: '#ffe14d', weight: 900 });
  if (subLine) label(ctx, subLine, MIDDLE, 23.6, 2.9, { colour: subColour, weight: 700 });
  if (state.in > 1200) prompt(ctx, invitation, 59.5, 3.6, time);
}

function draw(ctx, state, ahead, screen) {
  const time = screen.time;
  const dt = clamp(time - lastTime, 0, 0.1);
  lastTime = time;
  const looks = [HERO, state.two ? CHALLENGER : RIVALS[Math.min(state.stg, RIVALS.length - 1)]];
  follow(state, time, looks);
  const fighters = between(ahead);
  const fighting = state.st !== TITLE && state.st !== HELP && state.st !== MATCH_END;

  ctx.save();
  if (shake > 0) {
    shake -= dt;
    ctx.translate((Math.random() - 0.5) * 2.2, (Math.random() - 0.5) * 2.2);
  }
  drawHall(ctx, time);
  // Power auras behind powered-up fighters during combat.
  if (fighting && !state.two) {
    if ((state.ab || 0) & AB_FURY) {
      drawAura(ctx, fighters[0], ['rgba(250, 204, 21, 0.30)', '#fde047'], time, 0.95);
    }
    if (state.rd >= 2) {
      drawAura(ctx, fighters[1],
               state.rd >= 3 ? ['rgba(255, 46, 99, 0.40)', '#ff3b6b'] : ['rgba(255, 107, 53, 0.32)', '#ff7849'],
               time, state.rd >= 3 ? 1.15 : 0.95);
    }
  }
  // Whoever is on the floor or reeling is drawn first, behind the other.
  const first = fighters[0].act === DOWN || fighters[0].act === HURT ? 0 : 1;
  for (const side of [first, first ^ 1]) drawFighter(ctx, fighters[side], side, looks[side], time);
  for (let side = 0; side < 2; side++) {
    drawUppercutFlame(ctx, fighters[side], side, time);
    drawDashTrail(ctx, fighters[side], side, time);
    drawGathering(ctx, fighters[side], side, looks[side].power, time);
  }
  drawStormBolt(ctx, state.sx || 77, state.sf || 0);
  if ((state.px || 0) > 0) {
    ctx.fillStyle = `rgba(251, 146, 60, ${clamp(state.px * 0.45, 0, 0.4)})`;
    ctx.fillRect(0, 0, WIDTH, HEIGHT);
  }
  const blast = newer.blast;
  if (blast[0]) {
    const from = older && older.blast[0] ? older.blast[1] : blast[1];
    drawBlast(ctx, from + (blast[1] - from) * fraction, blast[3], blast[2], Boolean(blast[4]),
              fighters, looks[blast[2]].power, time);
  }
  drawSparks(ctx, dt);
  ctx.restore();

  if (state.st === TITLE) {
    drawTitle(ctx, state, time);
  } else if (state.st === HELP) {
    drawHelp(ctx, time);
  } else if (state.st === MATCH_END) {
    drawMatchEnd(ctx, state, time);
  } else {
    drawHud(ctx, state, fighters, looks, time, dt);
    drawBanner(ctx, state, time);
  }
}

export default {
  version: 3,
  hints: 'A punch · S kick · D block · Q dash (50%) · W special (100%) · E uppercut · BTN 2 triggers abilities! · P2: J K L U I',
  setup,
  draw,
};
