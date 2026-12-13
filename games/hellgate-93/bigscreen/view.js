// HELLGATE 93 on the big screen: classic 1st-gen 1993 3D raycasting FPS renderer
// with textured walls, Z-buffered retro sprites, centered shotgun, muzzle lighting,
// and the iconic metallic bottom status bar with animated Marine portrait.
import { blob, box, clamp, label, shape } from '/draw.js';

const WIDTH = 128;
const HEIGHT = 64;
const MIDDLE = WIDTH / 2;
const VIEW_H = 50; // top 50 logical units = 3D view; bottom 14 = classic 1993 HUD bar
const RAYS = 256;
const FOV = 1.05;

const TITLE = 0;
const HELP = 1;
const PLAY = 2;
const LEVEL_CLEAR = 3;
const VICTORY = 4;
const DEAD = 5;

const ENT_TROOPER = 0;
const ENT_IMP = 1;
const ENT_PINKY = 2;
const ENT_ORB = 3;
const ENT_BOSS = 4;
const ENT_BARREL = 5;
const ENT_MEDKIT = 6;
const ENT_ARMOR = 7;

let game = null;
const zBuf = new Float32Array(RAYS);

function setup(info) {
  game = info;
}

function tileAt(levelIdx, tx, ty) {
  if (!game || !game.levels || !game.levels[levelIdx]) return 1;
  const n = game.mapSize || 12;
  if (tx < 0 || tx >= n || ty < 0 || ty >= n) return 1;
  return game.levels[levelIdx].grid.charCodeAt(ty * n + tx) - 48;
}

// Retro 1993 wall stripe colour: gives distinct brick/steel/nuclear/exit textures!
function wallColour(tile, side, u, dist, flashBoost) {
  const shade = clamp((1.05 - dist * 0.11) * (side === 1 ? 0.72 : 1.0) + flashBoost, 0.14, 1.35);
  const seam = (u < 0.06 || u > 0.94 || Math.abs(u - 0.5) < 0.025) ? 0.72 : 1.0;
  let r = 130, g = 134, b = 142;
  if (tile === 1) {
    // Riveted 1993 hangar steel
    const panel = (Math.floor(u * 4) & 1) ? 1.06 : 0.94;
    r = 126 * panel * seam; g = 132 * panel * seam; b = 142 * panel * seam;
  } else if (tile === 2) {
    // Crimson Hell bricks
    const brick = (Math.floor(u * 6) & 1) ? 1.08 : 0.88;
    r = 176 * brick * seam; g = 46 * brick * seam; b = 38 * brick * seam;
  } else if (tile === 3) {
    // Green nuclear tech panels
    const panel = (Math.floor(u * 4) & 1) ? 1.05 : 0.90;
    r = 62 * panel * seam; g = 128 * panel * seam; b = 82 * panel * seam;
  } else if (tile === 4) {
    // Yellow-black hazard EXIT blast door
    const stripe = (Math.floor(u * 8) & 1);
    r = stripe ? 235 : 42; g = stripe ? 185 : 38; b = stripe ? 32 : 34;
  }
  return `rgb(${clamp(r * shade, 0, 255) | 0},${clamp(g * shade, 0, 255) | 0},${clamp(b * shade, 0, 255) | 0})`;
}

// ---------------- Retro 3D Sprites ----------------

