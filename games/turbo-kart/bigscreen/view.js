// Turbo Kart on the big screen: draws the race in colour from what the kit reports.
// Everything is placed with the kit's own perspective, in its 128 by 64 units.
import { approach, blob, box, clamp, clock, label, noise, shape } from '/draw.js';

const WIDTH = 128;
const HEIGHT = 64;
const MIDDLE = WIDTH / 2;
const TITLE = 0;
const HELP = 1;
const COUNTDOWN = 2;
const RACE = 3;
const FINISH = 4;
const RESULT = 5;
const CONE = 0;
const OIL = 1;
const BOX = 2;
const PAD = 3;

// Rates copied from the game, to carry its motion on between two reports.
const KART_SLIDE = 5.5;
const RIVAL_SLIDE = 3.6;
const SKYLINE_TURN = 110;

const DEPTH_STEP = 0.1;  // spacing of the road's bend table, in track units
const BEHIND = -0.62;    // things this far behind the kart have left the picture
const SCENERY_GAP = 1.5; // track distance between roadside decorations
const ORDINAL = ['1st', '2nd', '3rd', '4th', '5th', '6th', '7th', '8th', '9th', '10th'];
const PLACE_COLOUR = ['#ffd54a', '#e3e9f0', '#f2a766'];
const BANNER_COLOUR = {
  'TURBO!': '#ffb300', 'SHIELD!': '#5ce1ff', 'GO!': '#7dff6b', 'FINAL LAP!': '#ff6b6b',
  'GOT TURBO!': '#ffe14d', 'GOT SHIELD!': '#7ae8ff', 'BOOST!': '#35e0ff',
};
const SHADOW = 'rgba(0, 0, 0, 0.28)';
const HAZE = [205, 232, 246];
const GRASS_HAZE = [140, 200, 140];
const GRASS = [[98, 186, 76], [84, 170, 66]];
const KERB = [[228, 58, 50], [246, 246, 242]];
const TARMAC = [[98, 102, 116], [90, 94, 108]];
const PAINT = [246, 246, 240];
const DASH = [255, 221, 110];
const PLAYER = { body: '#e8352e', dark: '#9d1c18', helmet: '#fafafa', stripe: '#e8352e', number: '1' };
const RIVALS = [
  { body: '#2b8cf0', dark: '#145aa8', helmet: '#ffd54a', stripe: '#145aa8', number: '2' },
  { body: '#3fb950', dark: '#22763a', helmet: '#ffffff', stripe: '#22763a', number: '3' },
  { body: '#f7c531', dark: '#b07f0c', helmet: '#3a3f4b', stripe: '#f7c531', number: '4' },
  { body: '#a04ee0', dark: '#6524a0', helmet: '#7df0e0', stripe: '#6524a0', number: '5' },
  { body: '#ff8a1f', dark: '#b3540a', helmet: '#2d6cdf', stripe: '#ffffff', number: '6' },
  { body: '#ec4899', dark: '#9d174d', helmet: '#fef08a', stripe: '#ec4899', number: '7' },
  { body: '#14b8a6', dark: '#0f766e', helmet: '#f8fafc', stripe: '#0f766e', number: '8' },
  { body: '#6366f1', dark: '#3730a3', helmet: '#fde047', stripe: '#ffffff', number: '9' },
  { body: '#1f2937', dark: '#090d16', helmet: '#ef4444', stripe: '#ffd54a', number: '10' },
];

let game = null;                // the game's fixed facts
let bend = new Float32Array(2); // how far the road has swung aside at each depth step
let bendSteps = 1;
let farScale = 0;               // where the road is, and where it is heading, at its far end
let farAside = 0;
let farLean = 0;
let turned = 0;                 // how far the skyline has scrolled in total, in kit pixels
let lastSkyline = null;

function setup(info) {
  const view = info.view;
  const kartScale = (view.kartRow - view.horizon) / view.rows;
  game = {
    length: info.length,
    laps: info.laps,
    turbo: info.turbo,
    bends: info.bends,
    track: info.track,
    // The kit draws its horizon line on the row below `horizon`, and a thing standing
    // on a row has its foot on that row's lower edge.
    horizon: view.horizon + 1,
    rows: view.rows,
    kartY: view.kartRow + 1,
    kartZ: Math.pow(kartScale, -1 / view.power),
    half: view.half,
    power: view.power,
    far: view.far,
    reach: view.ahead,
    itemScale: view.itemScale,
    stripe: view.stripe,
    dash: view.dash,
  };
  bendSteps = Math.ceil((view.far - 1) / DEPTH_STEP);
  bend = new Float32Array(bendSteps + 1);
  lastSkyline = null;
}

function wrap(value, size) {
  return ((value % size) + size) % size;
}

function curveAt(at) {
  const { bends, length } = game;
  at = wrap(at, length);
  for (let i = 1; i < bends.length; i++) {
    if (at > bends[i][0]) continue;
    const span = bends[i][0] - bends[i - 1][0];
    const part = span > 0 ? (at - bends[i - 1][0]) / span : 0;
    return bends[i - 1][1] + (bends[i][1] - bends[i - 1][1]) * part;
  }
  return 0;
}

// Works out where the road goes ahead of a kart that is `d` along the track.
function bendRoad(d) {
  let heading = 0;
  let aside = 0;
  bend[0] = 0;
  for (let i = 1; i <= bendSteps; i++) {
    heading += curveAt(d + 1 + (i - 0.5) * DEPTH_STEP - game.kartZ) * DEPTH_STEP;
    aside += heading * DEPTH_STEP;
    bend[i] = aside;
  }
  // The kit runs its road straight up to the horizon past `far`. Here it carries
  // on in the direction it had, which looks better on a bend.
  const nearerScale = Math.pow(game.far - 0.5, -game.power);
  farScale = Math.pow(game.far, -game.power);
  farAside = bend[bendSteps] * game.half * farScale;
  farLean = (farAside - bendAt(game.far - 0.5) * game.half * nearerScale) / (farScale - nearerScale);
}

function bendAt(z) {
  const at = clamp((z - 1) / DEPTH_STEP, 0, bendSteps);
  const index = Math.min(Math.floor(at), bendSteps - 1);
  return bend[index] + (bend[index + 1] - bend[index]) * (at - index);
}

