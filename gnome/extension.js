import Clutter from 'gi://Clutter';
import GLib from 'gi://GLib';
import GObject from 'gi://GObject';
import Meta from 'gi://Meta';
import Shell from 'gi://Shell';
import St from 'gi://St';
import {Extension} from 'resource:///org/gnome/shell/extensions/extension.js';
import * as Main from 'resource:///org/gnome/shell/ui/main.js';
import {corner, drag, hit, quick, resize, scaled, validShortcut, visibleLayers} from './fold.js';
import {PaperEffect} from './paper.js';

const E = Clutter.EventType;
const within = (r, x, y) => x >= r.x && y >= r.y && x < r.x + r.width && y < r.y + r.height;
const overlaps = (a, b) => a.x < b.x + b.width && a.y < b.y + b.height &&
    b.x < a.x + a.width && b.y < a.y + a.height;
const same = (a, b) => a.x === b.x && a.y === b.y && a.width === b.width && a.height === b.height;
const normal = [Meta.WindowType.NORMAL, Meta.WindowType.DIALOG, Meta.WindowType.MODAL_DIALOG];
const M = Clutter.ModifierType;
const requiredModifiers = combo =>
    (/<(?:Control|Ctrl)>/i.test(combo) ? M.CONTROL_MASK : 0) |
    (/<Alt>/i.test(combo) ? M.MOD1_MASK : 0) |
    (/<Shift>/i.test(combo) ? M.SHIFT_MASK : 0);

// Keep a full pointer surface for grabbing any corner while held. Once
// pinned, the original application must receive clicks on untouched paper.
const Surface = GObject.registerClass(class PaperPeekSurface extends St.Widget {
    holdPointer() {
        this._boxes = null;
        this.queue_relayout();
    }

    restrict(fold, frame) {
        const {width, height} = frame;
        const boxes = [];
        let last;
        const add = (l, r, y) => {
            if (r <= l)
                return;
            if (last && last.x1 === l && last.x2 === r && last.y2 === y) {
                last.y2 = y + 1;
                return;
            }
            last = new Clutter.ActorBox({x1: l, x2: r, y1: y, y2: y + 1});
            boxes.push(last);
        };
        const {ox, oy, nx, ny, depth, r, back} = fold;
        const shadow = Math.min(42, 2.2 * r, 0.65 * depth);
        const interval = (y, t) => {
            const side = depth + t - (y + 0.5 - oy) * ny;
            if (Math.abs(nx) < 1e-8)
                return side > 0 ? [0, width] : [0, 0];
            const mid = Math.max(0, Math.min(width, ox + side / nx));
            return nx > 0 ? [0, Math.ceil(mid)] : [Math.floor(mid), width];
        };
        for (let y = 0; y < height; y++) {
            let [l, end] = interval(y, back + shadow);
            const ink = x => hit(fold, width, height, x + 0.5, y + 0.5);
            while (l < end && !ink(l))
                l++;
            while (l < end && !ink(end - 1))
                end--;
            add(l, end, y);
        }
        this._boxes = boxes;
        this.queue_relayout();
    }

    vfunc_pick(context) {
        if (!this._boxes) {
            super.vfunc_pick(context);
            return;
        }
        if (this.should_pick(context)) {
            for (const box of this._boxes)
                this.pick_box(context, box);
        }
    }
});

export default class PaperPeek extends Extension {
    enable() {
        this._settings = this.getSettings();
        this._signals = [];
        const connect = (object, name, fn) => this._signals.push([object, object.connect(name, fn)]);
        connect(global.display, 'accelerator-activated', (_d, action) => {
            if (action === this._escape) {
                this._close();
            } else if (action === this._trigger) {
                try {
                    this._start();
                } catch (e) {
                    this._stop();
                    console.error(e);
                }
            }
        });
        connect(global.display, 'accelerator-deactivated', (_d, action) => {
            if (action === this._trigger && this._view && !this._pinned)
                this._close();
        });
        connect(this._settings, 'changed::hotkey', () => this._register());
        connect(this._settings, 'changed::exclude', () => this._stop());
        connect(Main.overview, 'showing', () => this._stop());
        connect(Main.sessionMode, 'updated', () => this._stop());
        connect(Main.layoutManager, 'monitors-changed', () => this._stop());
        connect(global.workspace_manager, 'active-workspace-changed', () => this._stop());
        connect(global.display, 'notify::focus-window', () => {
            if (this._view && this._front !== global.display.focus_window)
                this._stop();
        });
        this._register();
    }