function drawEntitySprite(ctx, e, sx, sy, size, time) {
  const [kind, , , hp, maxHp, alive, timer] = e;
  ctx.save();
  ctx.translate(sx, sy);

  if (!alive) {
    // Classic 1993 collapse/explosion animation.
    const t = clamp(timer / 0.65, 0, 1);
    if (kind === ENT_BARREL) {
      const r = size * (0.35 + t * 0.9);
      const glow = ctx.createRadialGradient(0, 0, 0.5, 0, 0, r);
      glow.addColorStop(0, `rgba(255, 255, 210, ${1 - t})`);
      glow.addColorStop(0.4, `rgba(255, 120, 20, ${1 - t})`);
      glow.addColorStop(1, 'rgba(180, 20, 10, 0)');
      ctx.fillStyle = glow;
      blob(ctx, 0, 0, r);
    } else {
      ctx.globalAlpha = 1 - t * 0.7;
      ctx.fillStyle = '#991b1b';
      blob(ctx, 0, size * 0.36, size * (0.28 + t * 0.25), size * 0.10);
      ctx.fillStyle = '#450a0a';
      blob(ctx, 0, size * 0.32, size * 0.22 * (1 - t * 0.4), size * 0.14 * (1 - t * 0.6));
    }
    ctx.restore();
    return;
  }

  const hurt = timer > 0;
  const s = size / 24;
  ctx.scale(s, s);
  const bob = Math.sin(time * 8 + sx) * 0.8;

  if (kind === ENT_BARREL) {
    ctx.fillStyle = '#334155';
    box(ctx, -5, -1, 10, 13, 1.5);
    ctx.fillStyle = hurt ? '#ffffff' : '#64748b';
    box(ctx, -4.5, 0, 9, 11, 1);
    ctx.fillStyle = '#dc2626';
    ctx.fillRect(-4.6, 3.2, 9.2, 4.2);
    ctx.fillStyle = '#4ade80';
    blob(ctx, 0, -0.5, 3.8, 1.3);
    ctx.fillStyle = '#fef08a';
    blob(ctx, 0, -0.5, 2.0, 0.7);
  } else if (kind === ENT_MEDKIT) {
    ctx.fillStyle = '#f8fafc';
    box(ctx, -5.5, 3, 11, 8, 1.2);
    ctx.fillStyle = '#dc2626';
    ctx.fillRect(-1.2, 4.4, 2.4, 5.2);
    ctx.fillRect(-2.6, 5.8, 5.2, 2.4);
  } else if (kind === ENT_ARMOR) {
    ctx.fillStyle = '#16a34a';
    shape(ctx, [-5, 2, 5, 2, 6, 10, 0, 12, -6, 10]);
    ctx.fillStyle = '#4ade80';
    box(ctx, -3, 4, 6, 4, 1);
  } else if (kind === ENT_TROOPER) {
    // Armored Zombie Trooper
    ctx.fillStyle = hurt ? '#ffffff' : '#3f6212';
    box(ctx, -4.5, -2 + bob, 9, 11, 1.6);
    ctx.fillStyle = '#1e293b';
    ctx.fillRect(-4, 9, 3.2, 4);
    ctx.fillRect(0.8, 9, 3.2, 4);
    ctx.fillStyle = hurt ? '#ffffff' : '#d6b48c';
    blob(ctx, 0, -5.5 + bob, 3.6);
    ctx.fillStyle = '#166534';
    box(ctx, -4, -9 + bob, 8, 3.4, 1.2);
    ctx.fillStyle = '#ef4444';
    ctx.fillRect(-2, -6 + bob, 1.4, 1.1);
    ctx.fillRect(0.6, -6 + bob, 1.4, 1.1);
    ctx.fillStyle = '#0f172a';
    box(ctx, 3, 0 + bob, 4.5, 2.2, 0.5);
  } else if (kind === ENT_IMP) {
    // Horned Fireball Imp
    ctx.fillStyle = hurt ? '#ffffff' : '#7c2d12';
    box(ctx, -5.5, -2 + bob, 11, 11, 2.2);
    ctx.fillStyle = '#451a03';
    ctx.fillRect(-4.5, 8.5, 3.5, 4.5);
    ctx.fillRect(1, 8.5, 3.5, 4.5);
    ctx.fillStyle = hurt ? '#ffffff' : '#9a3412';
    blob(ctx, 0, -5.5 + bob, 4.2);
    ctx.fillStyle = '#e2e8f0';
    shape(ctx, [-3, -8 + bob, -5.5, -12 + bob, -1, -9 + bob]);
    shape(ctx, [3, -8 + bob, 5.5, -12 + bob, 1, -9 + bob]);
    ctx.fillStyle = '#facc15';
    blob(ctx, -1.6, -6 + bob, 0.9);
    blob(ctx, 1.6, -6 + bob, 0.9);
    ctx.fillStyle = '#fb923c';
    blob(ctx, -6.5, 1 + bob, 2.2);
    blob(ctx, 6.5, 1 + bob, 2.2);
  } else if (kind === ENT_PINKY) {
    // Bulky Pinky Beast
    ctx.fillStyle = hurt ? '#ffffff' : '#ec4899';
    blob(ctx, 0, 2 + bob, 7.6, 8.5);
    ctx.fillStyle = '#be185d';
    ctx.fillRect(-6, 8, 4.2, 5);
    ctx.fillRect(1.8, 8, 4.2, 5);
    ctx.fillStyle = '#f9a8d4';
    blob(ctx, 0, -4.5 + bob, 5.2, 4.4);
    ctx.fillStyle = '#fef08a';
    blob(ctx, -2.2, -5.5 + bob, 1.1);
    blob(ctx, 2.2, -5.5 + bob, 1.1);
    ctx.fillStyle = '#450a0a';
    box(ctx, -3.5, -2.8 + bob, 7, 3.2, 1);
    ctx.fillStyle = '#ffffff';
    for (let t = -2.5; t <= 2.5; t += 1.6) ctx.fillRect(t, -2.8 + bob, 0.8, 1.4);
  } else if (kind === ENT_ORB) {
    // Floating One-Eyed Demon Orb
    const hover = Math.sin(time * 6 + sx) * 2.2;
    ctx.fillStyle = hurt ? '#ffffff' : '#dc2626';
    blob(ctx, 0, -2 + hover, 7.5);
    ctx.fillStyle = '#7f1d1d';
    shape(ctx, [-5, -7 + hover, -8, -11 + hover, -2, -8.5 + hover]);
    shape(ctx, [5, -7 + hover, 8, -11 + hover, 2, -8.5 + hover]);
    ctx.fillStyle = '#22c55e';
    blob(ctx, 0, -3.5 + hover, 2.8);
    ctx.fillStyle = '#052e16';
    blob(ctx, 0, -3.5 + hover, 1.1);
    ctx.fillStyle = '#1e1b4b';
    box(ctx, -4.2, 1.2 + hover, 8.4, 2.8, 1);
    ctx.fillStyle = '#ffffff';
    for (let t = -3; t <= 3; t += 2) ctx.fillRect(t - 0.4, 1.2 + hover, 0.9, 1.4);
  } else if (kind === ENT_BOSS) {
    // Giant Horned CYBER-BEAST BOSS
    ctx.fillStyle = hurt ? '#ffffff' : '#991b1b';
    box(ctx, -9.5, -6 + bob, 19, 15, 2.8);
    ctx.fillStyle = '#475569';
    box(ctx, -8.5, 6, 6, 7, 1.4);
    box(ctx, 2.5, 6, 6, 7, 1.4);
    box(ctx, 8, -4 + bob, 5.5, 7, 1.2); // rocket launcher arm!
    ctx.fillStyle = hurt ? '#ffffff' : '#b91c1c';
    blob(ctx, 0, -9.5 + bob, 5.5, 4.8);
    ctx.fillStyle = '#f8fafc';
    shape(ctx, [-4, -12 + bob, -10.5, -17 + bob, -2, -13.5 + bob]);
    shape(ctx, [4, -12 + bob, 10.5, -17 + bob, 2, -13.5 + bob]);
    ctx.fillStyle = '#fde047';
    blob(ctx, -2, -10 + bob, 1.2);
    blob(ctx, 2, -10 + bob, 1.2);
    // Boss HP bar right above its horns!
    ctx.fillStyle = 'rgba(0,0,0,0.8)';
    ctx.fillRect(-10, -21, 20, 2.8);
    ctx.fillStyle = '#ef4444';
    ctx.fillRect(-9.5, -20.5, 19 * clamp(hp / Math.max(1, maxHp), 0, 1), 1.8);
  }
  ctx.restore();
}

