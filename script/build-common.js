const { spawnSync } = require('node:child_process');
const { resolve, join } = require('node:path');
const fs = require('node:fs');
const { createHash } = require('node:crypto');

function sdkFromArgs(args, fallback) {
    if (args.length === 0) return resolve(process.env.MUSIKCORE_SDK || fallback);
    if (args.length === 2 && args[0] === '--sdk' && args[1] && !args[1].startsWith('--')) {
        return resolve(args[1]);
    }
    throw new Error('Usage: node script/build.js [--sdk <path>]');
}

function run(program, args, cwd, env = process.env) {
    const result = spawnSync(program, args, { cwd, env, stdio: 'inherit' });
    if (result.error || result.status !== 0) {
        throw result.error || new Error(`${program} failed (${result.signal || result.status})`);
    }
}

function stageRuntime(sdk, root) {
    const runtime = join(sdk, 'bin');
    if (!fs.existsSync(join(runtime, 'musikcore.dll'))) {
        throw new Error(`Missing SDK runtime at ${runtime}`);
    }
    function copyDirectory(source, destination) {
        fs.mkdirSync(destination, { recursive: true });
        for (const entry of fs.readdirSync(source, { withFileTypes: true })) {
            const from = join(source, entry.name);
            const to = join(destination, entry.name);
            if (entry.isDirectory()) {
                copyDirectory(from, to);
            } else {
                const hash = file => createHash('sha256').update(fs.readFileSync(file)).digest('hex');
                if (!fs.existsSync(to) || hash(from) !== hash(to)) fs.copyFileSync(from, to);
            }
        }
    }
    copyDirectory(runtime, root);
}

module.exports = { run, sdkFromArgs, stageRuntime };