// Where something `ahead` of the kart and `across` the road stands in the picture.
function place(ahead, across) {
  const z = ahead + game.kartZ;
  const scale = Math.pow(z, -game.power);
  return {
    x: MIDDLE + (bendAt(z) + across) * game.half * scale,
    y: game.horizon + game.rows * scale,
    scale,
  };
}

// The game's skyline position wraps round; this follows it without the jumps.
function followSkyline(state) {
  if (lastSkyline !== null) {
    let moved = state.hl - lastSkyline;
    if (moved > WIDTH / 2) moved -= WIDTH;
    if (moved < -WIDTH / 2) moved += WIDTH;
    turned += moved;
  }
  lastSkyline = state.hl;
}

// The game as it is `ahead` seconds after its last report.
function predict(state, ahead) {
  const racing = state.st === RACE ? ahead : 0;
  const rolling = state.st === TITLE || state.st === RACE || state.st === FINISH ? ahead : 0;
  const rivalsRolling = state.st === RACE || state.st === FINISH ? ahead : 0;
  const d = state.d + state.v * rolling;
  return {
    d,
    x: approach(state.x, state.ln ? 0.5 : -0.5, KART_SLIDE * rolling),
    turned: turned + curveAt(state.d) * state.v * rolling * SKYLINE_TURN,
    turbo: Math.max(0, state.tb - racing),
    pad: Math.max(0, state.pd - racing),
    spin: Math.max(0, state.sp - racing),
    safe: Math.max(0, state.sf - racing),
    seconds: state.rt + racing,
    inState: state.in + ahead * 1000,
    rivals: state.r.map(([dist, speed, x, lane, stunned]) => ({
      ahead: dist + speed * rivalsRolling - d,
      x: approach(x, lane ? 0.5 : -0.5, RIVAL_SLIDE * rivalsRolling),
      stunned: stunned > 0,
    })),
  };
}

// ---------------- Sky and ground ----------------

// A zigzag between 0 and 1 that peaks once for every 1 that `value` grows.
function ridge(value) {
  const part = value - Math.floor(value);
  return 1 - Math.abs(part * 2 - 1);
}

// Fills a silhouette standing on the horizon, `height(x)` tall.
function skyline(ctx, height) {
  ctx.beginPath();
  ctx.moveTo(0, game.horizon + 1);
  for (let x = 0; x <= WIDTH; x += 0.5) ctx.lineTo(x, game.horizon - height(x));
  ctx.lineTo(WIDTH, game.horizon + 1);
  ctx.closePath();
  ctx.fill();
}

function drawSky(ctx, turn, time) {
  const horizon = game.horizon;
  const sky = ctx.createLinearGradient(0, 0, 0, horizon);
  sky.addColorStop(0, '#1e6fd2');
  sky.addColorStop(0.55, '#62b2ec');
  sky.addColorStop(1, '#cfeefc');
  ctx.fillStyle = sky;
  ctx.fillRect(0, 0, WIDTH, horizon + 1);

  const sunX = wrap(120 - turn * 0.5, 256) - 64;
  const glow = ctx.createRadialGradient(sunX, 8, 1, sunX, 8, 20);
  glow.addColorStop(0, 'rgba(255, 250, 210, 0.95)');
  glow.addColorStop(0.2, 'rgba(255, 244, 180, 0.55)');
  glow.addColorStop(1, 'rgba(255, 244, 180, 0)');
  ctx.fillStyle = glow;
  blob(ctx, sunX, 8, 20);
  ctx.fillStyle = '#fffbe0';
  blob(ctx, sunX, 8, 3.6);

  ctx.fillStyle = 'rgba(255, 255, 255, 0.88)';
  for (let i = 0; i < 6; i++) {
    const x = wrap(i * 41 + noise(i) * 20 - turn * 0.35 - time * 0.5, 246) - 40;
    const y = 3.5 + noise(i + 20) * 7;
    const size = 0.7 + noise(i + 40) * 0.6;
    blob(ctx, x, y, 7 * size, 1.9 * size);
    blob(ctx, x - 3 * size, y - 1.2 * size, 3.2 * size, 2 * size);
    blob(ctx, x + 2 * size, y - 1.8 * size, 3.8 * size, 2.4 * size);
  }

  const mountains = ctx.createLinearGradient(0, horizon - 15, 0, horizon);
  mountains.addColorStop(0, '#6f93c9');
  mountains.addColorStop(1, '#b5d2ea');
  ctx.fillStyle = mountains;
  skyline(ctx, (x) => {
    const at = x + turn * 0.5;
    return 3 + 7 * ridge(at / 47 + 0.2) + 3 * ridge(at / 19 + 0.6) + 1.2 * ridge(at / 7.3);
  });

  // The same hills as on the kit's screen.
  const hills = ctx.createLinearGradient(0, horizon - 8, 0, horizon);
  hills.addColorStop(0, '#2f8f4a');
  hills.addColorStop(1, '#55b05a');
  ctx.fillStyle = hills;
  skyline(ctx, (x) => {
    const angle = (x + turn) * (2 * Math.PI / WIDTH);
    return clamp(4 + 2.5 * Math.sin(2 * angle) + 1.5 * Math.sin(5 * angle + 1.3) + Math.sin(9 * angle + 0.4), 0, 8);
  });
}

// A colour between `from` and `to`, faded towards the mist of the distance.
function shade(from, to, amount, haze, mist = HAZE) {
  const keep = 1 - haze;
  const red = (from[0] + (to[0] - from[0]) * amount) * keep + mist[0] * haze;
  const green = (from[1] + (to[1] - from[1]) * amount) * keep + mist[1] * haze;
  const blue = (from[2] + (to[2] - from[2]) * amount) * keep + mist[2] * haze;
  return `rgb(${red | 0},${green | 0},${blue | 0})`;
}

// How much of the distant mist covers something at depth z.
function hazeAt(z) {
  return clamp((z - 2.5) / 16, 0, 1) * 0.6;
}