// ---------------- First-Person Shotgun & Classic 1993 Status Bar ----------------

function drawWeapon(ctx, state, time) {
  const bobX = Math.sin(state.bob * 0.5) * 2.4;
  const bobY = Math.abs(Math.cos(state.bob * 0.5)) * 1.8 + state.rc * 7.5;
  const gx = MIDDLE + bobX;
  const gy = VIEW_H - 1.5 + bobY;

  if (state.mf > 0) {
    const r = state.pf ? 13 : 9.5;
    const glow = ctx.createRadialGradient(gx, gy - 17, 1, gx, gy - 17, r);
    glow.addColorStop(0, '#ffffff');
    glow.addColorStop(0.35, state.pf ? '#38bdf8' : '#fde047');
    glow.addColorStop(0.75, state.pf ? 'rgba(168, 85, 247, 0.7)' : 'rgba(249, 115, 22, 0.7)');
    glow.addColorStop(1, 'rgba(0, 0, 0, 0)');
    ctx.fillStyle = glow;
    blob(ctx, gx, gy - 17, r);
  }

  // Twin steel barrels + pump + wooden stock (classic 1993 centered Doom shotgun!)
  ctx.fillStyle = '#1e293b';
  box(ctx, gx - 5.2, gy - 18.5, 10.4, 15, 1.6);
  ctx.fillStyle = '#475569';
  box(ctx, gx - 4.4, gy - 18, 3.8, 13, 1.1);
  box(ctx, gx + 0.6, gy - 18, 3.8, 13, 1.1);
  ctx.fillStyle = '#94a3b8';
  ctx.fillRect(gx - 3.6, gy - 17.6, 1.1, 11);
  ctx.fillRect(gx + 1.4, gy - 17.6, 1.1, 11);
  // Iron front sight bead
  ctx.fillStyle = '#fde047';
  blob(ctx, gx, gy - 18.4, 0.8);
  // Wooden pump grip
  ctx.fillStyle = '#7c2d12';
  box(ctx, gx - 6.2, gy - 8.5, 12.4, 8.5, 1.6);
  ctx.fillStyle = '#9a3412';
  box(ctx, gx - 5.0, gy - 7.5, 10.0, 5.5, 1.1);
  // Plasma glow coils on sides while charging
  if (state.pl > 0.05) {
    ctx.fillStyle = state.pl >= 1 ? (Math.sin(time * 22) > 0 ? '#ffffff' : '#38bdf8') : '#0ea5e9';
    box(ctx, gx - 6.5, gy - 14, 1.4, 7 * state.pl, 0.5);
    box(ctx, gx + 5.1, gy - 14, 1.4, 7 * state.pl, 0.5);
  }
}

