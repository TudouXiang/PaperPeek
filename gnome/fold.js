export function validShortcut(combo) {
    const safe = /^(?=.*<(?:Control|Ctrl|Alt)>)(?:<(?:Control|Ctrl|Alt|Shift)>){1,3}(?:[a-z0-9]|f(?:[1-9]|1[013-9]|2[0-4]))$/i;
    const mods = combo.toLowerCase().replaceAll('<ctrl>', '<control>').match(/<[^>]+>/g) ?? [];
    return safe.test(combo) && mods.length === new Set(mods).size &&
        !(/<Alt>/i.test(combo) && /F4$/i.test(combo));
}

// Logical stage coordinates. Same cylindrical projection as src/fold.hpp.
export function corner(w, h, x, y) {
    const cx = x < w / 2 ? 0 : w;
    const cy = y < h / 2 ? 0 : h;
    const d = Math.min(44, 0.28 * w, 0.28 * h);
    return Math.abs(cx - x) <= d && Math.abs(cy - y) <= d ? [cx, cy] : null;
}

export function quick(w, h, x, y) {
    const ox = x <= w / 2 ? 0 : w;
    const oy = y <= h / 2 ? 0 : h;
    const vertical = Math.abs(y - oy) <= Math.abs(x - ox);
    const size = vertical ? h : w;
    const tilt = Math.min(0.2, 0.28 * (vertical ? h / w : w / h));
    const norm = Math.hypot(1, tilt);
    const nx = (ox ? -1 : 1) * (vertical ? tilt : 1) / norm;
    const ny = (oy ? -1 : 1) * (vertical ? 1 : tilt) / norm;
    const depth = (x - ox) * nx + (y - oy) * ny + Math.min(size * 0.16, 58);
    const back = Math.min(0.62 * depth, size * 0.15, 118);
    return {ox, oy, nx, ny, depth, back, r: Math.min(back * 0.54, 30)};
}

export function drag(w, h, anchor, x, y) {
    const [ox, oy] = anchor;
    const dx = Math.max(0, Math.min(w, x)) - ox;
    const dy = Math.max(0, Math.min(h, y)) - oy;
    const dist = Math.max(0.001, Math.hypot(dx, dy));
    const r = Math.min(0.12 * dist, 32, Math.min(w, h) * 0.12);
    const depth = (dist + (Math.PI - 2) * r) / 2;
    return {ox, oy, nx: dx / dist, ny: dy / dist, depth, back: dist - depth, r};
}

export function scaled(f, k) {
    return {...f, depth: f.depth * k, r: f.r * k, back: f.back * k};
}

export function resize(profile, w, h, grabDepth, dx, dy) {
    const {nx, ny} = profile;
    const extent = Math.abs(nx) * w + Math.abs(ny) * h;
    const min = Math.min(12, extent * 0.1, grabDepth);
    const depth = Math.max(min, Math.min(Math.max(grabDepth, extent - min), grabDepth + dx * nx + dy * ny));
    return {...scaled(profile, Math.min(1, depth / profile.depth)), depth};
}

// Only the topmost visible windows need live clones. Retain their stacking
// order and let the compositor clip each clone to its window frame.
export function visibleLayers(frame, layers, first) {
    let gaps = [frame];
    const visible = [];
    for (let i = first; i < layers.length && gaps.length; ++i) {
        const layer = layers[i];
        const b = layer.bounds;
        const next = [];
        let found = false;
        const add = (x, y, width, height) => {
            if (width > 0 && height > 0)
                next.push({x, y, width, height});
        };
        for (const g of gaps) {
            const x = Math.max(b.x, g.x), y = Math.max(b.y, g.y);
            const right = Math.min(b.x + b.width, g.x + g.width);
            const bottom = Math.min(b.y + b.height, g.y + g.height);
            if (x >= right || y >= bottom) {
                next.push(g);
                continue;
            }
            found = true;
            add(g.x, g.y, g.width, y - g.y);
            add(g.x, bottom, g.width, g.y + g.height - bottom);
            add(g.x, y, x - g.x, bottom - y);
            add(right, y, g.x + g.width - right, bottom - y);
        }
        if (found)
            visible.push(layer);
        gaps = next;
    }
    return visible;
}

export function hit(f, w, h, x, y, paperOnly = false) {
    if (x < 0 || y < 0 || x >= w || y >= h || !f.depth)
        return false;
    const t = (x - f.ox) * f.nx + (y - f.oy) * f.ny - f.depth;
    const shadow = Math.min(42, 2.2 * f.r, 0.65 * f.depth);
    if (t < 0)
        return !paperOnly;
    if (t >= f.back + shadow)
        return false;
    const s = Math.min(t, f.back);
    const arc = s < f.r ? f.r * (Math.PI - Math.asin(1 - s / f.r)) :
        Math.PI * f.r + (s - f.r) * (f.depth - (Math.PI - 1) * f.r) / Math.max(0.001, f.back - f.r);
    const a = x - f.nx * (t + arc - f.r);
    const b = y - f.ny * (t + arc - f.r);
    return Math.min(a, b, w - a, h - b, f.back - t) >= (paperOnly ? 0 : -shadow);
}
