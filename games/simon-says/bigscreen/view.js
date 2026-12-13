// Simon Says v2 on the big screen: rapid-fire one-button challenge gauntlet
// inspired by Simon Says, WarioWare, Bop It!, and The Idiot Test.
import { blob, box, clamp, label, noise, shape } from '/draw.js';

const WIDTH = 128;
const HEIGHT = 64;
const MIDDLE = WIDTH / 2;

const TITLE = 0;
const HELP = 1;
const ANNOUNCE = 2;
const PLAY = 3;
const FEEDBACK = 4;
const GAME_OVER = 5;

const CH_TAP_EXACT = 0;
const CH_WATCH_ICON = 1;
const CH_NEVER_ICON = 2;
const CH_SECOND_ICON = 3;
const CH_DONT_CLICK = 4;
const CH_FAKE_OUT = 5;
const CH_HOLD_FILL = 6;
const CH_HOLD_ZONE = 7;
const CH_MASH = 8;
const CH_GREEN_LIGHT = 9;
const CH_STOP_AT = 10;
const CH_TIMING_BAR = 11;

let game = { lives: 3, icons: ['SPIDER', 'MOUNTAIN', 'CROWN', 'ROCKET', 'CACTUS', 'GHOST', 'BOLT', 'SKULL'] };
let lastState = -1;
let lastTime = 0;
let shake = 0;
const sparks = [];

function setup(info) {
  game = info || game;
  lastState = -1;
  shake = 0;
  sparks.length = 0;
}

function burst(x, y, count, colours, speed, life) {
  for (let i = 0; i < count; i++) {
    const angle = Math.random() * Math.PI * 2;
    const push = speed * (0.3 + Math.random() * 0.7);
    sparks.push({
      x, y,
      vx: Math.cos(angle) * push,
      vy: Math.sin(angle) * push - 10,
      age: 0,
      life: life * (0.65 + Math.random() * 0.45),
      size: 0.7 + Math.random() * 0.85,
      colour: colours[i % colours.length],
    });
  }
}

function updateSparks(ctx, dt) {
  for (let i = sparks.length - 1; i >= 0; i--) {
    const s = sparks[i];
    s.age += dt;
    if (s.age >= s.life) {
      sparks.splice(i, 1);
      continue;
    }
    s.x += s.vx * dt;
    s.y += s.vy * dt;
    s.vy += 45 * dt;
    ctx.globalAlpha = 1 - s.age / s.life;
    ctx.fillStyle = s.colour;
    blob(ctx, s.x, s.y, s.size * (1 - 0.4 * s.age / s.life));
  }
  ctx.globalAlpha = 1;
}

// ---------------- Vector Icons (centered at 0,0 in ~20x20 units) ----------------

