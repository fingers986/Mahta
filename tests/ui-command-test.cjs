'use strict';
const assert = require('node:assert/strict');
const fs = require('node:fs');
const vm = require('node:vm');

let saved, pressed = [], written = [];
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
const text = '{ # comment\n"139":' + JSON.stringify({ action: 'exec', command }) + ',}';
assert.equal(parseConfigText(text)['139'].command, command);
assert.equal(commandError(''), 'Enter a command first.');
assert.equal(commandError(command), '');
assert.match(commandError('ệ'.repeat(400)), /1023 bytes/);
assert.match(commandError('\u0000x'), /NUL/);
assert.throws(() => parseConfigText('null'));

function options() {
    sandbox.openModal = (title, nodes) => {
        pressed.push({ title, nodes });
        return {};
    };
    sandbox.closeModal = () => {};
    sandbox.el = (tag, attrs, children) => ({ tag, attrs, children });
    sandbox.optionRow = (title, desc, chosen, onpick) => ({ title, onpick });
    sandbox.btn = (title, fn) => ({ title, fn });
    sandbox.setFocus = () => {};
    sandbox.renderView = () => {};
    sandbox.$ = () => null;
    sandbox.toast = () => {};
    sandbox.keyByCode = () => ({ key: 'SETTINGS', name: 'Settings' });
}
async function main() {
    options();
    sandbox.state.config = { reload: '36', disable_pointer: true, '773': { action: 'launch', id: 'org.example.app' } };
    sandbox.openMappingEditor(139);
    const editor = pressed.pop();
    const exec = editor.nodes.flatMap(n => n.children || []).find(n => n.title === 'Run command');
    assert.ok(exec, 'Run command is an entry in the mapping editor');
    exec.onpick();
    const modal = pressed.pop();
    const field = modal.nodes.find(n => n.tag === 'textarea');
    field.value = command;
    const hold = modal.nodes.filter(n => n.tag === 'textarea')[1];
    assert.equal(hold.attrs['aria-label'], 'Hold command');
    assert.equal(hold.value, '');
    hold.value = 'printf "held"';
    modal.nodes.at(-1).children.find(n => n.title === 'Save command').fn();
    await new Promise(resolve => setImmediate(resolve));
    assert.equal(saved['139'].command, command);
    assert.equal(saved['139'].action, 'exec');
    assert.equal(saved['139'].hold_command, 'printf "held"');
    assert.ok(saved.disable_pointer);
    assert.equal(saved['773'].action, 'launch');
    assert.equal(saved.enable_commands, undefined, 'saving alone never arms root shortcuts');
    assert.match(sandbox.describeBinding(saved['139']), /paused/);
    sandbox.toggleCommands();
    const confirm = pressed.pop();
    confirm.nodes.at(-1).children.find(n => n.title === 'Enable commands').fn();
    await new Promise(resolve => setImmediate(resolve));
    assert.equal(saved.enable_commands, true);
    sandbox.toggleCommands();
    await new Promise(resolve => setImmediate(resolve));
    assert.equal(saved.enable_commands, undefined);
    assert.equal(saved['139'].command, command, 'disabling preserves the mapping');
    assert.equal(saved['139'].hold_command, 'printf "held"', 'disabling preserves the hold mapping');
    sandbox.openMappingEditor(139);
    pressed.pop().nodes.flatMap(n => n.children || []).find(n => n.title === 'Run command').onpick();
    const edit = pressed.pop();
    const fields = edit.nodes.filter(n => n.tag === 'textarea');
    assert.equal(fields[0].value, command);
    assert.equal(fields[1].value, 'printf "held"');
    fields[1].value = 'x'.repeat(1024);
    edit.nodes.at(-1).children.find(n => n.title === 'Save command').fn();
    assert.equal(written.length, 3, 'invalid hold command is not written');
    fields[1].value = '   ';
    edit.nodes.at(-1).children.find(n => n.title === 'Save command').fn();
    await new Promise(resolve => setImmediate(resolve));
    assert.equal(saved['139'].command, command);
    assert.equal(saved['139'].hold_command, undefined, 'clearing Hold keeps Press');
    assert.equal(written.length, 4);
    console.log('UI: pick Run command, exact save, explicit enable, disable without deleting mapping');
}
main().catch(err => { console.error(err); process.exitCode = 1; });
