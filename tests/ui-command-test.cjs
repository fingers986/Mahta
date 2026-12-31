'use strict';
const assert = require('node:assert/strict');
const fs = require('node:fs');
const vm = require('node:vm');

let saved, modalStack = [], written = [], chosenKey, chosenApp;
const sandbox = {
    location: { pathname: '/index.html' },
    document: { addEventListener() {} },
    window: { addEventListener() {} },
    Luna: { writeFile: (path, text) => {
        written.push(path);
        saved = JSON.parse(text);
        return Promise.resolve({ ok: true });
    } },
};
vm.createContext(sandbox);
vm.runInContext(fs.readFileSync('webos-app/js/app.js', 'utf8'), sandbox);
const { parseConfigText, commandError } = sandbox;
const command = 'printf "%s\\n" "# Hello, } there!";\nprintf \'{say "hi"}, ]\'';
const legacy = 'printf "held"';
const text = '{ # comment\n"139":' + JSON.stringify({ action: 'exec', command }) + ',}';
assert.equal(parseConfigText(text)['139'].command, command);
assert.equal(commandError(''), 'Enter a command first.');
assert.equal(commandError(command), '');
assert.match(commandError('ệ'.repeat(400)), /1023 bytes/);
assert.match(commandError('\u0000x'), /NUL/);
assert.throws(() => parseConfigText('null'));

function node(tag, attrs, children) {
    return {
        tag, attrs: { ...attrs }, children: Array.from(children || []), handlers: {},
        set textContent(value) { this.text = value; this.children = []; },
        setAttribute(k, v) { this.attrs[k] = v; },
        addEventListener(k, v) { this.handlers[k] = v; },
        appendChild(c) { this.children.push(c); }
    };
}
sandbox.openModal = (title, nodes) => {
    const m = { title, nodes: Array.from(nodes) };
    modalStack.push(m);
    return m;
};
sandbox.closeModal = () => {};
sandbox.el = node;
sandbox.optionRow = (title, desc, chosen, onpick) => ({ title, desc, chosen, onpick });
sandbox.btn = (title, fn) => ({ ...node('button', {}, []), title, fn });
sandbox.setFocus = () => {};
sandbox.renderView = () => {};
sandbox.$ = () => null;
sandbox.toast = () => {};
sandbox.keyByCode = () => ({ key: 'SETTINGS', name: 'Settings' });
sandbox.keyLabel = code => String(code);
sandbox.appTitle = id => id;
sandbox.openKeyPicker = (_, pick, phase) => { chosenKey = { pick, phase }; };
sandbox.openAppPicker = (_, pick, phase) => { chosenApp = { pick, phase }; };

function editor(code) {
    sandbox.openMappingEditor(code);
    const m = modalStack.pop();
    const [press, hold] = m.nodes.find(n => n.attrs?.role === 'tablist').children;
    const panel = m.nodes.find(n => n.attrs?.role === 'tabpanel');
    const menu = label => panel.children.find(n => n.attrs?.class === 'option-list').children.find(n => n.title === label);
    return { press, hold, menu };
}
function clickedCommand(editor) {
    editor.menu('Run command').onpick();
    const m = modalStack.pop();
    const fields = m.nodes.filter(n => n.tag === 'textarea');
    assert.equal(fields.length, 1, 'each tab edits exactly one command');
    const save = m.nodes.at(-1).children.find(n => n.title === 'Save command').fn;
    return { field: fields[0], save };
}
const settled = () => new Promise(resolve => setImmediate(resolve));

async function main() {
    sandbox.state.config = { reload: '36', disable_pointer: true,
        '139': { action: 'exec', command, hold_command: legacy },
        '773': { action: 'launch', id: 'org.example.app' } };
    const ed = editor(139);
    assert.equal(ed.press.attrs['aria-selected'], 'true');
    let e = clickedCommand(ed);
    assert.equal(e.field.attrs['aria-label'], 'Press command');
    assert.equal(e.field.value, command);
    e.field.value = command + '; true';
    e.save();
    await settled();
    assert.equal(saved['139'].command, command + '; true');
    assert.equal(saved['139'].hold_command, legacy);
    assert.equal(saved.hold_bindings['139'].command, legacy);
    assert.equal(saved['773'].id, 'org.example.app');
    assert.equal(saved.enable_commands, undefined, 'saving does not arm root shortcuts');

    const tabs = editor(139);
    let consumed = false;
    tabs.press.handlers.keydown({ keyCode: 39, preventDefault() { consumed = true; }, stopPropagation() {} });
    assert.ok(consumed);
    assert.equal(tabs.hold.attrs['aria-selected'], 'true');
    e = clickedCommand(tabs);
    assert.equal(e.field.attrs['aria-label'], 'Hold command');
    assert.equal(e.field.value, legacy);
    e.field.value = 'x'.repeat(1024);
    e.save();
    assert.equal(written.length, 1, 'oversize command cannot replace the binding');
    e.field.value = 'printf "new hold"';
    e.save();
    await settled();
    assert.equal(saved.hold_bindings['139'].command, 'printf "new hold"');
    assert.equal(saved['139'].command, command + '; true');

    const alt = editor(139);
    alt.hold.fn();
    alt.menu('Launch an app').onpick();
    assert.equal(chosenApp.phase, 'Hold');
    chosenApp.pick('com.palm.app.settings');
    await settled();
    assert.equal(saved.hold_bindings['139'].id, 'com.palm.app.settings');
    assert.equal(saved['139'].hold_command, undefined);

    const swap = editor(139);
    swap.hold.fn();
    swap.menu('Send a different key').onpick();
    assert.equal(chosenKey.phase, 'Hold');
    chosenKey.pick(102);
    await settled();
    assert.equal(saved.hold_bindings['139'].keycode, 102);

    const only = editor(398);
    only.hold.fn();
    only.menu('Disable').onpick();
    await settled();
    assert.equal(saved.hold_bindings['398'].action, 'disable');
    assert.equal(saved['398'], undefined, 'a Hold-only button keeps stock Press');

    const remove = editor(139);
    remove.hold.fn();
    remove.menu('Not assigned').onpick();
    await settled();
    assert.equal(saved.hold_bindings['139'], undefined);
    assert.equal(saved['139'].command, command + '; true');
    assert.ok(saved.disable_pointer);

    sandbox.toggleCommands();
    modalStack.pop().nodes.at(-1).children.find(n => n.title === 'Enable commands').fn();
    await settled();
    assert.equal(saved.enable_commands, true);
    sandbox.toggleCommands();
    await settled();
    assert.equal(saved.enable_commands, undefined);
    assert.equal(saved.hold_bindings['398'].action, 'disable', 'pause only affects command execution');
    console.log('Mahta UI: Press and Hold tabs, legacy command migration, app launch, remap, disable and Hold-only keys passed');
}
main().catch(err => { console.error(err); process.exitCode = 1; });