function drawIcon(ctx, icon, x, y, scale, time) {
  ctx.save();
  ctx.translate(x, y);
  ctx.scale(scale, scale);
  ctx.lineCap = 'round';
  ctx.lineJoin = 'round';

  switch (icon) {
    case 0: { // SPIDER
      const twitch = Math.sin(time * 14) * 0.6;
      ctx.strokeStyle = 'rgba(203, 213, 225, 0.75)';
      ctx.lineWidth = 0.5;
      ctx.beginPath();
      ctx.moveTo(0, -11);
      ctx.lineTo(0, -4);
      ctx.stroke();
      ctx.strokeStyle = '#1e1b4b';
      ctx.lineWidth = 1.25;
      for (const s of [-1, 1]) {
        const legs = [
          [[-2.5, -2.5], [-7.5, -7 + twitch], [-10.5, -4]],
          [[-3, 0], [-9, -1.5 - twitch], [-11, 2.5]],
          [[-3, 2.5], [-8.5, 4 + twitch], [-10, 8.5]],
          [[-2, 4.5], [-6.5, 8 - twitch], [-7, 11]],
        ];
        for (const [a, b, c] of legs) {
          ctx.beginPath();
          ctx.moveTo(a[0] * s, a[1]);
          ctx.lineTo(b[0] * s, b[1]);
          ctx.lineTo(c[0] * s, c[1]);
          ctx.stroke();
        }
      }
      ctx.fillStyle = '#312e81';
      blob(ctx, 0, 4, 4.8, 5.4);
      ctx.fillStyle = '#4c1d95';
      blob(ctx, -1.2, 2.5, 2.2, 2.8);
      ctx.fillStyle = '#1e1b4b';
      blob(ctx, 0, -2.2, 3.6, 3.2);
      ctx.fillStyle = '#ef4444';
      blob(ctx, -1.4, -2.8, 0.95);
      blob(ctx, 1.4, -2.8, 0.95);
      ctx.fillStyle = '#fecaca';
      blob(ctx, -1.6, -3.1, 0.35);
      blob(ctx, 1.2, -3.1, 0.35);
      break;
    }
    case 1: { // MOUNTAIN
      ctx.fillStyle = '#fde047';
      blob(ctx, 6.2, -6.4, 2.4);
      const back = ctx.createLinearGradient(0, -6, 0, 9);
      back.addColorStop(0, '#64748b');
      back.addColorStop(1, '#334155');
      ctx.fillStyle = back;
      shape(ctx, [-2, 8.5, 5.5, -5.2, 11.5, 8.5]);
      ctx.fillStyle = '#f8fafc';
      shape(ctx, [3.2, -0.8, 5.5, -5.2, 7.6, -0.8, 6.0, -1.9, 4.7, -0.6]);

      const front = ctx.createLinearGradient(-11, -9, 5, 9);
      front.addColorStop(0, '#475569');
      front.addColorStop(1, '#1e293b');
      ctx.fillStyle = front;
      shape(ctx, [-11.5, 8.5, -2.8, -8.8, 6.2, 8.5]);
      ctx.fillStyle = '#ffffff';
      shape(ctx, [-6.0, -2.5, -2.8, -8.8, 0.6, -2.3, -1.3, -3.6, -2.8, -1.8, -4.4, -3.4]);
      ctx.fillStyle = '#22c55e';
      box(ctx, -12, 7.8, 24, 1.8, 0.9);
      break;
    }
    case 2: { // CROWN
      const gold = ctx.createLinearGradient(0, -9, 0, 8);
      gold.addColorStop(0, '#fef08a');
      gold.addColorStop(0.55, '#f59e0b');
      gold.addColorStop(1, '#b45309');
      ctx.fillStyle = gold;
      shape(ctx, [-9.5, 6.5, -10.5, -5, -4.5, 0.5, 0, -8.5, 4.5, 0.5, 10.5, -5, 9.5, 6.5]);
      ctx.strokeStyle = '#78350f';
      ctx.lineWidth = 0.7;
      ctx.stroke();
      ctx.fillStyle = '#d97706';
      box(ctx, -9.8, 4.8, 19.6, 3.2, 1.1);
      ctx.fillStyle = '#fef08a';
      for (const [gx, gy] of [[-10.5, -5.4], [0, -8.9], [10.5, -5.4]]) blob(ctx, gx, gy, 1.35);
      ctx.fillStyle = '#ef4444';
      blob(ctx, 0, 6.4, 1.15);
      ctx.fillStyle = '#38bdf8';
      blob(ctx, -5.2, 6.4, 0.95);
      blob(ctx, 5.2, 6.4, 0.95);
      break;
    }
    case 3: { // ROCKET
      const flicker = Math.sin(time * 28) * 1.1;
      ctx.fillStyle = '#f97316';
      shape(ctx, [-3, 5.2, 0, 10.8 + flicker, 3, 5.2]);
      ctx.fillStyle = '#fef08a';
      shape(ctx, [-1.5, 5.2, 0, 8.6 + flicker * 0.6, 1.5, 5.2]);
      ctx.fillStyle = '#ef4444';
      shape(ctx, [-4.5, 1, -9.5, 7, -4, 5.5]);
      shape(ctx, [4.5, 1, 9.5, 7, 4, 5.5]);
      ctx.fillStyle = '#f8fafc';
      ctx.beginPath();
      ctx.moveTo(0, -10.5);
      ctx.quadraticCurveTo(6.2, -3.5, 4.8, 5.4);
      ctx.lineTo(-4.8, 5.4);
      ctx.quadraticCurveTo(-6.2, -3.5, 0, -10.5);
      ctx.fill();
      ctx.fillStyle = '#ef4444';
      shape(ctx, [0, -10.5, -3.5, -5.2, 3.5, -5.2]);
      ctx.fillStyle = '#0284c7';
      blob(ctx, 0, -0.5, 2.5);
      ctx.fillStyle = '#7dd3fc';
      blob(ctx, -0.6, -1.1, 1.0);
      break;
    }
    case 4: { // CACTUS
      ctx.fillStyle = '#15803d';
      box(ctx, -3.2, -9.5, 6.4, 18.2, 3.1);
      box(ctx, -9.6, -4.5, 3.8, 8, 1.9);
      box(ctx, -8.2, 0.6, 6, 3.2, 1.4);
      box(ctx, 5.8, -6.5, 3.8, 9, 1.9);
      box(ctx, 2.4, -0.6, 6, 3.2, 1.4);
      ctx.fillStyle = '#4ade80';
      box(ctx, -1.8, -8.5, 1.8, 15.8, 0.9);
      ctx.fillStyle = '#f472b6';
      blob(ctx, 0, -9.8, 1.8, 1.4);
      ctx.fillStyle = '#fde047';
      blob(ctx, 0, -9.8, 0.7);
      ctx.fillStyle = '#d97706';
      box(ctx, -10, 7.8, 20, 1.8, 0.9);
      break;
    }
    case 5: { // GHOST
      const bob = Math.sin(time * 6) * 0.9;
      ctx.translate(0, bob);
      const body = ctx.createLinearGradient(0, -10, 0, 9);
      body.addColorStop(0, '#ffffff');
      body.addColorStop(1, '#bae6fd');
      ctx.fillStyle = body;
      ctx.beginPath();
      ctx.arc(0, -2.5, 7.6, Math.PI, 0);
      ctx.lineTo(7.6, 6.8);
      ctx.quadraticCurveTo(5.2, 10, 2.5, 6.8);
      ctx.quadraticCurveTo(0, 10, -2.5, 6.8);
      ctx.quadraticCurveTo(-5.2, 10, -7.6, 6.8);
      ctx.closePath();
      ctx.fill();
      ctx.fillStyle = '#0f172a';
      blob(ctx, -2.7, -2.2, 1.4, 1.9);
      blob(ctx, 2.7, -2.2, 1.4, 1.9);
      ctx.fillStyle = '#ffffff';
      blob(ctx, -3.1, -2.8, 0.5);
      blob(ctx, 2.3, -2.8, 0.5);
      ctx.fillStyle = '#38bdf8';
      blob(ctx, 0, 1.8, 1.3, 1.7);
      break;
    }
    case 6: { // BOLT
      const glow = ctx.createRadialGradient(0, 0, 1, 0, 0, 11);
      glow.addColorStop(0, 'rgba(250, 204, 21, 0.55)');
      glow.addColorStop(1, 'rgba(250, 204, 21, 0)');
      ctx.fillStyle = glow;
      blob(ctx, 0, 0, 11);
      const bolt = ctx.createLinearGradient(0, -10, 0, 10);
      bolt.addColorStop(0, '#fef9c3');
      bolt.addColorStop(0.5, '#facc15');
      bolt.addColorStop(1, '#f97316');
      ctx.fillStyle = bolt;
      shape(ctx, [2.2, -10.5, -7.2, 1.2, -0.6, 1.2, -3.2, 10.5, 7.2, -1.4, 0.8, -1.4]);
      ctx.strokeStyle = '#92400e';
      ctx.lineWidth = 0.7;
      ctx.stroke();
      break;
    }
    case 7: { // SKULL
      ctx.fillStyle = '#f8fafc';
      blob(ctx, 0, -2.2, 8.0, 7.2);
      box(ctx, -5.0, 2.8, 10.0, 5.8, 1.8);
      ctx.fillStyle = '#cbd5e1';
      blob(ctx, 3.2, -1.0, 3.4, 5.0);
      ctx.fillStyle = '#0f172a';
      blob(ctx, -3.0, -2.0, 2.1, 2.3);
      blob(ctx, 3.0, -2.0, 2.1, 2.3);
      shape(ctx, [0, 0.6, -1.2, 2.8, 1.2, 2.8]);
      ctx.fillStyle = '#ef4444';
      blob(ctx, -3.0, -2.0, 0.75);
      blob(ctx, 3.0, -2.0, 0.75);
      ctx.fillStyle = '#334155';
      for (const tx of [-2.4, 0, 2.4]) ctx.fillRect(tx - 0.35, 5.4, 0.7, 3.2);
      break;
    }
  }
  ctx.restore();
}

