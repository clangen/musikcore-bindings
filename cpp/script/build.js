/* build Carbon or WTL against an installed musikcore SDK. */
const { existsSync, copyFileSync, cpSync } = require('node:fs');
const { join, resolve } = require('node:path');
const { run, sdkFromArgs, stageRuntime } = require('../../script/build-common');

const workspace = resolve(__dirname, '..');
const example = join(workspace, 'wtl');

try {
    if (process.platform === 'darwin') {
        const root = resolve(workspace, '..');
        const sdk = sdkFromArgs(process.argv.slice(2), join(root, 'build/sdk'));
        const source = join(workspace, 'carbon');
        const build = join(root, 'build/carbon');
        const out = join(root, 'bin');
        const name = 'musikcube-carbon';
        const contents = join(out, name + '.app', 'Contents');
        const runtime = join(sdk, 'share/musikcube');
        run('cmake', ['-S', source, '-B', build, '-DCMAKE_BUILD_TYPE=Release', '-DMUSIKCORE_SDK=' + sdk], root);
        run('cmake', ['--build', build, '--config', 'Release', '--parallel'], root);
        for (const dest of [join(out, 'musikcore'), join(contents, 'Resources/musikcore')]) {
            run('cmake', ['-E', 'copy_directory', runtime, dest], root);
        }
        run('cmake', ['-E', 'make_directory', join(contents, 'MacOS')], root);
        const executable = join(out, name);
        run('strip', ['-o', executable, join(build, name)], root);
        run('codesign', ['--force', '--sign', '-', executable], root);
        copyFileSync(executable, join(contents, 'MacOS', name));
        for (const resources of [join(out, 'resources'), join(contents, 'Resources')]) {
            cpSync(join(example, 'themes'), join(resources, 'wtl/themes'), { recursive: true });
            copyFileSync(join(build, 'resources/musikcube.icns'), join(resources, 'musikcube.icns'));
        }
        copyFileSync(join(source, 'Info.plist'), join(contents, 'Info.plist'));
        run('codesign', ['--force', '--sign', '-', join(out, name + '.app')], root);
        console.log('Staged ' + join(out, name) + ' and standalone .app');
    } else if (process.platform !== 'win32') {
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
        cpSync(join(example, 'themes'), join(output, 'resources/wtl/themes'), { recursive: true });
        cpSync(join(example, 'locales'), join(output, 'resources/wtl/locales'), { recursive: true });
        copyFileSync(join(build, 'Release', executable), join(output, executable));
        console.log(`App: ${join(output, executable)}`);
    }
} catch (error) {
    console.error(error.message);
    process.exitCode = 1;
}
