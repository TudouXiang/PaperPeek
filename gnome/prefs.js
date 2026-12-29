import Adw from 'gi://Adw';
import Gtk from 'gi://Gtk';
import {validShortcut} from './fold.js';
import {ExtensionPreferences} from 'resource:///org/gnome/Shell/Extensions/js/extensions/prefs.js';

export default class PaperPeekPreferences extends ExtensionPreferences {
    fillPreferencesWindow(window) {
        const settings = this.getSettings();
        const page = new Adw.PreferencesPage({title: 'PaperPeek', icon_name: 'preferences-system-symbolic'});
        const keys = new Adw.PreferencesGroup({
            title: '窗口掀角',
            description: '按住快捷键，左键拖动卷边或预览区可调整范围，也可从四角掀开。中键或双指横滑固定后，可继续输入或拖动纸背。滚动翻层，按 Esc 收起。',
        });
        const row = new Adw.ActionRow({title: '触发快捷键', subtitle: '使用 Ctrl 或 Alt 搭配字母、数字或功能键。'});
        const edit = new Gtk.Button({valign: Gtk.Align.CENTER});
        const refresh = () => {
            const [valid, key, mask] = Gtk.accelerator_parse(settings.get_string('hotkey'));
            edit.label = valid ? Gtk.accelerator_get_label(key, mask) : '设置快捷键';
        };
        refresh();
        row.add_suffix(edit);
        row.activatable_widget = edit;
        edit.connect('clicked', () => {
            const prompt = new Adw.AlertDialog({heading: '请按新组合键', body: '按 Esc 取消。'});
            prompt.add_response('cancel', '取消');
            const controller = new Gtk.EventControllerKey();
            controller.connect('key-pressed', (_controller, key, _code, state) => {
                const [ok, symbol] = Gtk.accelerator_parse('Escape');
                if (ok && symbol === key) {
                    prompt.close();
                    return true;
                }
                const text = Gtk.accelerator_name(key, state & Gtk.accelerator_get_default_mod_mask());
                if (!validShortcut(text)) {
                    prompt.body = '请使用 Ctrl 或 Alt 搭配字母、数字或功能键，可加 Shift。';
                    return true;
                }
                settings.set_string('hotkey', text);
                prompt.close();
                return true;
            });
            prompt.add_controller(controller);
            prompt.present(window);
        });
        const change = settings.connect('changed::hotkey', refresh);
        window.connect('close-request', () => {
            settings.disconnect(change);
            return false;
        });
        keys.add(row);
        const duration = Adw.SpinRow.new_with_range(150, 250, 5);
        duration.title = '恢复时长（毫秒）';
        settings.bind('restore-ms', duration, 'value', 0);
        keys.add(duration);
        page.add(keys);
        const privacy = new Adw.PreferencesGroup({
            title: '应用排除名单',
            description: '输入应用 ID 或窗口类名，用英文逗号分隔。前台或下层的匹配窗口会阻止预览。',
        });
        const exclude = new Adw.EntryRow({title: '排除应用'});
        settings.bind('exclude', exclude, 'text', 0);
        privacy.add(exclude);
        page.add(privacy);
        window.add(page);
    }
}