// ---------------- Stage & HUD ----------------

function drawStage(ctx, time) {
  const bg = ctx.createLinearGradient(0, 0, 0, HEIGHT);
  bg.addColorStop(0, '#130b2e');
  bg.addColorStop(0.55, '#251354');
  bg.addColorStop(1, '#0f0a24');
  ctx.fillStyle = bg;
  ctx.fillRect(0, 0, WIDTH, HEIGHT);

  for (let i = 0; i < 3; i++) {
    const cx = 24 + i * 40;
    const sway = Math.sin(time * (0.7 + i * 0.25) + i * 2) * 18;
    const beam = ctx.createLinearGradient(cx, 0, cx + sway, HEIGHT);
    beam.addColorStop(0, i === 1 ? 'rgba(250, 204, 21, 0.12)' : 'rgba(129, 140, 248, 0.12)');
    beam.addColorStop(1, 'rgba(0, 0, 0, 0)');
    ctx.fillStyle = beam;
    shape(ctx, [cx - 4, 0, cx + 4, 0, cx + sway + 22, HEIGHT, cx + sway - 22, HEIGHT]);
  }

  ctx.fillStyle = 'rgba(255, 255, 255, 0.16)';
  for (let i = 0; i < 14; i++) {
    const x = (noise(i) * WIDTH + time * (1.4 + noise(i + 30) * 2)) % WIDTH;
    const y = (noise(i + 60) * HEIGHT + Math.sin(time + i) * 2 + HEIGHT) % HEIGHT;
    blob(ctx, x, y, 0.45 + noise(i + 90) * 0.45);
  }
}

