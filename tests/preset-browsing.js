// Run the menu's actual AS2 browser callbacks as ECMAScript with a recording host.
// node tests/preset-browsing.js [older-source/actionscript]
'use strict';
const assert = require('node:assert/strict');
const fs = require('node:fs');
const path = require('node:path');
const vm = require('node:vm');

function measure(folder) {
    const source = fs.readFileSync(path.join(folder, 'OpenRaceMenu/openracemenu/PresetHost.as'), 'utf8');
    const methods = ['tick', 'onPresetCancel', 'onPresetPreview', 'onPresetContext'];
    if (source.includes('function prefetch(')) methods.push('prefetch');
    const calls = [];
    const rows = Array.from({length: 100}, (_, i) => ({path: 'Data/SKSE/Plugins/CharGen/Presets/' + i + '.jslot'}));
    const host = {
        menu: {mode: 1, root: {}},
        view: {rows, ready: true, sendView() {}},
        onPresetInteractive: () => true, readDetails() {},
        api(name, args) { calls.push({name, args}); return true; },
    };
    const context = vm.createContext({getTimer: () => 10});
    for (const name of methods) {
        const start = source.indexOf('function ' + name + '(');
        assert.notEqual(start, -1);
        let depth = 0;
        for (let i = source.indexOf('{', start); i < source.length; ++i) {
            if (source[i] === '{') ++depth;
            if (source[i] === '}' && --depth === 0) {
                host[name] = vm.runInContext('(' + source.slice(start, i + 1) + ')', context);
                break;
            }
        }
    }
    for (let offset = 0; offset < rows.length; offset += 4) {
        host.view.offset = offset;
        for (let t = 0; t < 20; ++t) host.tick();
    }
    const idle = calls.splice(0);
    const neighbors = idle.flatMap(c => c.name === 'PrefetchPresetPreviews' ? c.args[0] : []);
    const last = rows[99];
    host.onPresetPreview(last, 7);
    host.onPresetContext(last, {race: 'NordRace', sex: 1}, 7);
    host.onPresetCancel();
    assert.deepEqual(calls.map(c => c.name), ['DescribePreset', 'RenderPresetPreview', 'CancelPresetPreview']);
    assert.equal(calls[0].args[0], last.path);
    assert.equal(calls[1].args[0], last.path);
    return {rows: rows.length, idleCalls: idle.length, neighborPaths: new Set(neighbors).size, requestedPreviews: 1};
}

if (process.argv[2]) console.log('Earlier menu', measure(process.argv[2]));
const current = measure(path.join(__dirname, '../source/actionscript'));
console.log('Current menu', current);
assert.equal(current.idleCalls, 0);