// The road in the picture at depth z: its row, its middle and its half-width.
function roadAt(z) {
  const scale = Math.pow(z, -game.power);
  const aside = z > game.far ? farAside + farLean * (scale - farScale) : bendAt(z) * game.half * scale;
  return { y: game.horizon + game.rows * scale, centre: MIDDLE + aside, half: game.half * scale, scale };
}

// A fill of one colour that fades into the mist towards the horizon.
function fading(ctx, colour, mist = HAZE) {
  const { horizon, rows, power } = game;
  const fill = ctx.createLinearGradient(0, horizon, 0, HEIGHT);
  fill.addColorStop(0, shade(colour, colour, 0, hazeAt(Infinity), mist));
  for (const z of [14, 10, 7, 5, 3.5, 2.5]) {
    fill.addColorStop(rows * Math.pow(z, -power) / (HEIGHT - horizon), shade(colour, colour, 0, hazeAt(z), mist));
  }
  return fill;
}

// Draws the grass and the road. Stripes change colour on whole rows of screen
// pixels and the edges are smooth shapes, so the picture is sharp at any size.
function drawGround(ctx, screen, d) {
  const { horizon, rows, power, far, kartZ, stripe, dash, length, laps } = game;
  const px = screen.scale;
  const rowOf = (z) => Math.round(screen.top + (horizon + rows * Math.pow(z, -power)) * px);
  // Stripes only a few rows of pixels thick would flicker, so with distance they
  // fade into one colour instead. This is 1 for a clear stripe and 0 for none.
  const crispness = (size, z) => clamp((size * power * rows * px / Math.pow(z, 1 + power) - 1.5) / 3, 0, 1);
  const nearest = d + 1 - kartZ; // the track position at the bottom edge of the picture

  const bands = [];
  for (let k = Math.floor(nearest / stripe); ; k++) {
    const zNear = Math.max(1, k * stripe - d + kartZ);
    const zFar = (k + 1) * stripe - d + kartZ;
    const crisp = crispness(stripe, (zNear + zFar) / 2);
    if (zFar > far || crisp <= 0) break;
    bands.push({
      top: rowOf(zFar),
      bottom: rowOf(zNear),
      amount: (k & 1 ? 0.5 : -0.5) * crisp + 0.5,
      haze: hazeAt((zNear + zFar) / 2),
    });
  }
  const stripes = (pair, mist) => {
    ctx.save();
    ctx.setTransform(1, 0, 0, 1, 0, 0);
    for (const band of bands) {
      ctx.fillStyle = shade(pair[0], pair[1], band.amount, band.haze, mist);
      ctx.fillRect(screen.left, band.top, WIDTH * px, band.bottom - band.top);
    }
    ctx.restore();
  };

  // The road's course down the picture, sampled every two rows of screen pixels.
  const samples = [];
  for (let y = horizon; ; y = Math.min(y + 2 / px, HEIGHT)) {
    const scale = (y - horizon) / rows;
    samples.push(roadAt(scale > 0 ? Math.pow(scale, -1 / power) : Infinity));
    if (y >= HEIGHT) break;
  }
  // The shape between two lines that follow the road, each given by how far it
  // is from the middle of the road.
  const ribbon = (left, right) => {
    const path = new Path2D();
    path.moveTo(samples[0].centre + left(samples[0]), samples[0].y);
    for (let i = 1; i < samples.length; i++) path.lineTo(samples[i].centre + left(samples[i]), samples[i].y);
    for (let i = samples.length - 1; i >= 0; i--) path.lineTo(samples[i].centre + right(samples[i]), samples[i].y);
    path.closePath();
    return path;
  };
  const middle = (pair) => pair[0].map((value, i) => (value + pair[1][i]) / 2);
  const roadEdge = (at) => at.half;
  const kerbEdge = (at) => at.half + Math.max(5 * at.scale, 1 / px);
  const lineOuter = (at) => at.half - 1.6 * at.scale;
  const lineInner = (at) => lineOuter(at) - Math.max(1.3 * at.scale, 0.6 / px);

  ctx.fillStyle = fading(ctx, middle(GRASS), GRASS_HAZE);
  ctx.fillRect(0, horizon, WIDTH, HEIGHT - horizon);
  stripes(GRASS, GRASS_HAZE);
  for (const [pair, edge] of [[KERB, kerbEdge], [TARMAC, roadEdge]]) {
    const path = ribbon((at) => -edge(at), edge);
    ctx.save();
    ctx.fillStyle = fading(ctx, middle(pair));
    ctx.fill(path);
    ctx.clip(path);
    stripes(pair, HAZE);
    ctx.restore();
  }
  ctx.fillStyle = fading(ctx, PAINT);
  ctx.fill(ribbon((at) => -lineOuter(at), (at) => -lineInner(at)));
  ctx.fill(ribbon(lineInner, lineOuter));

  // The dashes down the middle.
  for (let k = Math.floor(nearest / (dash * 2)); ; k++) {
    const zNear = Math.max(1, k * dash * 2 - d + kartZ);
    const zFar = k * dash * 2 + dash - d + kartZ;
    if (zFar <= 1) continue;
    const crisp = crispness(dash, (zNear + zFar) / 2);
    if (zFar > far || crisp <= 0) break;
    const near = roadAt(zNear);
    const end = roadAt(zFar);
    const nearWidth = Math.max(near.scale, 0.4 / px);
    const endWidth = Math.max(end.scale, 0.4 / px);
    ctx.globalAlpha = crisp;
    ctx.fillStyle = shade(DASH, DASH, 0, hazeAt((zNear + zFar) / 2));
    shape(ctx, [near.centre - nearWidth, near.y, near.centre + nearWidth, near.y,
                end.centre + endWidth, end.y, end.centre - endWidth, end.y]);
  }
  ctx.globalAlpha = 1;

  // The chequered line at the start of every lap: two rows of twelve squares.
  for (let lap = 0; lap <= laps; lap++) {
    const z = lap * length - d + kartZ;
    if (z + 0.8 <= 1 || z > far) continue;
    const edges = [roadAt(Math.max(z, 0.5)), roadAt(Math.max(z + 0.4, 0.5)), roadAt(Math.max(z + 0.8, 0.5))];
    const square = (from, to, a, b) => shape(ctx, [
      from.centre + a * from.half, from.y, from.centre + b * from.half, from.y,
      to.centre + b * to.half, to.y, to.centre + a * to.half, to.y,
    ]);
    ctx.fillStyle = shade(PAINT, PAINT, 0, hazeAt(z));
    square(edges[0], edges[2], -1, 1);
    ctx.fillStyle = shade([24, 26, 34], PAINT, 0, hazeAt(z));
    for (let i = 0; i < 12; i++) square(edges[i & 1], edges[(i & 1) + 1], i / 6 - 1, (i + 1) / 6 - 1);
  }
}