function drawHeart(ctx, x, y, filled) {
  ctx.save();
  ctx.translate(x, y);
  ctx.beginPath();
  ctx.moveTo(0, 1.9);
  ctx.bezierCurveTo(-2.7, -0.3, -2.5, -2.4, 0, -0.9);
  ctx.bezierCurveTo(2.5, -2.4, 2.7, -0.3, 0, 1.9);
  ctx.closePath();
  ctx.fillStyle = filled ? '#ef4444' : 'rgba(255, 255, 255, 0.15)';
  ctx.fill();
  ctx.strokeStyle = filled ? '#fecaca' : 'rgba(255, 255, 255, 0.35)';
  ctx.lineWidth = 0.35;
  ctx.stroke();
  ctx.restore();
}

function promptText(ctx, text, y, size, time) {
  ctx.globalAlpha = 0.65 + 0.35 * Math.sin(time * 5);
  label(ctx, text, MIDDLE, y, size);
  ctx.globalAlpha = 1;
}

function drawHud(ctx, state) {
  ctx.fillStyle = 'rgba(10, 7, 26, 0.78)';
  ctx.fillRect(0, 0, WIDTH, 9.2);
  ctx.fillStyle = 'rgba(255, 255, 255, 0.12)';
  ctx.fillRect(0, 9.2, WIDTH, 0.35);

  label(ctx, `ROUND ${state.rn}`, 3, 4.7, 3.8, { align: 'left', colour: '#fde047', italic: true, weight: 900 });
  label(ctx, `SCORE ${state.sc}`, 44, 4.7, 3.9, { align: 'left', colour: '#ffffff', weight: 900 });
  if (state.sk >= 2) {
    label(ctx, `STREAK x${state.sk}`, 92, 4.7, 3.3, { align: 'center', colour: '#38bdf8', weight: 800 });
  }
  const maxLives = game.lives || 3;
  for (let i = 0; i < maxLives; i++) {
    drawHeart(ctx, WIDTH - 16.5 + i * 5.8, 4.8, i < state.hp);
  }
}

// ---------------- Order Ribbon (distinguishes "SIMON SAYS:" from sneaky fake-outs!) ----------------

function drawOrderHeader(ctx, state, y) {
  const real = Boolean(state.ss);
  const w = 104;
  const x = MIDDLE - w / 2;
  ctx.fillStyle = real ? 'rgba(234, 179, 8, 0.96)' : 'rgba(234, 88, 12, 0.95)';
  box(ctx, x, y, w, 9.0, 2.2);
  ctx.strokeStyle = real ? '#fef08a' : '#fed7aa';
  ctx.lineWidth = 0.55;
  ctx.beginPath();
  ctx.roundRect(x, y, w, 9.0, 2.2);
  ctx.stroke();

  if (real) {
    drawIcon(ctx, 2, x + 6.5, y + 4.5, 0.30, 0);
    label(ctx, `SIMON SAYS:  ${state.o1 || ''}`, MIDDLE + 3.5, y + 4.7, 4.3,
          { colour: '#1e1036', outline: 'none', italic: true, weight: 900 });
  } else {
    label(ctx, `DO THIS NOW:  ${state.o1 || ''}`, MIDDLE, y + 4.7, 4.3,
          { colour: '#ffffff', outline: 'none', italic: true, weight: 900 });
  }
}

// ---------------- Challenge Renderers ----------------