function drawMarineFace(ctx, x, y, w, h, state, time) {
  ctx.fillStyle = '#1e293b';
  box(ctx, x, y, w, h, 1.0);
  ctx.strokeStyle = '#64748b';
  ctx.lineWidth = 0.45;
  ctx.strokeRect(x, y, w, h);

  const cx = x + w / 2;
  const cy = y + h / 2 + 0.5;
  // Classic square jaw marine head
  ctx.fillStyle = state.df > 0 ? '#fca5a5' : '#eab689';
  box(ctx, cx - 4.2, cy - 4.2, 8.4, 8.2, 2.0);
  // Buzz-cut brown hair
  ctx.fillStyle = '#5c3a21';
  box(ctx, cx - 4.3, cy - 4.6, 8.6, 2.4, 0.9);
  // Looking eyes (look left & right!)
  const look = state.df > 0 ? 0 : Math.round(Math.sin(time * 1.6)) * 0.7;
  ctx.fillStyle = '#ffffff';
  ctx.fillRect(cx - 2.9, cy - 1.2, 2.1, 1.4);
  ctx.fillRect(cx + 0.8, cy - 1.2, 2.1, 1.4);
  ctx.fillStyle = '#0f172a';
  ctx.fillRect(cx - 2.2 + look, cy - 1.0, 0.9, 1.0);
  ctx.fillRect(cx + 1.5 + look, cy - 1.0, 0.9, 1.0);
  // Bandage bruise if HP < 40
  if (state.hp < 40) {
    ctx.fillStyle = '#dc2626';
    ctx.fillRect(cx + 1.4, cy - 3.0, 1.6, 0.8);
  }
  // Mouth expression: grimace on pain, big grin on kill/pickup, stern otherwise
  if (state.df > 0) {
    ctx.fillStyle = '#7f1d1d';
    box(ctx, cx - 1.8, cy + 1.4, 3.6, 1.8, 0.6);
  } else if (state.gr > 0) {
    ctx.fillStyle = '#ffffff';
    box(ctx, cx - 2.4, cy + 1.4, 4.8, 1.5, 0.6);
  } else {
    ctx.fillStyle = '#7c2d12';
    ctx.fillRect(cx - 1.8, cy + 1.8, 3.6, 0.8);
  }
}