// ---------------- Karts, track items and scenery ----------------
// Each is drawn standing on (0, 0) at the size it has right next to the kart.

// `turn` squeezes the kart sideways: 1 is seen from behind, 0 is side on.
function drawKart(ctx, paint, lean, turn) {
  ctx.fillStyle = SHADOW;
  blob(ctx, 0, -0.2, 11.5, 2);
  ctx.save();
  ctx.rotate(lean);
  ctx.scale(Math.abs(turn) < 0.1 ? 0.1 : turn, 1);
  ctx.fillStyle = '#1b1d24';
  box(ctx, -10.5, -8.2, 4.4, 8.2, 1.3);
  box(ctx, 6.1, -8.2, 4.4, 8.2, 1.3);
  ctx.fillStyle = '#3a3e4a';
  for (let i = 0; i < 3; i++) {
    box(ctx, -10, -7.1 + i * 2.4, 3.4, 0.7, 0.3);
    box(ctx, 6.6, -7.1 + i * 2.4, 3.4, 0.7, 0.3);
  }
  ctx.fillStyle = '#2a2d36';
  box(ctx, -7, -4.8, 14, 1.8, 0.5);
  ctx.fillStyle = paint.body;
  box(ctx, -6.6, -9.8, 13.2, 8.2, 2.2);
  ctx.fillStyle = 'rgba(255, 255, 255, 0.22)';
  box(ctx, -5.4, -9.2, 10.8, 1.5, 0.75);
  ctx.fillStyle = paint.dark;
  box(ctx, -7.3, -3.5, 14.6, 2.5, 1);
  ctx.fillStyle = '#a4aab8';
  blob(ctx, -2.7, -2.3, 1.15);
  blob(ctx, 2.7, -2.3, 1.15);
  ctx.fillStyle = '#17181d';
  blob(ctx, -2.7, -2.3, 0.65);
  blob(ctx, 2.7, -2.3, 0.65);
  ctx.fillStyle = '#ffffff';
  box(ctx, -2.3, -7.6, 4.6, 3.5, 0.7);
  label(ctx, paint.number, 0, -5.75, 3.3, { colour: '#1b1d24', outline: 'none', weight: 900 });
  ctx.fillStyle = '#2b2e38';
  box(ctx, -3.7, -12.4, 7.4, 3.8, 1.4);
  ctx.fillStyle = paint.helmet;
  blob(ctx, 0, -12.7, 3.3, 3.1);
  ctx.fillStyle = paint.stripe;
  box(ctx, -0.7, -15.8, 1.4, 4.6, 0.6);
  ctx.fillStyle = paint.dark;
  box(ctx, -8.7, -11, 17.4, 1.7, 0.6);
  box(ctx, -9, -11.8, 1.4, 3.6, 0.4);
  box(ctx, 7.6, -11.8, 1.4, 3.6, 0.4);
  ctx.restore();
}

// The glow of the exhausts while a boost lasts.
function drawBoost(ctx, time, turbo) {
  for (const x of [-2.7, 2.7]) {
    const size = (turbo ? 3.4 : 2.4) * (0.75 + 0.5 * noise(Math.floor(time * 30) + (x > 0 ? 7 : 0)));
    const glow = ctx.createRadialGradient(x, -2.3, 0.2, x, -2.3, size);
    glow.addColorStop(0, '#ffffff');
    glow.addColorStop(0.35, turbo ? 'rgba(90, 215, 255, 0.95)' : 'rgba(255, 190, 80, 0.95)');
    glow.addColorStop(1, turbo ? 'rgba(40, 120, 255, 0)' : 'rgba(255, 90, 20, 0)');
    ctx.fillStyle = glow;
    blob(ctx, x, -2.3, size);
  }
}

function drawShield(ctx, time) {
  ctx.fillStyle = 'rgba(110, 225, 255, 0.16)';
  blob(ctx, 0, -7.5, 13.5);
  ctx.strokeStyle = 'rgba(140, 235, 255, 0.9)';
  ctx.lineWidth = 0.8;
  ctx.beginPath();
  ctx.arc(0, -7.5, 13.5, 0, Math.PI * 2);
  ctx.stroke();
  ctx.strokeStyle = 'rgba(255, 255, 255, 0.85)';
  ctx.lineWidth = 1.1;
  ctx.beginPath();
  ctx.arc(0, -7.5, 11.6, time * 3, time * 3 + 0.9);
  ctx.stroke();
}

// Stars circling over a kart that has been knocked about.
function drawStars(ctx, time) {
  ctx.fillStyle = '#ffe14d';
  for (let i = 0; i < 3; i++) {
    const angle = time * 9 + i * (Math.PI * 2 / 3);
    const x = Math.cos(angle) * 8;
    const y = -19 + Math.sin(angle) * 2.2;
    const points = [];
    for (let corner = 0; corner < 10; corner++) {
      const reach = corner & 1 ? 0.75 : 1.8;
      const at = corner * Math.PI / 5 - Math.PI / 2;
      points.push(x + Math.cos(at) * reach, y + Math.sin(at) * reach);
    }
    shape(ctx, points);
  }
}