function drawPlay(ctx, state, time) {
  drawHud(ctx, state);
  drawOrderHeader(ctx, state, 11.0);

  // Main stage panel.
  const px = 12;
  const py = 21.8;
  const pw = 104;
  const ph = 34.4;
  ctx.fillStyle = 'rgba(14, 10, 38, 0.85)';
  box(ctx, px, py, pw, ph, 3.2);
  ctx.strokeStyle = 'rgba(167, 139, 250, 0.40)';
  ctx.lineWidth = 0.5;
  ctx.beginPath();
  ctx.roundRect(px, py, pw, ph, 3.2);
  ctx.stroke();

  const cy = py + ph / 2;

  switch (state.kd) {
    case CH_TAP_EXACT:
    case CH_MASH: {
      const done = state.pg || 0;
      const total = Math.max(1, state.tc || 1);
      if (state.kd === CH_MASH) {
        // Rocket inflates & shakes with every mash tap!
        const grow = 0.72 + (done / total) * 0.55;
        const jiggle = done > 0 ? Math.sin(time * 50) * 0.8 : 0;
        drawIcon(ctx, 3, MIDDLE - 22 + jiggle, cy, grow, time);
        label(ctx, `${done} / ${total}`, MIDDLE + 18, cy - 2, 11.5,
              { colour: '#fde047', italic: true, weight: 900 });
        label(ctx, 'MASH!', MIDDLE + 18, cy + 9.5, 4.0, { colour: '#fb923c', weight: 900 });
      } else {
        // Big glowing tap dots!
        const gap = Math.min(18, 72 / total);
        const startX = MIDDLE - ((total - 1) * gap) / 2;
        for (let i = 0; i < total; i++) {
          const lit = i < done;
          ctx.fillStyle = lit ? '#22c55e' : 'rgba(255, 255, 255, 0.12)';
          blob(ctx, startX + i * gap, cy - 2.5, 5.5);
          ctx.strokeStyle = lit ? '#bbf7d0' : '#94a3b8';
          ctx.lineWidth = 0.7;
          ctx.beginPath();
          ctx.arc(startX + i * gap, cy - 2.5, 5.5, 0, Math.PI * 2);
          ctx.stroke();
          label(ctx, String(i + 1), startX + i * gap, cy - 2.3, 4.4,
                { colour: lit ? '#052e16' : '#cbd5e1', outline: 'none', weight: 900 });
        }
        label(ctx, `${done} OF ${total} CLICKS`, MIDDLE, cy + 10.5, 3.6, { colour: '#e2e8f0', weight: 800 });
      }
      break;
    }

    case CH_WATCH_ICON:
    case CH_NEVER_ICON:
    case CH_SECOND_ICON: {
      // Left reference reminder badge so you never forget the target icon.
      const isNever = state.kd === CH_NEVER_ICON;
      ctx.fillStyle = isNever ? 'rgba(127, 29, 29, 0.85)' : 'rgba(20, 83, 45, 0.85)';
      box(ctx, px + 3.5, py + 4.5, 28, 25.4, 2.2);
      ctx.strokeStyle = isNever ? '#ef4444' : '#22c55e';
      ctx.lineWidth = 0.55;
      ctx.beginPath();
      ctx.roundRect(px + 3.5, py + 4.5, 28, 25.4, 2.2);
      ctx.stroke();
      label(ctx, isNever ? 'NEVER!' : state.kd === CH_SECOND_ICON ? '2ND ONE' : 'TARGET',
            px + 17.5, py + 8.0, 2.7, { colour: isNever ? '#fca5a5' : '#86efac', outline: 'none', weight: 900 });
      drawIcon(ctx, state.ti, px + 17.5, py + 17.6, 0.62, time);
      label(ctx, game.icons[state.ti] || '', px + 17.5, py + 26.8, 2.5,
            { colour: '#ffffff', outline: 'none', weight: 800 });

      // Right glossy flashing picture card!
      const cardX = px + 68;
      if (!state.sg) {
        ctx.fillStyle = '#ffffff';
        box(ctx, cardX - 24, py + 2.8, 48, 28.8, 3.0);
        drawIcon(ctx, state.ci, cardX, py + 15.2, 0.98, time);
        label(ctx, game.icons[state.ci] || '', cardX, py + 27.8, 3.8,
              { colour: '#0f172a', outline: 'none', weight: 900 });
        if (state.kd === CH_SECOND_ICON && state.ci === state.ti && state.sn > 0) {
          ctx.fillStyle = state.sn === 2 ? '#22c55e' : '#f59e0b';
          box(ctx, cardX + 10, py + 4.2, 12, 5.8, 1.4);
          label(ctx, `#${state.sn}`, cardX + 16, py + 7.2, 3.4,
                { colour: '#0f172a', outline: 'none', weight: 900 });
        }
      }
      // Step pips underneath.
      const totalSteps = Math.max(1, state.sl || 1);
      for (let i = 0; i < totalSteps; i++) {
        ctx.fillStyle = i < state.si ? '#22c55e' : i === state.si ? '#fde047' : 'rgba(255,255,255,0.2)';
        blob(ctx, cardX - ((totalSteps - 1) * 4.5) / 2 + i * 4.5, py + 33.0, 1.15);
      }
      break;
    }

    case CH_DONT_CLICK:
    case CH_FAKE_OUT: {
      // Big tempting shiny red button bait!
      const pulse = 1 + 0.06 * Math.sin(time * 12);
      ctx.save();
      ctx.translate(MIDDLE, cy);
      ctx.scale(pulse, pulse);
      ctx.fillStyle = '#7f1d1d';
      blob(ctx, 0, 2.0, 14.5, 11.5);
      const red = ctx.createRadialGradient(-3, -3, 1, 0, 0, 13.5);
      red.addColorStop(0, '#fca5a5');
      red.addColorStop(0.35, '#ef4444');
      red.addColorStop(1, '#b91c1c');
      ctx.fillStyle = red;
      blob(ctx, 0, 0, 13.5, 10.5);
      label(ctx, state.kd === CH_DONT_CLICK ? 'PUSH ME!' : 'CLICK!', 0, 0.5, 4.2,
            { colour: '#ffffff', italic: true, weight: 900 });
      ctx.restore();
      break;
    }

    case CH_HOLD_FILL:
    case CH_HOLD_ZONE:
    case CH_TIMING_BAR: {
      const bx = px + 10;
      const bw = pw - 20;
      const by = cy - 4.5;
      const bh = 9.5;
      ctx.fillStyle = 'rgba(255, 255, 255, 0.10)';
      box(ctx, bx, by, bw, bh, 2.4);

      if (state.kd === CH_HOLD_ZONE || state.kd === CH_TIMING_BAR) {
        const zx = bx + bw * state.zs;
        const zw = bw * (state.ze - state.zs);
        ctx.fillStyle = 'rgba(34, 197, 94, 0.45)';
        box(ctx, zx, by - 1.5, zw, bh + 3.0, 1.4);
        ctx.strokeStyle = '#4ade80';
        ctx.lineWidth = 0.65;
        ctx.beginPath();
        ctx.roundRect(zx, by - 1.5, zw, bh + 3.0, 1.4);
        ctx.stroke();
        label(ctx, 'GREEN ZONE', zx + zw / 2, by - 4.2, 2.6, { colour: '#86efac', weight: 900 });
      }

      if (state.kd === CH_TIMING_BAR) {
        const cx = bx + bw * clamp(state.mt, 0, 1);
        ctx.fillStyle = '#fde047';
        box(ctx, cx - 1.6, by - 2.2, 3.2, bh + 4.4, 1.0);
      } else {
        const fw = bw * clamp(state.mt, 0, 1);
        const fillCol = state.kd === CH_HOLD_ZONE
          ? (state.mt >= state.zs && state.mt <= state.ze ? '#22c55e' : state.mt > state.ze ? '#ef4444' : '#38bdf8')
          : '#38bdf8';
        ctx.fillStyle = fillCol;
        if (fw > 0.5) box(ctx, bx, by, fw, bh, 2.2);
      }
      ctx.strokeStyle = 'rgba(255, 255, 255, 0.35)';
      ctx.lineWidth = 0.5;
      ctx.beginPath();
      ctx.roundRect(bx, by, bw, bh, 2.4);
      ctx.stroke();
      label(ctx, state.o2 || '', MIDDLE, by + bh + 6.5, 3.3, { colour: '#cbd5e1', weight: 700 });
      break;
    }

    case CH_GREEN_LIGHT: {
      // Big 3-lamp arcade traffic light!
      ctx.fillStyle = '#1e293b';
      box(ctx, MIDDLE - 28, cy - 10.5, 56, 21, 4.0);
      ctx.strokeStyle = '#475569';
      ctx.lineWidth = 0.7;
      ctx.beginPath();
      ctx.roundRect(MIDDLE - 28, cy - 10.5, 56, 21, 4.0);
      ctx.stroke();

      const lamps = [
        { x: MIDDLE - 17, on: '#ef4444', off: '#450a0a', txt: 'WAIT...' },
        { x: MIDDLE,      on: '#facc15', off: '#422006', txt: 'READY...' },
        { x: MIDDLE + 17, on: '#22c55e', off: '#052e16', txt: 'GO! CLICK!' },
      ];
      lamps.forEach((lamp, idx) => {
        const lit = state.lp === idx;
        if (lit) {
          const glow = ctx.createRadialGradient(lamp.x, cy, 1, lamp.x, cy, 11);
          glow.addColorStop(0, lamp.on);
          glow.addColorStop(1, 'rgba(0,0,0,0)');
          ctx.fillStyle = glow;
          blob(ctx, lamp.x, cy, 11);
        }
        ctx.fillStyle = lit ? lamp.on : lamp.off;
        blob(ctx, lamp.x, cy, 6.2);
      });
      const activeLamp = lamps[clamp(state.lp, 0, 2)];
      label(ctx, activeLamp.txt, MIDDLE, cy + 13.8, 3.4, { colour: activeLamp.on, weight: 900 });
      break;
    }

    case CH_STOP_AT: {
      const atTarget = state.cv === state.tc;
      label(ctx, String(state.cv), MIDDLE, cy - 1.5, 22,
            { colour: atTarget ? '#22c55e' : '#ffffff', italic: true, weight: 900 });
      label(ctx, `CLICK ON  ${state.tc}`, MIDDLE, cy + 12.2, 3.5, { colour: '#fde047', weight: 800 });
      break;
    }
  }

  // Countdown bar along bottom of screen.
  const ratio = state.td > 0 ? clamp(state.tl / state.td, 0, 1) : 0;
  ctx.fillStyle = 'rgba(8, 6, 20, 0.9)';
  box(ctx, px, 58.0, pw, 3.8, 1.4);
  ctx.fillStyle = ratio > 0.5 ? '#22c55e' : ratio > 0.25 ? '#facc15' : '#ef4444';
  if (ratio > 0.01) box(ctx, px + 0.6, 58.6, (pw - 1.2) * ratio, 2.6, 1.0);
}