function drawStatusBar(ctx, state, time) {
  // Iconic 1993 metallic gray stone HUD bar at bottom (y = 50..64)
  const metal = ctx.createLinearGradient(0, VIEW_H, 0, HEIGHT);
  metal.addColorStop(0, '#64748b');
  metal.addColorStop(0.12, '#475569');
  metal.addColorStop(1, '#1e293b');
  ctx.fillStyle = metal;
  ctx.fillRect(0, VIEW_H, WIDTH, HEIGHT - VIEW_H);
  ctx.fillStyle = '#94a3b8';
  ctx.fillRect(0, VIEW_H, WIDTH, 0.6);

  // Dividers
  ctx.fillStyle = '#0f172a';
  for (const dx of [28, 54, 74, 100]) ctx.fillRect(dx, VIEW_H + 1, 0.7, 12.2);

  // Panel 1: KILLS & PLASMA
  label(ctx, String(state.kl), 14, 54.4, 5.4, { colour: '#ef4444', weight: 900 });
  label(ctx, 'KILLS', 14, 59.8, 2.1, { colour: '#cbd5e1', outline: 'none', weight: 800 });

  // Panel 2: HEALTH %
  label(ctx, `${state.hp}%`, 41, 54.8, 5.6, { colour: state.hp > 35 ? '#ef4444' : '#fde047', weight: 900 });
  label(ctx, 'HEALTH', 41, 60.4, 2.2, { colour: '#cbd5e1', outline: 'none', weight: 800 });

  // Center Panel: Marine Face!
  drawMarineFace(ctx, 56.5, 51.2, 15, 11.6, state, time);

  // Panel 4: ARMOR %
  label(ctx, `${state.ar}%`, 87, 54.8, 5.6, { colour: '#38bdf8', weight: 900 });
  label(ctx, 'ARMOR', 87, 60.4, 2.2, { colour: '#cbd5e1', outline: 'none', weight: 800 });

  // Panel 5: LEVEL + PLASMA BAR
  const lvCode = (game && game.levels && game.levels[state.lv]) ? game.levels[state.lv].code : 'E1M1';
  label(ctx, lvCode, 114, 53.5, 3.6, { colour: '#fde047', weight: 900 });
  ctx.fillStyle = '#0f172a';
  box(ctx, 102.5, 57.0, 23, 3.2, 0.8);
  ctx.fillStyle = state.pl >= 1 ? (Math.sin(time * 20) > 0 ? '#ffffff' : '#38bdf8') : '#0ea5e9';
  if (state.pl > 0.01) box(ctx, 103, 57.5, 22 * clamp(state.pl, 0, 1), 2.2, 0.6);
  label(ctx, state.pl >= 1 ? 'PLASMA READY' : 'HOLD: PLASMA', 114, 62.1, 1.85,
        { colour: state.pl >= 1 ? '#7dd3fc' : '#94a3b8', outline: 'none', weight: 800 });
}