function drawCone(ctx) {
  ctx.fillStyle = SHADOW;
  blob(ctx, 0, 0, 6.4, 1.5);
  ctx.fillStyle = '#c2410c';
  box(ctx, -5.5, -2.4, 11, 2.4, 0.7);
  ctx.fillStyle = '#ff7a1a';
  shape(ctx, [-4.1, -2.2, -1, -11, 1, -11, 4.1, -2.2]);
  ctx.fillStyle = '#fff7ed';
  shape(ctx, [-3.25, -4.6, -2.4, -7, 2.4, -7, 3.25, -4.6]);
  ctx.fillStyle = 'rgba(255, 255, 255, 0.28)';
  shape(ctx, [-1, -11, -0.2, -11, -1.6, -2.2, -4.1, -2.2]);
}

function drawOil(ctx) {
  ctx.fillStyle = '#17121f';
  blob(ctx, 0, 0, 10.5, 3.7);
  blob(ctx, -7.5, 1.4, 4, 1.8);
  blob(ctx, 7, -1.2, 4.5, 1.9);
  ctx.fillStyle = 'rgba(150, 110, 255, 0.55)';
  blob(ctx, -2.5, -0.6, 4.2, 1.1, -0.1);
  ctx.fillStyle = 'rgba(80, 220, 210, 0.5)';
  blob(ctx, 3.2, 0.8, 3, 0.8, 0.1);
  ctx.fillStyle = 'rgba(255, 255, 255, 0.6)';
  blob(ctx, -4.5, -1.4, 1.6, 0.45, -0.2);
}

// A mystery box, 13 across, floating with its underside on (0, 0).
function drawBox(ctx, time) {
  const glow = ctx.createRadialGradient(0, -6.5, 2, 0, -6.5, 13);
  glow.addColorStop(0, 'rgba(255, 232, 130, 0.6)');
  glow.addColorStop(1, 'rgba(255, 232, 130, 0)');
  ctx.fillStyle = glow;
  blob(ctx, 0, -6.5, 13);
  const body = ctx.createLinearGradient(-6.5, -13, 6.5, 0);
  body.addColorStop(0, '#ffe45c');
  body.addColorStop(0.5, '#ff9f1c');
  body.addColorStop(1, '#ff5d8f');
  ctx.fillStyle = body;
  box(ctx, -6.5, -13, 13, 13, 2.6);
  ctx.strokeStyle = `rgba(255, 252, 235, ${0.65 + 0.35 * Math.sin(time * 9)})`;
  ctx.lineWidth = 0.9;
  ctx.beginPath();
  ctx.roundRect(-5.9, -12.4, 11.8, 11.8, 2.2);
  ctx.stroke();
  label(ctx, '?', 0, -6.1, 10, { outline: 'rgba(125, 50, 0, 0.9)', weight: 900 });
}

// A boost pad, 21 across: arrows on the road that light up one after the other.
function drawPad(ctx, time) {
  ctx.fillStyle = 'rgba(16, 26, 56, 0.5)';
  box(ctx, -10.5, -11.4, 21, 11.4, 2);
  const lit = Math.floor(time * 9) % 3;
  for (let i = 0; i < 3; i++) {
    const y = -0.5 - i * 2.9;
    ctx.fillStyle = i === lit ? '#ffffff' : '#35e0ff';
    shape(ctx, [-9.5, y, 0, y - 3.2, 9.5, y, 9.5, y - 1.9, 0, y - 5.1, -9.5, y - 1.9]);
  }
}

function drawPine(ctx) {
  ctx.fillStyle = SHADOW;
  blob(ctx, 0, 0, 9, 1.8);
  ctx.fillStyle = '#6b4a2b';
  ctx.fillRect(-1.6, -9, 3.2, 9);
  for (const [halfWidth, base, tip] of [[11, -6, -22], [9, -16, -32], [6.5, -26, -42]]) {
    ctx.fillStyle = '#1f7a3e';
    shape(ctx, [-halfWidth, base, 0, tip, halfWidth, base]);
    ctx.fillStyle = '#2f9e52';
    shape(ctx, [-halfWidth, base, 0, tip, -halfWidth * 0.15, base]);
  }
}

function drawTree(ctx) {
  ctx.fillStyle = SHADOW;
  blob(ctx, 0, 0, 10, 2);
  ctx.fillStyle = '#7a5230';
  ctx.fillRect(-1.8, -17, 3.6, 17);
  ctx.fillStyle = '#2e8b3d';
  blob(ctx, 0, -26, 11.5, 10.5);
  blob(ctx, -7, -20, 7.5, 6.5);
  blob(ctx, 7.5, -21, 7, 6);
  ctx.fillStyle = '#4fb356';
  blob(ctx, -3, -29, 6.5, 5.5);
  blob(ctx, 5, -24, 3.6, 3);
}

function drawBush(ctx) {
  ctx.fillStyle = SHADOW;
  blob(ctx, 0, 0, 9, 1.6);
  ctx.fillStyle = '#2f8f45';
  blob(ctx, -4.5, -3.6, 4.8, 4);
  blob(ctx, 1.5, -4.8, 5.8, 5);
  blob(ctx, 6.5, -3, 4, 3.2);
  ctx.fillStyle = '#58b860';
  blob(ctx, 0.5, -6.2, 3.2, 2.4);
}

function drawRock(ctx) {
  ctx.fillStyle = SHADOW;
  blob(ctx, 0, 0, 7.5, 1.4);
  ctx.fillStyle = '#8b90a0';
  shape(ctx, [-6.5, 0, -5, -4.5, -1.5, -7, 3.5, -6, 6.5, -2.5, 6, 0]);
  ctx.fillStyle = '#a9aebc';
  shape(ctx, [-5, -4.5, -1.5, -7, 0.5, -4, -3, -2.5]);
}

// The arch over the start line, tall enough for the karts to pass under.
function drawGantry(ctx) {
  const post = game.half + 9;
  const width = post * 2 + 6;
  ctx.fillStyle = '#353c4a';
  box(ctx, -post - 2, -62, 4, 62, 1);
  box(ctx, post - 2, -62, 4, 62, 1);
  ctx.fillStyle = '#f4f4f0';
  ctx.fillRect(-width / 2, -68, width, 12);
  ctx.fillStyle = '#1a1d26';
  const square = width / 24;
  for (let i = 0; i < 24; i++) ctx.fillRect(-width / 2 + i * square, i & 1 ? -62 : -68, square, 6);
  ctx.strokeStyle = '#353c4a';
  ctx.lineWidth = 1;
  ctx.strokeRect(-width / 2, -68, width, 12);
}