// ---------------- Other Screens ----------------

function drawTitle(ctx, state, time) {
  const gold = ctx.createLinearGradient(0, 5, 0, 21);
  gold.addColorStop(0, '#fef08a');
  gold.addColorStop(0.5, '#f59e0b');
  gold.addColorStop(1, '#ef4444');
  label(ctx, 'SIMON SAYS', MIDDLE, 12.2, 14.5, { colour: gold, italic: true, weight: 900, outline: '#1e1036' });
  label(ctx, '12 CRAZY ONE-BUTTON CHALLENGES', MIDDLE, 22.4, 3.5, { colour: '#c4b5fd', weight: 800 });

  [0, 1, 2, 3].forEach((ic, idx) => {
    const cx = 25 + idx * 26;
    const cy = 36.5 + Math.sin(time * 3 + idx * 1.3) * 1.8;
    ctx.fillStyle = 'rgba(255, 255, 255, 0.10)';
    box(ctx, cx - 10, cy - 10, 20, 20, 3);
    drawIcon(ctx, ic, cx, cy, 0.72, time);
  });

  if (state.bs > 0) {
    label(ctx, `BEST SCORE ${state.bs}   ·   BEST ROUND ${state.br}`, MIDDLE, 51.2, 3.4,
          { colour: '#fde047', weight: 800 });
  }
  promptText(ctx, 'PRESS BUTTON OR SPACE TO START', 58.2, 4.4, time);
}

