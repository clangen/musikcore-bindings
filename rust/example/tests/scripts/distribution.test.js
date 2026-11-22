/* exercise platform-independent packaging decisions on the current host.
loader, signing, and archive integration still need native platform checks. */
const assert = require('node:assert/strict');
const fs = require('node:fs');
const os = require('node:os');
const path = require('node:path');
const test = require('node:test');
const { platformPlan, findRuntime, copyRuntime, parseOptions } = require('../../../script/archive-release');
const { build } = require('./paths');

/* temporary SDK layouts contain marker files rather than native code. */
function fixture(t) {
    fs.mkdirSync(path.join(build, 'distribution-tests'), { recursive: true });
    const root = fs.mkdtempSync(path.join(build, 'distribution-tests', 'fixture-'));
    t.after(() => fs.rmSync(root, { recursive: true, force: true }));
    return root;
}

test('platform plans select native names and archive formats', () => {
    /* Windows imports and archives have different filenames from Unix. */
    assert.equal(platformPlan('darwin').library, 'libmusikcore.dylib');
    assert.equal(platformPlan('linux').library, 'libmusikcore.so');
    assert.equal(platformPlan('win32').executable, 'musikcube.exe');
    assert.equal(platformPlan('win32').archive, '.zip');
    assert.throws(() => platformPlan('unknown'), /Unsupported/);
});

test('SDK discovery requires a matching core and plugin directory', t => {
    /* reject incomplete SDKs before compiling an application that cannot run. */
    const root = fixture(t);
    const runtime = path.join(root, 'share', 'musikcube');
    fs.mkdirSync(runtime, { recursive: true });
    fs.writeFileSync(path.join(runtime, 'libmusikcore.dylib'), 'native marker');
    assert.throws(() => findRuntime(root, platformPlan('darwin')), /plugins/);
    fs.mkdirSync(path.join(runtime, 'plugins'));
    assert.equal(findRuntime(root, platformPlan('darwin')), runtime);
});

test('runtime copy retains plugins and relative aliases without SDK headers', t => {
    /* relocation requires symlinks to retain their relative link targets. */
    const root = fixture(t);
    const source = path.join(root, 'runtime');
    const destination = path.join(root, 'package', 'musikcore');
    fs.mkdirSync(path.join(source, 'plugins'), { recursive: true });
    fs.writeFileSync(path.join(source, 'plugins', 'decoder'), 'plugin');
    fs.writeFileSync(path.join(source, 'libmusikcore.so.1'), 'core');
    if (os.platform() !== 'win32') {
        fs.symlinkSync('libmusikcore.so.1', path.join(source, 'libmusikcore.so'));
    }
    copyRuntime(source, destination);
    assert.equal(fs.readFileSync(path.join(destination, 'plugins', 'decoder'), 'utf8'), 'plugin');
    if (os.platform() !== 'win32') {
        assert.equal(fs.readlinkSync(path.join(destination, 'libmusikcore.so')), 'libmusikcore.so.1');
    }
});

test('invalid options fail instead of silently selecting another SDK', () => {
    /* explicit paths can contain spaces and must remain structured arguments. */
    assert.equal(parseOptions(['--sdk', '/an SDK', '--output', '/an output']).sdk, path.resolve('/an SDK'));
    assert.throws(() => parseOptions(['--sdk']), /Usage/);
    assert.throws(() => parseOptions(['--platform', 'linux']), /Usage/);
});