// ---------------- The scene ----------------

function drawThing(ctx, thing, time) {
  const spot = place(thing.ahead, thing.across);
  ctx.save();
  ctx.translate(spot.x, spot.y);
  ctx.scale(spot.scale, spot.scale);
  // Things come into view gently instead of popping up.
  ctx.globalAlpha = clamp((thing.limit - thing.ahead) / 1.2, 0, 1);
  if (thing.gantry) {
    drawGantry(ctx);
  } else if (thing.rival !== undefined) {
    if (thing.stunned) ctx.globalAlpha *= Math.sin(time * 30) > 0 ? 1 : 0.35;
    drawKart(ctx, RIVALS[thing.rival % RIVALS.length], thing.stunned ? Math.sin(time * 22) * 0.12 : 0, 1);
    if (thing.stunned) drawStars(ctx, time);
  } else if (thing.scenery !== undefined) {
    ctx.scale(0.8 + noise(thing.seed + 5) * 0.5, 0.8 + noise(thing.seed + 6) * 0.5);
    if (thing.scenery < 0.45) drawPine(ctx);
    else if (thing.scenery < 0.75) drawTree(ctx);
    else if (thing.scenery < 0.92) drawBush(ctx);
    else drawRock(ctx);
  } else if (thing.item === CONE) {
    ctx.scale(game.itemScale, game.itemScale);
    drawCone(ctx);
  } else if (thing.item === OIL) {
    drawOil(ctx);
  } else if (thing.item === BOX) {
    ctx.fillStyle = SHADOW;
    blob(ctx, 0, 0, 7, 1.5);
    ctx.translate(0, -5 + Math.sin(time * 4 + thing.seed) * 1.2);
    ctx.scale(game.itemScale, game.itemScale);
    drawBox(ctx, time);
  } else {
    // The kit draws its boost pad lying across its place on the road.
    ctx.translate(0, 7);
    ctx.scale(game.itemScale, game.itemScale);
    drawPad(ctx, time);
  }
  ctx.restore();
}

function drawPlayer(ctx, state, now, time) {
  const spinning = now.spin > 0;
  const lane = state.ln ? 0.5 : -0.5;
  ctx.save();
  ctx.translate(place(0, now.x).x + (spinning ? Math.sin(time * 40) * 1.2 : 0), game.kartY);
  if (!spinning && now.safe > 0) ctx.globalAlpha = Math.sin(time * 28) > 0 ? 1 : 0.4;
  drawKart(ctx, PLAYER, clamp((lane - now.x) * 0.3, -0.14, 0.14), spinning ? Math.cos(time * 16) : 1);
  ctx.globalAlpha = 1;
  if (!spinning && (now.turbo > 0 || now.pad > 0)) drawBoost(ctx, time, now.turbo > 0);
  if (state.sh) drawShield(ctx, time);
  if (spinning) drawStars(ctx, time);
  ctx.restore();
}

function drawScene(ctx, state, now, screen, traffic) {
  const { track, laps, length, reach, far, kartZ } = game;
  const time = screen.time;
  bendRoad(now.d);
  drawSky(ctx, now.turned, time);
  drawGround(ctx, screen, now.d);

  const flat = [];     // lying on the road, so under everything else
  const standing = [];
  if (traffic) {
    for (let lap = state.lap; lap <= state.lap + 1 && lap < laps; lap++) {
      for (let i = 0; i < track.length; i++) {
        const [at, lane, item, fromLap] = track[i];
        if (fromLap > lap + 1 || (state.u[lap] >>> i) & 1) continue;
        const ahead = lap * length + at - now.d;
        if (ahead < BEHIND || ahead > reach) continue;
        const across = lane ? 0.5 : -0.5;
        const thing = { ahead, across, item, seed: i, limit: reach };
        if (item === OIL || item === PAD) flat.push(thing);
        // What the kart has just driven through is not drawn on top of it.
        else if (ahead >= -0.05 || Math.abs(across - now.x) > 0.6) standing.push(thing);
      }
    }
    now.rivals.forEach((rival, i) => {
      if (rival.ahead < BEHIND || rival.ahead > reach) return;
      standing.push({ ahead: rival.ahead, across: rival.x, rival: i, stunned: rival.stunned, limit: reach });
    });
  }
  for (let lap = 0; lap <= laps; lap++) {
    const ahead = lap * length - now.d;
    if (ahead > BEHIND && ahead <= reach) standing.push({ ahead, across: 0, gantry: true, limit: reach });
  }
  // Trees, bushes and rocks along both sides, the same on every lap.
  const sceneryReach = far - kartZ - 0.05;
  const slots = Math.round(length / SCENERY_GAP);
  for (let slot = Math.floor((now.d - 1) / SCENERY_GAP); slot * SCENERY_GAP - now.d < sceneryReach; slot++) {
    for (let side = -1; side <= 1; side += 2) {
      const seed = wrap(slot, slots) * 8 + (side > 0 ? 4 : 0);
      if (noise(seed) < 0.18) continue;
      const ahead = slot * SCENERY_GAP + noise(seed + 1) * 0.9 - now.d;
      if (ahead < 0.2 || ahead > sceneryReach) continue;
      standing.push({
        ahead, across: side * (1.42 + noise(seed + 2)), scenery: noise(seed + 3), seed, limit: sceneryReach,
      });
    }
  }

  const farthestFirst = (a, b) => b.ahead - a.ahead;
  flat.sort(farthestFirst);
  standing.sort(farthestFirst);
  for (const thing of flat) drawThing(ctx, thing, time);
  let kartDrawn = false;
  for (const thing of standing) {
    if (!kartDrawn && thing.ahead < 0) {
      drawPlayer(ctx, state, now, time);
      kartDrawn = true;
    }
    drawThing(ctx, thing, time);
  }
  if (!kartDrawn) drawPlayer(ctx, state, now, time);
}

