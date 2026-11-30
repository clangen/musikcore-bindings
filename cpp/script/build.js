/* build the Windows WTL sample against an installed musikcore SDK. */
const { existsSync, copyFileSync, cpSync } = require('node:fs');
const { join, resolve } = require('node:path');
const { run, sdkFromArgs, stageRuntime } = require('../../script/build-common');

const workspace = resolve(__dirname, '..');
const example = join(workspace, 'wtl');

try {
    if (process.platform !== 'win32') {
        console.log('WTL sample requires Windows; skipping.');
    } else {
        const executable = 'musikcube-wtl.exe';
        const sdk = sdkFromArgs(process.argv.slice(2), join(workspace, '../build/sdk'));
        const wtl = resolve(process.env.WTL_ROOT || join(example, 'build-deps/wtl'));
        if (!existsSync(join(wtl, 'Include/atlapp.h'))) {
            throw new Error(`WTL headers not found at ${wtl}. Run git submodule update --init -- cpp/wtl/build-deps/wtl from the repository root, or set WTL_ROOT.`);
        }
        const build = join(example, 'build');
        run('cmake', ['-S', example, '-B', build, '-A', 'x64', `-DWTL_ROOT=${wtl}`, `-DMUSIKCORE_SDK=${sdk}`], workspace);
        run('cmake', ['--build', build, '--config', 'Release'], workspace);
        const output = join(workspace, '../bin');
        stageRuntime(sdk, output);
        cpSync(join(example, 'icons/fluent'), join(output, 'resources/wtl/icons/fluent'), { recursive: true });
        cpSync(join(example, 'locales'), join(output, 'resources/wtl/locale'), { recursive: true });
        copyFileSync(join(build, 'Release', executable), join(output, executable));
        console.log(`App: ${join(output, executable)}`);
    }
} catch (error) {
    console.error(error.message);
    process.exitCode = 1;
}