    _releaseShortcut() {
        if (this._trigger) {
            Main.wm.allowKeybinding(Meta.external_binding_name_for_action(this._trigger), Shell.ActionMode.NONE);
            global.display.ungrab_accelerator(this._trigger);
            this._trigger = 0;
        }
    }

    _register() {
        const combo = this._settings.get_string('hotkey');
        if (this._trigger && combo === this._combo)
            return;
        this._stop();
        let next = 0;
        if (validShortcut(combo)) {
            try {
                next = global.display.grab_accelerator(combo,
                    Meta.KeyBindingFlags.IGNORE_AUTOREPEAT | Meta.KeyBindingFlags.TRIGGER_RELEASE);
            } catch (error) {
                console.warn('PaperPeek could not register the requested shortcut', error);
            }
        }
        if (!next) {
            if (this._trigger)
                this._settings.set_string('hotkey', this._combo);
            Main.notify('PaperPeek', '快捷键不可用或已被占用，请在扩展设置中更换。');
            return;
        }
        this._releaseShortcut();
        this._trigger = next;
        this._combo = combo;
        this._required = requiredModifiers(combo);
        Main.wm.allowKeybinding(Meta.external_binding_name_for_action(next), Shell.ActionMode.NORMAL);
    }

    _excluded(window) {
        const names = [window.get_wm_class(), window.get_wm_class_instance(),
            window.get_gtk_application_id(), window.get_sandboxed_app_id()];
        return names.some(name => name && this._exclude.has(name.toLowerCase()));
    }

    _start() {
        if (this._pending)
            return;
        if (this._view) {
            if (this._pinned)
                this._close();
            return;
        }
        if (Main.overview.visible || Main.sessionMode.isLocked || Main.actionMode !== Shell.ActionMode.NORMAL)
            return;
        const [x, y] = global.get_pointer();
        const front = global.display.focus_window;
        if (!front || !normal.includes(front.get_window_type()) || !front.showing_on_its_workspace())
            return;
        const frame = front.get_frame_rect();
        this._exclude = new Set(this._settings.get_string('exclude').split(',').map(s => s.trim().toLowerCase()));
        if (!within(frame, x, y) || this._excluded(front))
            return;
        const workspace = global.workspace_manager.get_active_workspace();
        const list = global.display.sort_windows_by_stacking(workspace.list_windows()).reverse();
        const layers = [];
        let found = false;
        for (const window of list) {
            if (window === front) {
                found = true;
                continue;
            }
            if (!normal.includes(window.get_window_type()) || window.minimized ||
                !window.showing_on_its_workspace() || !window.get_compositor_private())
                continue;
            const bounds = window.get_frame_rect();
            if (!found) {
                if (within(bounds, x, y))
                    return;
                continue;
            }
            if (!overlaps(bounds, frame))
                continue;
            if (this._excluded(window))
                break;
            layers.push({window, bounds});
        }
        if (!layers.length)
            return;
        this._escape = global.display.grab_accelerator('Escape', Meta.KeyBindingFlags.IGNORE_AUTOREPEAT);
        if (!this._escape)
            return;
        Main.wm.allowKeybinding(Meta.external_binding_name_for_action(this._escape), Shell.ActionMode.NORMAL);
        this._layers = layers;
        this._index = 0;
        this._front = front;
        this._frame = frame;
        this._scroll = 0;
        this._horizontal = this._lastHorizontal = 0;
        this._swiped = false;
        this._consumed = new Set();
        this._pinned = this._closing = false;
        this._grab = null;
        this._view = new Surface({reactive: true, clip_to_allocation: true,
            x: frame.x, y: frame.y, width: frame.width, height: frame.height});
        this._effect = new PaperEffect();
        this._view.add_effect(this._effect);
        this._profile = this._fold = quick(frame.width, frame.height, x - frame.x, y - frame.y);
        if (!this._select(0))
            return;
        Main.uiGroup.add_child(this._view);
        this._capture = global.stage.connect('captured-event', (_stage, event) => {
            try {
                return this._event(event);
            } catch (e) {
                this._stop();
                console.error(e);
                return Clutter.EVENT_PROPAGATE;
            }
        });
        this._check = GLib.timeout_add(GLib.PRIORITY_DEFAULT, 90, () => {
            try {
                if (this._valid()) {
                    // A Wayland client can receive the modifier release directly.
                    // Read current modifier state without intercepting typed keys.
                    if (!this._pinned && !this._closing &&
                        (global.get_pointer()[2] & this._required) !== this._required)
                        this._close();
                    return GLib.SOURCE_CONTINUE;
                }
            } catch (e) {
                console.error(e);
            }
            this._check = 0;
            this._stop();
            return GLib.SOURCE_REMOVE;
        });
        this._animate(false);
    }