function draw3DView(ctx, state, time) {
  // Gritty 1993 ceiling & floor gradients.
  const ceil = ctx.createLinearGradient(0, 0, 0, VIEW_H / 2);
  ceil.addColorStop(0, state.lv === 2 ? '#2c0a0a' : '#111827');
  ceil.addColorStop(1, '#07090f');
  ctx.fillStyle = ceil;
  ctx.fillRect(0, 0, WIDTH, VIEW_H / 2);

  const flr = ctx.createLinearGradient(0, VIEW_H / 2, 0, VIEW_H);
  flr.addColorStop(0, '#090b10');
  flr.addColorStop(1, state.lv === 2 ? '#3b1510' : '#333742');
  ctx.fillStyle = flr;
  ctx.fillRect(0, VIEW_H / 2, WIDTH, VIEW_H / 2);

  const dirX = Math.cos(state.a);
  const dirY = Math.sin(state.a);
  const planeX = -dirY * Math.tan(FOV * 0.5);
  const planeY = dirX * Math.tan(FOV * 0.5);
  const flashBoost = state.mf > 0 ? 0.35 : 0;
  const colW = WIDTH / RAYS;

  // 256-column textured DDA raycaster!
  for (let i = 0; i < RAYS; i++) {
    const camX = (2 * i) / RAYS - 1;
    const rayX = dirX + planeX * camX;
    const rayY = dirY + planeY * camX;

    let mapX = Math.floor(state.x);
    let mapY = Math.floor(state.y);
    const dDistX = Math.abs(rayX) < 1e-6 ? 1e6 : Math.abs(1 / rayX);
    const dDistY = Math.abs(rayY) < 1e-6 ? 1e6 : Math.abs(1 / rayY);
    const stepX = rayX < 0 ? -1 : 1;
    const stepY = rayY < 0 ? -1 : 1;
    let sideX = rayX < 0 ? (state.x - mapX) * dDistX : (mapX + 1 - state.x) * dDistX;
    let sideY = rayY < 0 ? (state.y - mapY) * dDistY : (mapY + 1 - state.y) * dDistY;

    let tile = 1;
    let side = 0;
    for (let iter = 0; iter < 24; iter++) {
      if (sideX < sideY) {
        sideX += dDistX;
        mapX += stepX;
        side = 0;
      } else {
        sideY += dDistY;
        mapY += stepY;
        side = 1;
      }
      tile = tileAt(state.lv, mapX, mapY);
      if (tile !== 0) break;
    }

    const perp = Math.max(0.12, side === 0 ? sideX - dDistX : sideY - dDistY);
    zBuf[i] = perp;
    let wallX = side === 0 ? state.y + perp * rayY : state.x + perp * rayX;
    wallX -= Math.floor(wallX);

    const lineH = VIEW_H / perp;
    const y0 = Math.max(0, VIEW_H / 2 - lineH / 2);
    const y1 = Math.min(VIEW_H, VIEW_H / 2 + lineH / 2);
    ctx.fillStyle = wallColour(tile, side, wallX, perp, flashBoost);
    ctx.fillRect(i * colW, y0, colW + 0.08, y1 - y0);
  }

  // Z-buffered sprites sorted farthest first!
  const sprites = [];
  for (const e of (state.e || [])) {
    sprites.push({ type: 'e', data: e, x: e[1], y: e[2], dist: Math.hypot(e[1] - state.x, e[2] - state.y) });
  }
  for (const b of (state.b || [])) {
    sprites.push({ type: 'b', data: b, x: b[0], y: b[1], dist: Math.hypot(b[0] - state.x, b[1] - state.y) });
  }
  sprites.sort((a, b) => b.dist - a.dist);

  const invDet = 1 / (planeX * dirY - dirX * planeY);
  for (const sp of sprites) {
    const dx = sp.x - state.x;
    const dy = sp.y - state.y;
    const tx = invDet * (dirY * dx - dirX * dy);
    const ty = invDet * (-planeY * dx + planeX * dy);
    if (ty <= 0.2) continue;

    const screenX = (WIDTH / 2) * (1 + tx / ty);
    const rayIdx = clamp(Math.floor((screenX / WIDTH) * RAYS), 0, RAYS - 1);
    if (ty >= zBuf[rayIdx]) continue;

    if (sp.type === 'b') {
      const r = clamp(5.5 / ty, 1.2, 8);
      const plasma = Boolean(sp.data[2]);
      const glow = ctx.createRadialGradient(screenX, VIEW_H / 2, 0.2, screenX, VIEW_H / 2, r * 1.8);
      glow.addColorStop(0, '#ffffff');
      glow.addColorStop(0.4, plasma ? '#38bdf8' : '#fde047');
      glow.addColorStop(0.75, plasma ? '#a855f7' : '#ef4444');
      glow.addColorStop(1, 'rgba(0,0,0,0)');
      ctx.fillStyle = glow;
      blob(ctx, screenX, VIEW_H / 2, r * 1.8);
    } else {
      const baseH = sp.data[0] === ENT_BOSS ? 46 : 32;
      const size = clamp(baseH / ty, 4, 48);
      drawEntitySprite(ctx, sp.data, screenX, VIEW_H / 2 + size * 0.08, size, time);
    }
  }

  // Crosshair + hit marker X.
  ctx.strokeStyle = state.hm > 0 ? '#ef4444' : 'rgba(255, 255, 255, 0.7)';
  ctx.lineWidth = 0.45;
  ctx.beginPath();
  ctx.moveTo(MIDDLE - 2.6, VIEW_H / 2); ctx.lineTo(MIDDLE - 0.8, VIEW_H / 2);
  ctx.moveTo(MIDDLE + 0.8, VIEW_H / 2); ctx.lineTo(MIDDLE + 2.6, VIEW_H / 2);
  ctx.moveTo(MIDDLE, VIEW_H / 2 - 2.6); ctx.lineTo(MIDDLE, VIEW_H / 2 - 0.8);
  ctx.moveTo(MIDDLE, VIEW_H / 2 + 0.8); ctx.lineTo(MIDDLE, VIEW_H / 2 + 2.6);
  ctx.stroke();

  drawWeapon(ctx, state, time);

  // Red pain flash / green pickup flash over 3D viewport.
  if (state.df > 0) {
    ctx.fillStyle = `rgba(220, 38, 38, ${clamp(state.df * 1.2, 0, 0.45)})`;
    ctx.fillRect(0, 0, WIDTH, VIEW_H);
  } else if (state.pk > 0) {
    ctx.fillStyle = `rgba(74, 222, 128, ${clamp(state.pk, 0, 0.25)})`;
    ctx.fillRect(0, 0, WIDTH, VIEW_H);
  }

  // Mini radar in top-right corner!
  const n = (game && game.mapSize) || 12;
  const rx = WIDTH - 19;
  const ry = 2;
  const cell = 1.4;
  ctx.fillStyle = 'rgba(0, 0, 0, 0.62)';
  ctx.fillRect(rx - 0.8, ry - 0.8, n * cell + 1.6, n * cell + 1.6);
  for (let my = 0; my < n; my++) {
    for (let mx = 0; mx < n; mx++) {
      const t = tileAt(state.lv, mx, my);
      if (t) {
        ctx.fillStyle = t === 4 ? '#facc15' : '#64748b';
        ctx.fillRect(rx + mx * cell, ry + my * cell, cell, cell);
      }
    }
  }
  for (const e of (state.e || [])) {
    if (!e[5] || e[0] >= ENT_BARREL) continue;
    ctx.fillStyle = e[0] === ENT_BOSS ? '#facc15' : '#ef4444';
    blob(ctx, rx + e[1] * cell, ry + e[2] * cell, 0.7);
  }
  ctx.fillStyle = '#4ade80';
  blob(ctx, rx + state.x * cell, ry + state.y * cell, 0.85);

  drawStatusBar(ctx, state, time);
}

