/* build against a staged SDK without baking a developer path into Package.swift. */
const { execFileSync } = require('node:child_process');
const { existsSync, mkdirSync } = require('node:fs');
const { join, resolve } = require('node:path');
const { run, sdkFromArgs } = require('../../script/build-common');

const workspace = resolve(__dirname, '..');
const build = resolve(workspace, '../build/swift');

async function main() {
    const sdk = sdkFromArgs(process.argv.slice(2), resolve(workspace, '../build/sdk'));
    const runtime = join(sdk, 'share/musikcube');
    for (const file of [join(sdk, 'include/musikcore/musikcore.h'), join(runtime, 'libmusikcore.dylib')]) {
        if (!existsSync(file)) {
            throw new Error('Missing macOS SDK file: ' + file);
        }
    }
    mkdirSync(build, { recursive: true });
    const target = JSON.parse(execFileSync('swift', ['-print-target-info'])).target;
    const options = [
        '-Xswiftc', '-target', '-Xswiftc', target.triple,
        '--scratch-path', build,
        '-Xcc', '-I' + join(sdk, 'include'),
        '-Xlinker', '-L' + runtime, '-Xlinker', '-rpath', '-Xlinker', runtime,
    ];
    run('swift', ['format', 'lint', '--strict', '--recursive', 'Package.swift', 'bindings', 'example', 'tests'], workspace);
    /* the standalone command line tools ship Swift Testing outside SwiftPM's search path. */
    const developer = execFileSync('xcode-select', ['-p'], { encoding: 'utf8' }).trim();
    const support = join(developer, 'Library/Developer');
    if (existsSync(join(support, 'Frameworks/Testing.framework'))) {
        const frameworks = join(support, 'Frameworks');
        options.push('-Xswiftc', '-F' + frameworks, '-Xlinker', '-F' + frameworks,
            '-Xlinker', '-rpath', '-Xlinker', frameworks, '-Xlinker', '-rpath', '-Xlinker', join(support, 'usr/lib'));
    }
    run('swift', ['build', '--build-tests', '--disable-xctest', ...options], workspace);
    await require('./test').test(workspace, build, sdk, options);
    console.log('Example: ' + join(build, 'debug/musikcore-swift'));
}

main().catch(error => {
    console.error(error.message);
    process.exitCode = 1;
});
