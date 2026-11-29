/* build the .NET bindings and Windows sample against an installed SDK. */
const fs = require('node:fs');
const { join, resolve, relative } = require('node:path');
const { run, sdkFromArgs, stageRuntime } = require('../../script/build-common');

const workspace = resolve(__dirname, '..');

try {
    const sdk = sdkFromArgs(process.argv.slice(2), join(workspace, '../build/sdk'));
    if (process.platform === 'win32') {
        run('dotnet', ['build', join(workspace, 'musikcore.slnx'), '-c', 'Release', '-p:Platform=x64',
            `-p:MusikcoreRuntimeDir=${join(sdk, 'bin')}`], workspace);
        const output = join(workspace, '../bin');
        const app = join(workspace, 'example/bin/Release/net10.0-windows10.0.19041.0/win-x64');
        stageRuntime(sdk, output);
        const excluded = new Set(['musikcube-winui.exe', 'musikcore', 'musikcore.dll']);
        function copyApp(source, destination) {
            fs.mkdirSync(destination, { recursive: true });
            for (const entry of fs.readdirSync(source, { withFileTypes: true })) {
                const file = join(source, entry.name);
                if (excluded.has(relative(app, file).toLowerCase())) continue;
                const target = join(destination, entry.name);
                if (entry.isDirectory()) copyApp(file, target);
                else fs.copyFileSync(file, target);
            }
        }
        copyApp(app, output);
        stageRuntime(sdk, output);
        fs.copyFileSync(join(app, 'musikcube-winui.exe'), join(output, 'musikcube-winui.exe'));
        console.log(`App: ${join(output, "musikcube-winui.exe")}`);
    } else {
        run('dotnet', ['build', join(workspace, 'bindings/musikcore.csproj'), '-c', 'Release'], workspace);
        console.log('WinUI sample requires Windows; skipping.');
    }
} catch (error) {
    console.error(error.message);
    process.exitCode = 1;
}