function drawHelp(ctx, time) {
  label(ctx, 'HOW TO PLAY', MIDDLE, 7.2, 7.0, { colour: '#fde047', italic: true, weight: 900 });
  const rows = [
    [2, '#fde047', 'Obey "SIMON SAYS:"', 'Click 1x, 2x, mash, hold, or stop on green!'],
    [0, '#22c55e', 'Picture Rules', 'Click when you see Spider · Never click Mountain!'],
    [7, '#f97316', 'Watch for FAKE-OUTS!', 'If it says "DO THIS NOW" (no Simon Says) — DON\'T click!'],
    [6, '#38bdf8', 'Faster Every Round', '3 hearts — how far can you survive?'],
  ];
  rows.forEach(([ic, col, title, desc], i) => {
    const y = 17.5 + i * 9.5;
    ctx.fillStyle = 'rgba(15, 10, 38, 0.78)';
    box(ctx, 8, y - 4.1, 112, 8.2, 1.8);
    drawIcon(ctx, ic, 16.5, y, 0.34, time);
    label(ctx, title, 25, y - 1.5, 3.3, { align: 'left', colour: col, weight: 900 });
    label(ctx, desc, 25, y + 1.8, 2.55, { align: 'left', colour: '#e2e8f0', weight: 600 });
  });
  promptText(ctx, 'PRESS BUTTON OR SPACE TO PLAY', 58.6, 4.4, time);
}

function drawAnnounce(ctx, state, time) {
  drawHud(ctx, state);
  const real = Boolean(state.ss);
  const pop = clamp(state.in / 180, 0, 1);

  ctx.save();
  ctx.translate(MIDDLE, 35.5);
  ctx.scale(0.84 + 0.16 * pop, 0.84 + 0.16 * pop);
  ctx.fillStyle = 'rgba(14, 10, 38, 0.94)';
  box(ctx, -50, -21, 100, 42, 3.6);
  ctx.strokeStyle = real ? '#fde047' : '#f97316';
  ctx.lineWidth = 1.1;
  ctx.beginPath();
  ctx.roundRect(-50, -21, 100, 42, 3.6);
  ctx.stroke();

  if (real) {
    drawIcon(ctx, 2, -26, -13.5, 0.36, time);
    label(ctx, 'SIMON SAYS:', 4, -13.2, 5.2, { colour: '#fde047', italic: true, weight: 900 });
  } else {
    label(ctx, 'DO THIS NOW:', 0, -13.2, 5.2, { colour: '#fb923c', italic: true, weight: 900 });
  }
  label(ctx, state.o1 || '', 0, 1.5, 7.0, { colour: '#ffffff', italic: true, weight: 900 });
  label(ctx, state.o2 || '', 0, 13.0, 3.4, { colour: '#cbd5e1', weight: 700 });
  ctx.restore();

  const remain = clamp(1 - state.in / 1350, 0, 1);
  ctx.fillStyle = 'rgba(255, 255, 255, 0.16)';
  box(ctx, 22, 59.5, 84, 2.2, 1.1);
  ctx.fillStyle = real ? '#fde047' : '#f97316';
  if (remain > 0.01) box(ctx, 22, 59.5, 84 * remain, 2.2, 1.1);
}

