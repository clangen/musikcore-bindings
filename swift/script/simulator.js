/* run the SwiftPM client from ios.js against a real macOS streaming server. */
const { execFileSync, spawn } = require('node:child_process');
const { once } = require('node:events');
const { existsSync } = require('node:fs');
const { join, resolve } = require('node:path');
const { run, sdkFromArgs } = require('../../script/build-common');
const { test } = require('./test');

const { iOS, simulator, iosMinimum, workspace } = require('./platforms');

const { build } = iOS(simulator);
const executable = join(build, 'Streaming');

function simctl(...args) {
    return execFileSync('xcrun', ['simctl', ...args], {
        encoding: 'utf8',
        timeout: 180000,
        killSignal: 'SIGKILL',
    }).trim();
}

function createDevice() {
    const { runtimes } = JSON.parse(simctl('list', 'runtimes', '--json'));

    /* use the newest compatible runtime without changing an existing device. */
    const available = runtimes.filter(runtime => runtime.isAvailable && runtime.platform === 'iOS'
        && Number.parseInt(runtime.version, 10) >= iosMinimum && runtime.supportedArchitectures.includes('arm64'));
    available.sort((a, b) => b.version.localeCompare(a.version, 'en', { numeric: true }));

    for (const runtime of available) {
        const type = runtime.supportedDeviceTypes.find(device => device.productFamily === 'iPhone');
        if (type) {
            console.log('Testing musikcore on ' + type.name + ', ' + runtime.name);
            return simctl('create', 'musikcore-' + process.pid, type.identifier, runtime.identifier);
        }
    }

    throw new Error('Install an ARM64 iOS 17 or newer Simulator runtime to run the streaming test.');
}

/* simctl and Xcode each forward only variables with their own prefix. */
function clientEnvironment(prefix, fixture) {
    const env = { ...process.env };
    for (const key of ['XDG_CONFIG_HOME', 'MUSIKCORE_TEST_PORT', 'MUSIKCORE_TEST_AUDIO_PORT', 'MUSIKCORE_TEST_PASSWORD']) {
        env[prefix + key] = fixture[key];
    }
    return env;
}

async function runClient(command, args, env, timeout) {
    const child = spawn(command, args, { env, stdio: 'inherit', timeout, killSignal: 'SIGKILL' });
    const [code, signal] = await once(child, 'close');

    if (code !== 0) {
        throw new Error(command + ' failed: ' + (signal || code));
    }
}

async function testApp(device, sdk) {
    const options = [
        '-project', join(workspace, 'ios-example/musikcoreDemo.xcodeproj'),
        '-scheme', 'musikcoreDemo',
        '-destination', 'id=' + device,
        '-derivedDataPath', join(build, 'app'),
        '-parallel-testing-enabled', 'NO',
        '-quiet',
    ];

    /* finish compilation before the test server starts. longer silent tracks
    give XCUITest time to navigate and pause even on a slow simulator. */
    run('xcodebuild', [...options, 'build-for-testing'], workspace);

    await test(workspace, build, sdk, env => runClient(
        'xcodebuild', [...options, 'test-without-building'],
        clientEnvironment('TEST_RUNNER_', env), 150000,
    ), { timeout: 165000, trackSeconds: 30 });
}

async function main() {
    const sdk = sdkFromArgs(process.argv.slice(2), resolve(workspace, '../build/sdk'));

    if (!existsSync(executable)) {
        throw new Error('Run swift/script/ios.js first. Missing ' + executable);
    }

    /* boot before starting the fixture's bounded lifetime. only touch the device we created. */
    const device = createDevice();
    try {
        simctl('bootstatus', device, '-b');
        await test(workspace, build, sdk, env => runClient(
            'xcrun', ['simctl', 'spawn', device, executable],
            clientEnvironment('SIMCTL_CHILD_', env), 45000,
        ));

        await testApp(device, sdk);
    } finally {
        try {
            simctl('shutdown', device);
        } finally {
            simctl('delete', device);
        }
    }
}

main().catch(error => {
    console.error(error.message);
    process.exitCode = 1;
});