// Streaks rushing past while the turbo lasts.
function drawSpeedLines(ctx, time) {
  ctx.strokeStyle = 'rgba(255, 255, 255, 0.4)';
  ctx.lineWidth = 0.45;
  ctx.beginPath();
  for (let i = 0; i < 16; i++) {
    const seed = i * 17 + Math.floor(time * 24) * 101;
    const angle = noise(seed) * Math.PI * 2;
    const from = 24 + noise(seed + 1) * 22;
    const to = from + 8 + noise(seed + 2) * 16;
    ctx.moveTo(MIDDLE + Math.cos(angle) * from * 1.6, 27 + Math.sin(angle) * from * 0.8);
    ctx.lineTo(MIDDLE + Math.cos(angle) * to * 1.6, 27 + Math.sin(angle) * to * 0.8);
  }
  ctx.stroke();
}

// ---------------- Writing on top ----------------

function drawHud(ctx, state, now, time) {
  label(ctx, `LAP ${Math.min(state.lap + 1, game.laps)}/${game.laps}`, 3, 5, 5.4, { align: 'left' });
  label(ctx, ORDINAL[state.pl - 1] || `${state.pl}th`, WIDTH - 3, 5.6, 7,
        { align: 'right', colour: PLACE_COLOUR[state.pl - 1] || '#ffffff', italic: true });
  if (now.turbo > 0) {
    label(ctx, 'TURBO', MIDDLE, 4.6, 5.4, { colour: Math.sin(time * 20) > 0 ? '#ffe14d' : '#ff9f1c', italic: true });
    ctx.fillStyle = 'rgba(6, 10, 22, 0.75)';
    box(ctx, MIDDLE - 13, 8.4, 26, 2.2, 1.1);
    ctx.fillStyle = '#ffb300';
    box(ctx, MIDDLE - 12.5, 8.9, 25 * clamp(now.turbo / game.turbo, 0, 1), 1.2, 0.6);
  } else {
    label(ctx, clock(now.seconds * 1000), MIDDLE, 5, 5.4);
  }

  // Saved power item slot (Mario Kart style) under the lap counter.
  const pw = state.pw || 0;
  const b2Pin = state.b2 !== undefined ? state.b2 : -1;
  const b2Label = b2Pin >= 0 ? `BTN 2 (D${b2Pin})` : 'BTN 2 / W';
  if (pw > 0) {
    const isTurbo = pw === 1;
    const accent = isTurbo ? '#ffb300' : '#5ce1ff';
    const pulse = 0.78 + 0.22 * Math.sin(time * 10);
    ctx.fillStyle = 'rgba(8, 12, 28, 0.88)';
    box(ctx, 2.5, 9.2, 31.5, 9.6, 1.8);
    ctx.strokeStyle = isTurbo ? `rgba(255, 195, 40, ${pulse})` : `rgba(92, 225, 255, ${pulse})`;
    ctx.lineWidth = 0.65;
    ctx.beginPath();
    ctx.roundRect(2.5, 9.2, 31.5, 9.6, 1.8);
    ctx.stroke();
    // Mini power badge icon on the left side of the slot.
    ctx.fillStyle = accent;
    if (isTurbo) {
      shape(ctx, [7.6, 10.6, 4.9, 14.3, 7.0, 14.3, 6.2, 17.5, 9.5, 13.3, 7.3, 13.3]);
    } else {
      shape(ctx, [7.2, 10.7, 9.6, 11.7, 9.3, 14.8, 7.2, 17.3, 5.1, 14.8, 4.8, 11.7]);
    }
    label(ctx, isTurbo ? 'TURBO' : 'SHIELD', 11.4, 12.6, 3.6, { align: 'left', colour: accent, italic: true, weight: 900 });
    label(ctx, `${b2Label} TO USE`, 11.4, 16.4, 2.05, { align: 'left', colour: '#e2e8f0', weight: 700 });
  }
  if (state.sh) {
    label(ctx, 'SHIELD ACTIVE', WIDTH - 3, 11.5, 3.2, { align: 'right', colour: '#5ce1ff', weight: 800 });
  }
  // Live Button 2 status indicator so you can see the second button respond on screen.
  if (state.b2d || b2Pin >= 0) {
    const active = Boolean(state.b2d);
    const pillText = active
      ? (b2Pin >= 0 ? `BTN 2 (D${b2Pin}) ACTIVE` : 'POWER KEY ACTIVE')
      : `BTN 2 READY (D${b2Pin})`;
    ctx.fillStyle = active ? 'rgba(16, 185, 129, 0.92)' : 'rgba(8, 12, 28, 0.72)';
    box(ctx, 2.5, 58.6, active ? 30.5 : 26.5, 3.8, 1.0);
    ctx.strokeStyle = active ? '#bbf7d0' : 'rgba(148, 163, 184, 0.5)';
    ctx.lineWidth = 0.35;
    ctx.beginPath();
    ctx.roundRect(2.5, 58.6, active ? 30.5 : 26.5, 3.8, 1.0);
    ctx.stroke();
    label(ctx, pillText, 4.0, 60.55, 2.05, { align: 'left', colour: active ? '#ffffff' : '#cbd5e1', outline: 'none', weight: 800 });
  }
}

function drawBanner(ctx, text, time) {
  label(ctx, text, MIDDLE, 31, 11 + Math.sin(time * 10) * 0.5,
        { colour: BANNER_COLOUR[text] || '#ffffff', italic: true, weight: 900 });
}

function drawCountdown(ctx, now) {
  const second = Math.floor(now.inState / 1000);
  if (second > 2) return;
  const part = now.inState % 1000 / 1000;
  ctx.globalAlpha = clamp((1 - part) * 3, 0, 1);
  label(ctx, String(3 - second), MIDDLE, 32, 30 - part * 12,
        { colour: ['#ff5252', '#ffb300', '#ffe14d'][second], weight: 900 });
  ctx.globalAlpha = 1;
}

// Words that fade in and out to ask for a press.
function drawPrompt(ctx, text, y, time) {
  ctx.globalAlpha = 0.675 + 0.325 * Math.sin(time * 5);
  label(ctx, text, MIDDLE, y, 5.2);
  ctx.globalAlpha = 1;
}

