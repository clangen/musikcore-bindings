const { execFileSync } = require('node:child_process');
const { existsSync } = require('node:fs');
const { join, resolve } = require('node:path');

/* share build locations between the package builds and their test runners. */
const workspace = resolve(__dirname, '..');
const root = resolve(workspace, '../build');

function macOS(sdk) {
    const build = join(root, 'swift');
    const runtime = join(sdk, 'share/musikcube');
    const native = join(runtime, 'libmusikcore.dylib');
    const inputs = [join(sdk, 'include/musikcore/musikcore.h'), native];

    const options = [
        '--scratch-path', build,
        '--jobs', '2',
        '-Xcc', '-I' + join(sdk, 'include'),
        /* the Swift archive and the native library share a basename. select the dylib by path. */
        '-Xlinker', native, '-Xlinker', '-rpath', '-Xlinker', runtime,
    ];

    /* the standalone command line tools ship Swift Testing outside SwiftPM's search path. */
    const developer = execFileSync('xcode-select', ['-p'], { encoding: 'utf8' }).trim();
    const support = join(developer, 'Library/Developer');
    const frameworks = join(support, 'Frameworks');
    if (existsSync(join(frameworks, 'Testing.framework'))) {
        options.push('-Xswiftc', '-F' + frameworks, '-Xlinker', '-F' + frameworks,
            '-Xlinker', '-rpath', '-Xlinker', frameworks, '-Xlinker', '-rpath', '-Xlinker', join(support, 'usr/lib'));
    }

    return { build, inputs, options };
}

/* both iOS targets use arm64. the target triple and SDK distinguish the
device ABI from the Simulator ABI. */
const iosMinimum = 17;
const device = { sdk: 'iphoneos', slice: 'ios-arm64', suffix: '' };
const simulator = { sdk: 'iphonesimulator', slice: 'ios-arm64-simulator', suffix: '-simulator' };

function iOS({ sdk, slice, suffix }) {
    const build = join(root, 'swift-ios', sdk);
    const target = 'arm64-apple-ios' + iosMinimum + '.0' + suffix;
    const sysroot = execFileSync('xcrun', ['--sdk', sdk, '--show-sdk-path'], { encoding: 'utf8' }).trim();

    /* the standalone test executable uses the same framework search path as an app. */
    const options = [
        '--scratch-path', join(build, 'swiftpm'),
        /* the macOS build can cache the manifest before the iOS frameworks
        are staged. let SwiftPM discover the current set for each iOS build. */
        '--manifest-cache', 'none',
        '--triple', target,
        '--sdk', sysroot,
        '-Xlinker', '-rpath',
        '-Xlinker', '@executable_path/Frameworks',
    ];

    return { build, target, slice, options };
}

module.exports = { macOS, iOS, device, simulator, iosMinimum, workspace };
