/* build the .NET bindings and Windows sample against an installed SDK. */
const fs = require('node:fs');
const { join, resolve } = require('node:path');
const { createHash } = require('node:crypto');
const { run, sdkFromArgs, stageRuntime } = require('../../script/build-common');

const workspace = resolve(__dirname, '..');

try {
    const sdk = sdkFromArgs(process.argv.slice(2), join(workspace, '../build/sdk'));
    if (process.platform === 'win32') {
        run('dotnet', ['build', join(workspace, 'musikcore.slnx'), '-c', 'Release', '-p:Platform=x64',
            `-p:MusikcoreRuntimeDir=${join(sdk, 'bin')}`], workspace);
        const output = join(workspace, '../bin');
        const app = join(workspace, 'example/bin/Release/net10.0-windows10.0.19041.0/win-x64');
        const launcher = join(workspace, 'launcher/build');
        run('cmake', ['-S', join(workspace, 'launcher'), '-B', launcher, '-A', 'x64'], workspace);
        run('cmake', ['--build', launcher, '--config', 'Release'], workspace);
        stageRuntime(sdk, output);
        fs.cpSync(app, join(output, 'winui'), {
            recursive: true,
            filter: source => source !== join(app, 'musikcore')
        });
        fs.copyFileSync(join(app, 'musikcore-dotnet.dll'), join(output, 'musikcore-dotnet.dll'));
        fs.copyFileSync(join(launcher, 'Release/musikcube-winui.exe'), join(output, 'musikcube-winui.exe'));

        // Remove files from the former flat staging layout only when they still match the build output.
        const hash = file => createHash('sha256').update(fs.readFileSync(file)).digest('hex');
        function removeOldFiles(source, destination) {
            if (!fs.existsSync(destination)) return;
            for (const entry of fs.readdirSync(source, { withFileTypes: true })) {
                if (source === app && ['musikcore', 'musikcube-winui.exe', 'musikcore-dotnet.dll', 'musikcore.dll'].includes(entry.name.toLowerCase())) continue;
                const oldPath = join(destination, entry.name);
                const sourcePath = join(source, entry.name);
                if (!fs.existsSync(oldPath)) continue;
                if (entry.isDirectory() && fs.statSync(oldPath).isDirectory()) {
                    removeOldFiles(sourcePath, oldPath);
                    if (fs.readdirSync(oldPath).length === 0) fs.rmdirSync(oldPath);
                } else if (entry.isFile() && fs.statSync(oldPath).isFile() &&
                    (entry.name.toLowerCase().startsWith('musikcube-winui.') ||
                     entry.name.toLowerCase() === 'musikcore-dotnet.pdb' || hash(oldPath) === hash(sourcePath))) {
                    fs.unlinkSync(oldPath);
                }
            }
        }
        removeOldFiles(app, output);
        console.log(`App: ${join(output, 'musikcube-winui.exe')}`);
    } else {
        run('dotnet', ['build', join(workspace, 'bindings/musikcore.csproj'), '-c', 'Release'], workspace);
        console.log('WinUI sample requires Windows; skipping.');
    }
} catch (error) {
    console.error(error.message);
    process.exitCode = 1;
}