    _validLayer(layer) {
        const actor = layer.window.get_compositor_private();
        return actor && !actor.is_destroyed() && !this._excluded(layer.window) &&
            layer.window.showing_on_its_workspace() && !layer.window.minimized &&
            same(layer.window.get_frame_rect(), layer.bounds);
    }

    _valid() {
        return this._front === global.display.focus_window && !Main.overview.visible &&
            !Main.sessionMode.isLocked && this._front.showing_on_its_workspace() &&
            !this._excluded(this._front) && same(this._front.get_frame_rect(), this._frame) &&
            this._visible.every(layer => this._validLayer(layer));
    }

    _select(index) {
        this._visible = visibleLayers(this._frame, this._layers, index);
        if (!this._visible.length || !this._visible.every(layer => this._validLayer(layer))) {
            this._stop();
            return false;
        }
        this._view.destroy_all_children();
        this._index = index;
        for (let i = this._visible.length - 1; i >= 0; --i) {
            const {window, bounds} = this._visible[i];
            const actor = window.get_compositor_private();
            const clone = new Clutter.Clone({source: actor, reactive: false});
            clone.set_position(actor.x - this._frame.x, actor.y - this._frame.y);
            clone.set_size(actor.width, actor.height);
            clone.set_clip(bounds.x - actor.x, bounds.y - actor.y, bounds.width, bounds.height);
            this._view.add_child(clone);
        }
        this._draw(this._fold);
        if (this._pinned && !this._consumed.size)
            this._view.restrict(this._fold, this._frame);
        return true;
    }

    _draw(fold) {
        this._fold = fold;
        this._effect.update(fold, this._frame);
    }

    _animate(close) {
        this._timeline?.stop();
        const target = this._fold;
        const duration = close ? this._settings.get_int('restore-ms') : 108;
        const anim = Clutter.Timeline.new_for_actor(this._view, duration);
        this._timeline = anim;
        if (!close) {
            this._opening = target;
            this._draw(scaled(target, 0));
        }
        anim.connect('new-frame', (_timeline, time) => {
            if (!this._view || anim !== this._timeline)
                return;
            const t = Math.min(1, time / duration);
            this._draw(scaled(target, close ? 1 - t * t * (3 - 2 * t) : 1 - (1 - t) ** 3));
        });
        anim.connect('completed', () => {
            if (anim !== this._timeline)
                return;
            this._timeline = this._opening = null;
            if (close)
                this._stop(true);
            else
                this._draw(target);
        });
        anim.start();
    }

    _pin() {
        this._pinned = true;
        this._grab = null;
        if (this._opening) {
            this._timeline?.stop();
            this._draw(this._opening);
            this._timeline = this._opening = null;
        }
        if (!this._consumed.size)
            this._view.restrict(this._fold, this._frame);
    }

    _horizontalScroll(amount) {
        const now = GLib.get_monotonic_time() / 1000;
        if (now - this._lastHorizontal >= 350) {
            this._swiped = false;
            this._horizontal = 0;
        }
        this._lastHorizontal = now;
        if (this._swiped || this._grab)
            return;
        this._horizontal += amount;
        if (Math.abs(this._horizontal) < 1)
            return;
        this._swiped = true;
        if (this._pinned)
            this._close();
        else
            this._pin();
    }

    _move(event) {
        const [gx, gy] = event.get_coords();
        const {x, y, width, height} = this._frame;
        const g = this._grab;
        const dx = gx - g.x, dy = gy - g.y;
        if (!g.moved && Math.hypot(dx, dy) < 3)
            return;
        g.moved = true;
        this._timeline?.stop();
        this._timeline = this._opening = null;
        if (g.anchor)
            this._profile = drag(width, height, g.anchor, gx - x, gy - y);
        const next = g.anchor ? this._profile : resize(this._profile, width, height, g.depth, dx, dy);
        if (next.depth !== this._fold.depth || next.nx !== this._fold.nx || next.ny !== this._fold.ny)
            this._draw(next);
    }