function drawFeedback(ctx, state) {
  drawHud(ctx, state);
  const accent = state.ok ? '#22c55e' : '#ef4444';
  ctx.fillStyle = state.ok ? 'rgba(20, 83, 45, 0.92)' : 'rgba(127, 29, 29, 0.92)';
  box(ctx, 18, 15, 92, 42, 3.8);
  ctx.strokeStyle = accent;
  ctx.lineWidth = 1.2;
  ctx.beginPath();
  ctx.roundRect(18, 15, 92, 42, 3.8);
  ctx.stroke();

  label(ctx, state.ok ? 'NICE!' : 'OOPS!', MIDDLE, 26.5, 11.0,
        { colour: state.ok ? '#86efac' : '#fca5a5', italic: true, weight: 900 });
  label(ctx, state.ms || '', MIDDLE, 39.5, 4.8, { colour: '#ffffff', weight: 900 });
  if (state.ok && state.pt > 0) {
    label(ctx, `+${state.pt} PTS`, MIDDLE, 49.5, 4.6, { colour: '#fde047', weight: 900 });
  } else if (!state.ok) {
    label(ctx, `${state.hp} ${state.hp === 1 ? 'HEART' : 'HEARTS'} LEFT`, MIDDLE, 49.5, 3.8,
          { colour: '#fecaca', weight: 800 });
  }
}

function drawGameOver(ctx, state, time) {
  label(ctx, 'GAME OVER', MIDDLE, 12.2, 13.5, { colour: '#ef4444', italic: true, weight: 900 });
  ctx.fillStyle = 'rgba(12, 8, 32, 0.88)';
  box(ctx, 22, 21.5, 84, 27.0, 3.2);
  ctx.strokeStyle = 'rgba(250, 204, 21, 0.55)';
  ctx.lineWidth = 0.6;
  ctx.beginPath();
  ctx.roundRect(22, 21.5, 84, 27.0, 3.2);
  ctx.stroke();

  label(ctx, `SCORE   ${state.sc}`, MIDDLE, 28.0, 6.2, { colour: '#ffffff', weight: 900 });
  label(ctx, `REACHED ROUND ${state.rn}`, MIDDLE, 35.8, 3.8, { colour: '#38bdf8', weight: 800 });
  label(ctx, state.nb ? 'NEW HIGH SCORE!' : `BEST ${state.bs}   ·   BEST ROUND ${state.br}`, MIDDLE, 43.2, 3.9,
        { colour: state.nb ? (Math.sin(time * 10) > 0 ? '#fde047' : '#ffffff') : '#fde047', weight: 900 });

  if (state.in > 900) promptText(ctx, 'PRESS BUTTON OR SPACE TO PLAY AGAIN', 56.8, 4.2, time);
}

function draw(ctx, state, ahead, screen) {
  const time = screen.time;
  const dt = clamp(time - lastTime, 0, 0.1);
  lastTime = time;

  if (state.st !== lastState) {
    if (state.st === FEEDBACK) {
      if (state.ok) burst(MIDDLE, 34, 30, ['#22c55e', '#fde047', '#38bdf8', '#ffffff'], 48, 0.8);
      else shake = 0.28;
    }
    lastState = state.st;
  }

  ctx.save();
  if (shake > 0) {
    shake -= dt;
    ctx.translate((Math.random() - 0.5) * 2.4, (Math.random() - 0.5) * 2.4);
  }
  drawStage(ctx, time);

  if (state.st === TITLE) drawTitle(ctx, state, time);
  else if (state.st === HELP) drawHelp(ctx, time);
  else if (state.st === ANNOUNCE) drawAnnounce(ctx, state, time);
  else if (state.st === PLAY) drawPlay(ctx, state, time);
  else if (state.st === FEEDBACK) drawFeedback(ctx, state);
  else drawGameOver(ctx, state, time);

  updateSparks(ctx, dt);
  ctx.restore();
}

export default {
  version: 2,
  hints: 'Space, Enter, arrow key, click, or kit button: obey SIMON SAYS! · F: full screen',
  setup,
  draw,
};
