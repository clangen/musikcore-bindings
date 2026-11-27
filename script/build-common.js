const { spawnSync } = require('node:child_process');
const { resolve } = require('node:path');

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

module.exports = { run, sdkFromArgs };