// ---------------- Screens ----------------

function promptText(ctx, text, y, size, time) {
  ctx.globalAlpha = 0.65 + 0.35 * Math.sin(time * 5);
  label(ctx, text, MIDDLE, y, size);
  ctx.globalAlpha = 1;
}

function drawTitle(ctx, state, time) {
  const bg = ctx.createLinearGradient(0, 0, 0, HEIGHT);
  bg.addColorStop(0, '#2a0505');
  bg.addColorStop(0.55, '#590d0d');
  bg.addColorStop(1, '#140404');
  ctx.fillStyle = bg;
  ctx.fillRect(0, 0, WIDTH, HEIGHT);

  const fire = ctx.createLinearGradient(0, 6, 0, 26);
  fire.addColorStop(0, '#fef08a');
  fire.addColorStop(0.45, '#f97316');
  fire.addColorStop(1, '#b91c1c');
  label(ctx, 'HELLGATE 93', MIDDLE, 15.5, 14.2, { colour: fire, italic: true, weight: 900, outline: '#1a0202' });
  label(ctx, '1ST-GEN 3D RAYCASTING FPS', MIDDLE, 26.8, 3.8, { colour: '#fca5a5', weight: 800 });

  // Preview Cyber-Beast & Imp silhouettes!
  drawEntitySprite(ctx, [ENT_IMP, 0, 0, 36, 36, 1, 0], 34, 41, 18, time);
  drawEntitySprite(ctx, [ENT_BOSS, 0, 0, 180, 180, 1, 0], MIDDLE, 41, 20, time);
  drawEntitySprite(ctx, [ENT_ORB, 0, 0, 42, 42, 1, 0], 94, 41, 18, time);

  if (state.bs > 0) label(ctx, `BEST SCORE  ${state.bs}`, MIDDLE, 51.5, 3.5, { colour: '#fde047', weight: 800 });
  promptText(ctx, 'PRESS BUTTON OR SPACE TO ENTER HELL', 58.2, 4.0, time);
}

