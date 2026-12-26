/* build against a staged SDK without baking a developer path into Package.swift. */
const { macOS, workspace } = require('./platforms');
const { connections } = require('./connection-fixture');
const { spawn } = require('node:child_process');
const { once } = require('node:events');
const { existsSync, mkdirSync } = require('node:fs');
const { join, resolve } = require('node:path');
const { run, sdkFromArgs } = require('../../script/build-common');

async function runTests(options, env) {
    const fixture = await connections(env.MUSIKCORE_TEST_PORT);
    try {
        const runner = spawn('swift', ['test', '--skip-build', '--disable-xctest', ...options], {
            cwd: workspace, timeout: 60000, killSignal: 'SIGKILL', stdio: 'inherit',
            env: { ...process.env, ...fixture.env, ...env },
        });
        const [result, signal] = await once(runner, 'close');
        if (result !== 0) {
            throw new Error('Swift tests failed: ' + (signal || result));
        }
    } finally {
        fixture.close();
    }
}

async function main() {
    const sdk = sdkFromArgs(process.argv.slice(2), resolve(workspace, '../build/sdk'));
    const { build, inputs, options } = macOS(sdk);
    for (const file of inputs) {
        if (!existsSync(file)) {
            throw new Error('Missing macOS SDK file: ' + file);
        }
    }
    mkdirSync(build, { recursive: true });
    run('swift', [
        'format', 'lint', '--strict', '--recursive', 'Package.swift', 'bindings', 'example', 'ios-example', 'tests',
    ], workspace);
    run('swift', ['build', '--build-tests', '--disable-xctest', ...options], workspace);
    await require('./test').test(workspace, build, sdk, env => runTests(options, env));
    console.log('Example: ' + join(build, 'debug/musikcore-swift'));
}

main().catch(error => {
    console.error(error.message);
    process.exitCode = 1;
});
