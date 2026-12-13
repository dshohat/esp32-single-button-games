// Drawing helpers shared by the games' big screen views.

export const clamp = (value, low, high) => Math.min(high, Math.max(low, value));

// Moves `value` towards `target` by at most `step`.
export function approach(value, target, step) {
  return value < target ? Math.min(value + step, target) : Math.max(value - step, target);
}

// A repeatable number from 0 up to 1 for a whole-number seed.
export function noise(seed) {
  let value = Math.imul((seed | 0) ^ 0x9e3779b9, 0x85ebca6b);
  value = Math.imul(value ^ (value >>> 13), 0xc2b2ae35);
  return ((value ^ (value >>> 16)) >>> 0) / 4294967296;
}

// A filled ellipse.
export function blob(ctx, x, y, radiusX, radiusY = radiusX, turn = 0) {
  ctx.beginPath();
  ctx.ellipse(x, y, radiusX, radiusY, turn, 0, Math.PI * 2);
  ctx.fill();
}

// A filled rectangle with rounded corners.
export function box(ctx, x, y, width, height, radius = 0) {
  ctx.beginPath();
  ctx.roundRect(x, y, width, height, radius);
  ctx.fill();
}

// A filled shape through the given points: [x0, y0, x1, y1, ...].
export function shape(ctx, points) {
  ctx.beginPath();
  ctx.moveTo(points[0], points[1]);
  for (let i = 2; i < points.length; i += 2) ctx.lineTo(points[i], points[i + 1]);
  ctx.closePath();
  ctx.fill();
}

// Text with a dark outline, sized in the units of the current transform.
export function label(ctx, text, x, y, size, options = {}) {
  ctx.font = `${options.italic ? 'italic ' : ''}${options.weight || 800} ${size}px "Segoe UI", system-ui, sans-serif`;
  ctx.textAlign = options.align || 'center';
  ctx.textBaseline = 'middle';
  if (options.outline !== 'none') {
    ctx.lineJoin = 'round';
    ctx.lineWidth = size * (options.outlineWidth || 0.22);
    ctx.strokeStyle = options.outline || 'rgba(6, 10, 22, 0.9)';
    ctx.strokeText(text, x, y);
  }
  ctx.fillStyle = options.colour || '#fff';
  ctx.fillText(text, x, y);
}

// Minutes, seconds and tenths, as in 1:14.4.
export function clock(ms) {
  const tenths = Math.floor(Math.max(0, ms) / 100);
  const seconds = Math.floor(tenths / 10);
  return Math.floor(seconds / 60) + ':' + String(seconds % 60).padStart(2, '0') + '.' + (tenths % 10);
}