    _event(event) {
        const type = event.type();
        const stop = Clutter.EVENT_STOP;
        const pass = Clutter.EVENT_PROPAGATE;
        if (type === E.BUTTON_RELEASE) {
            const b = event.get_button();
            if (!this._consumed.delete(b))
                return pass;
            if (this._pending) {
                if (!this._consumed.size)
                    this._stop();
                return stop;
            }
            if (b === 1 && this._grab) {
                this._move(event);
                if (!this._grab.moved || this._fold.depth < 1)
                    this._close();
                this._grab = null;
            }
            if (this._pinned && !this._closing && !this._consumed.size)
                this._view.restrict(this._fold, this._frame);
            return stop;
        }
        if (this._pending)
            return pass;
        if (type === E.KEY_PRESS || type === E.KEY_RELEASE) {
            const key = event.get_key_symbol();
            if (key === Clutter.KEY_Escape) {
                this._close();
                return stop;
            }
            return pass;
        }
        if (![E.BUTTON_PRESS, E.MOTION, E.SCROLL].includes(type))
            return pass;
        const [gx, gy] = event.get_coords();
        const {width, height} = this._frame;
        const x = gx - this._frame.x, y = gy - this._frame.y;
        if (type === E.MOTION) {
            if (!this._grab)
                return pass;
            this._move(event);
            return stop;
        }
        if (!within(this._frame, gx, gy))
            return pass;
        const covered = hit(this._fold, width, height, x, y);
        if (this._closing) {
            if (covered && type === E.BUTTON_PRESS) {
                this._consumed.add(event.get_button());
                this._view.holdPointer();
            }
            return covered ? stop : pass;
        }
        if (type === E.SCROLL) {
            if (this._pinned && !covered)
                return pass;
            const d = event.get_scroll_direction();
            const S = Clutter.ScrollDirection;
            const [dx, dy] = d === S.SMOOTH ? event.get_scroll_delta() : [
                d === S.LEFT ? -1 : d === S.RIGHT ? 1 : 0,
                d === S.UP ? -1 : d === S.DOWN ? 1 : 0,
            ];
            if (Math.abs(dx) > Math.abs(dy)) {
                if (!covered)
                    return pass;
                this._horizontalScroll(dx);
                return stop;
            }
            this._scroll += dy;
            const next = Math.min(this._layers.length - 1, Math.max(0, this._index + Math.trunc(this._scroll)));
            this._scroll %= 1;
            if (next !== this._index)
                this._select(next);
            return stop;
        }
        const b = event.get_button();
        const anchor = !this._pinned && corner(width, height, x, y);
        const early = b === 1 && !anchor && !covered && this._opening &&
            hit(this._opening, width, height, x, y);
        if (b === 2 && !this._pinned) {
            this._pin();
        } else if (b === 1 && (anchor || early ||
            (covered && (!this._pinned || hit(this._fold, width, height, x, y, true))))) {
            if (!anchor) {
                if (early)
                    this._draw(this._opening);
                this._timeline?.stop();
                this._timeline = this._opening = null;
            }
            this._grab = {anchor, x: gx, y: gy, depth: this._fold.depth, moved: false};
        } else if (covered) {
            this._close();
        } else {
            return pass;
        }
        this._consumed.add(b);
        this._view.holdPointer();
        return stop;
    }

    _close() {
        if (!this._view || this._closing)
            return;
        this._closing = true;
        this._grab = null;
        this._animate(true);
    }

    _stop(finishClick = false) {
        if (this._escape) {
            Main.wm.allowKeybinding(Meta.external_binding_name_for_action(this._escape), Shell.ActionMode.NONE);
            global.display.ungrab_accelerator(this._escape);
            this._escape = 0;
        }
        if (this._check)
            GLib.Source.remove(this._check);
        this._check = 0;
        this._timeline?.stop();
        this._timeline = this._opening = null;
        if (this._pending)
            GLib.Source.remove(this._pending);
        this._pending = 0;
        // Mutter routes pointer events directly to the client if there is
        // no reactive actor left under the pointer. Remove all preview data
        // immediately, keeping only an empty actor until button release.
        if (finishClick && this._consumed?.size) {
            this._view.destroy_all_children();
            this._view.clear_effects();
            this._guard = this._view;
            this._guard.set_position(0, 0);
            this._guard.set_size(global.stage.width, global.stage.height);
            this._guard.holdPointer();
            // Recover if the mouse disconnects before delivering a release.
            this._pending = GLib.timeout_add_seconds(GLib.PRIORITY_DEFAULT, 10, () => {
                this._pending = 0;
                this._stop();
                return GLib.SOURCE_REMOVE;
            });
        } else {
            this._view?.destroy();
            this._guard?.destroy();
            this._guard = null;
            if (this._capture)
                global.stage.disconnect(this._capture);
            this._capture = 0;
            this._consumed?.clear();
        }
        this._view = this._visible = this._front = this._effect = null;
        this._layers = this._grab = this._frame = this._fold = this._profile = null;
    }

    disable() {
        this._stop();
        this._releaseShortcut();
        for (const [object, id] of this._signals)
            object.disconnect(id);
        this._signals = this._settings = null;
    }
}