function drawTitle(ctx, state, time) {
  const dusk = ctx.createLinearGradient(0, 0, 0, 30);
  dusk.addColorStop(0, 'rgba(8, 14, 34, 0.75)');
  dusk.addColorStop(1, 'rgba(8, 14, 34, 0)');
  ctx.fillStyle = dusk;
  ctx.fillRect(0, 0, WIDTH, 30);
  const gold = ctx.createLinearGradient(0, 3, 0, 17);
  gold.addColorStop(0, '#fff176');
  gold.addColorStop(0.55, '#ffb300');
  gold.addColorStop(1, '#ff6d00');
  label(ctx, 'TURBO KART', MIDDLE, 10.5, 15, { colour: gold, italic: true, weight: 900, outline: '#141a3a' });
  if (state.best) label(ctx, 'BEST ' + clock(state.best), MIDDLE, 23, 5, { colour: '#ffe14d' });
  drawPrompt(ctx, 'PRESS SPACE TO START', 36, time);
  if (state.b2d || (state.b2 !== undefined && state.b2 >= 0)) {
    const active = Boolean(state.b2d);
    const pin = state.b2 >= 0 ? `D${state.b2}` : 'W/E';
    label(ctx, active ? `BTN 2 (${pin}) PRESSED!` : `BTN 2 DETECTED ON ${pin}`, MIDDLE, 58, 3.3,
          { colour: active ? '#4ade80' : '#9fe8ff', weight: 800 });
  }
}

function drawBackdrop(ctx, strength) {
  const night = ctx.createLinearGradient(0, 0, 0, HEIGHT);
  night.addColorStop(0, `rgba(27, 42, 82, ${strength})`);
  night.addColorStop(1, `rgba(9, 14, 32, ${strength})`);
  ctx.fillStyle = night;
  ctx.fillRect(0, 0, WIDTH, HEIGHT);
}

function drawHelp(ctx, time) {
  drawBackdrop(ctx, 1);
  label(ctx, 'HOW TO PLAY', MIDDLE, 6.5, 7, { colour: '#ffe14d', italic: true, weight: 900 });
  const lines = [
    [(x, y) => { ctx.translate(x, y + 3.6); ctx.scale(0.5, 0.5); drawKart(ctx, PLAYER, 0, 1); },
      'BTN 1 / SPACE / ← → changes lane'],
    [(x, y) => { ctx.translate(x - 3.5, y + 3.2); ctx.scale(0.5, 0.5); drawBox(ctx, time); ctx.translate(17, 0); ctx.scale(0.6, 0.6); drawPad(ctx, time); },
      'Boxes save power · BTN 2 / W uses it'],
    [(x, y) => { ctx.translate(x - 3, y + 2.6); ctx.scale(0.5, 0.5); drawCone(ctx); ctx.translate(13, -2); drawOil(ctx); },
      'Dodge extra cones and oil slicks'],
    [(x, y) => { ctx.translate(x, y + 3); ctx.scale(0.42, 0.42); drawKart(ctx, RIVALS[0], 0, 1); },
      'Beat 9 tougher rivals over 3 laps'],
  ];
  lines.forEach(([picture, text], i) => {
    const y = 17.5 + i * 9.4;
    ctx.save();
    picture(24, y);
    ctx.restore();
    label(ctx, text, 36, y, 4.6, { align: 'left', weight: 700 });
  });
  drawPrompt(ctx, 'PRESS SPACE TO START', 57.5, time);
}

function drawConfetti(ctx, time) {
  const colours = ['#ff5252', '#ffd54a', '#5ce1ff', '#7dff6b', '#ff8ad8'];
  for (let i = 0; i < 46; i++) {
    const fall = 9 + noise(i + 50) * 14;
    ctx.save();
    ctx.translate(noise(i) * WIDTH + Math.sin(time * 2 + i) * 2, wrap(time * fall + noise(i + 99) * 70, 70) - 3);
    ctx.rotate(time * (2 + noise(i + 7) * 4) + i);
    ctx.fillStyle = colours[i % colours.length];
    ctx.fillRect(-0.9, -0.5, 1.8, 1);
    ctx.restore();
  }
}

function drawResult(ctx, state, now, time) {
  drawBackdrop(ctx, 0.82);
  if (state.pl === 1 || state.nb) drawConfetti(ctx, time);
  label(ctx, 'RACE FINISHED', MIDDLE, 6.5, 6.2, { italic: true, weight: 900 });
  label(ctx, ORDINAL[state.pl - 1], MIDDLE, 23.5, 21,
        { colour: PLACE_COLOUR[state.pl - 1] || '#ffffff', italic: true, weight: 900 });
  label(ctx, 'TIME ' + clock(state.fin), MIDDLE, 39.5, 6);
  if (state.nb) {
    label(ctx, 'NEW RECORD!', MIDDLE, 47.5, 5.4, { colour: Math.sin(time * 8) > 0 ? '#ffe14d' : '#ff9f1c' });
  } else if (state.best) {
    label(ctx, 'BEST ' + clock(state.best), MIDDLE, 47.5, 4.8, { colour: '#b9c6d8' });
  }
  if (now.inState > 1500) drawPrompt(ctx, 'PRESS SPACE TO RACE AGAIN', 57.5, time);
}

function draw(ctx, state, ahead, screen) {
  const time = screen.time;
  followSkyline(state);
  if (state.st === HELP) {
    drawHelp(ctx, time);
    return;
  }
  const now = predict(state, ahead);
  drawScene(ctx, state, now, screen, state.st !== TITLE);
  if (state.st === RACE && now.turbo > 0) drawSpeedLines(ctx, time);
  if (state.st === TITLE) {
    drawTitle(ctx, state, time);
  } else if (state.st === RESULT) {
    drawResult(ctx, state, now, time);
  } else {
    drawHud(ctx, state, now, time);
    if (state.st === COUNTDOWN) drawCountdown(ctx, now);
    else if (state.st === FINISH) drawBanner(ctx, 'FINISH!', time);
    else if (state.bf > 0 && state.bn) drawBanner(ctx, state.bn, time);
  }
}

export default {
  version: 3,
  hints: '← → pick lane · Space / click / BTN 1 changes lane · BTN 2 / W / E uses saved power',
  setup,
  draw,
};
