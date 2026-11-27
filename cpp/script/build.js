/* build the Windows WTL sample against an installed musikcore SDK. */
const { existsSync } = require('node:fs');
const { join, resolve } = require('node:path');
const { run, sdkFromArgs } = require('../../script/build-common');

const workspace = resolve(__dirname, '..');
const example = join(workspace, 'wtl');

try {
    if (process.platform !== 'win32') {
        console.log('WTL sample requires Windows; skipping.');
    } else {
        const sdk = sdkFromArgs(process.argv.slice(2), join(workspace, '../rust/sdk'));
        const wtl = resolve(process.env.WTL_ROOT || join(example, 'build-deps/wtl'));
        if (!existsSync(join(wtl, 'Include/atlapp.h'))) {
            throw new Error(`WTL headers not found at ${wtl}; set WTL_ROOT to a WTL checkout.`);
        }
        const build = join(example, 'build');
        run('cmake', ['-S', example, '-B', build, '-A', 'x64', `-DWTL_ROOT=${wtl}`, `-DMUSIKCORE_SDK=${sdk}`], workspace);
        run('cmake', ['--build', build, '--config', 'Release'], workspace);
        console.log(`App: ${join(build, 'Release/musikcube-wtl.exe')}`);
    }
} catch (error) {
    console.error(error.message);
    process.exitCode = 1;
}