function drawHelp(ctx, time) {
  ctx.fillStyle = '#16080a';
  ctx.fillRect(0, 0, WIDTH, HEIGHT);
  label(ctx, 'HOW TO PLAY', MIDDLE, 7.0, 6.8, { colour: '#fde047', italic: true, weight: 900 });
  const rows = [
    ['TAP (Button / Space / Click)', 'Fire classic 1993 Shotgun', '#f97316'],
    ['HOLD (Button / Space / Click)', 'Strafe-dodge fireballs & charge PLASMA BLAST', '#38bdf8'],
    ['RED BARRELS & MEDKITS', 'Shoot barrels for chain blasts · Walk into medkits', '#4ade80'],
    ['KEYBOARD (Optional)', 'W A S D or ← → for manual 3D free-roaming', '#fde047'],
  ];
  rows.forEach(([title, desc, col], i) => {
    const y = 17.5 + i * 9.5;
    ctx.fillStyle = 'rgba(255, 255, 255, 0.06)';
    box(ctx, 10, y - 4.0, 108, 8.0, 1.8);
    label(ctx, title, 14, y - 1.4, 3.1, { align: 'left', colour: col, weight: 900 });
    label(ctx, desc, 14, y + 1.8, 2.5, { align: 'left', colour: '#e2e8f0', weight: 600 });
  });
  promptText(ctx, 'PRESS BUTTON OR SPACE TO START', 58.6, 4.3, time);
}

function drawOverlay(ctx, state, time) {
  ctx.fillStyle = state.st === DEAD ? 'rgba(69, 10, 10, 0.88)' : 'rgba(12, 18, 34, 0.90)';
  ctx.fillRect(0, 0, WIDTH, HEIGHT);
  const title = state.st === LEVEL_CLEAR ? 'LEVEL CLEARED!' : state.st === VICTORY ? 'HELL CLEARED!' : 'YOU DIED';
  const col = state.st === DEAD ? '#ef4444' : '#4ade80';
  label(ctx, title, MIDDLE, 14.5, 11.5, { colour: col, italic: true, weight: 900 });
  const lvName = (game && game.levels && game.levels[state.lv]) ? `${game.levels[state.lv].code}: ${game.levels[state.lv].name}` : '';
  label(ctx, lvName, MIDDLE, 25.5, 4.4, { colour: '#fde047', weight: 800 });
  label(ctx, `SCORE  ${state.sc}    ·    KILLS  ${state.kl}`, MIDDLE, 35.5, 5.2, { colour: '#ffffff', weight: 900 });
  if (state.nb) label(ctx, 'NEW HIGH SCORE!', MIDDLE, 44.5, 4.4, { colour: '#fde047', weight: 900 });
  else if (state.bs > 0) label(ctx, `BEST SCORE  ${state.bs}`, MIDDLE, 44.5, 3.8, { colour: '#cbd5e1', weight: 700 });
  if (state.in > 800) {
    promptText(ctx, state.st === LEVEL_CLEAR ? 'PRESS FOR NEXT LEVEL' : 'PRESS TO PLAY AGAIN', 56.5, 4.2, time);
  }
}

function draw(ctx, state, ahead, screen) {
  const time = screen.time;
  if (state.st === TITLE) drawTitle(ctx, state, time);
  else if (state.st === HELP) drawHelp(ctx, time);
  else if (state.st === PLAY) draw3DView(ctx, state, time);
  else drawOverlay(ctx, state, time);
}

export default {
  version: 1,
  hints: 'Tap Space / click / kit button: Shotgun · Hold: Dodge + Plasma · Optional WASD / ← →: free 3D roam · F: full screen',
  setup,
  draw,
};
