/* build the .NET bindings and Windows sample against an installed SDK. */
const { join, resolve } = require('node:path');
const { run, sdkFromArgs } = require('../../script/build-common');

const workspace = resolve(__dirname, '..');

try {
    const sdk = sdkFromArgs(process.argv.slice(2), join(workspace, '../rust/sdk'));
    if (process.platform === 'win32') {
        run('dotnet', ['build', join(workspace, 'Musikcore.slnx'), '-c', 'Release', '-p:Platform=x64',
            `-p:MusikcoreRuntimeDir=${join(sdk, 'bin')}`], workspace);
        console.log(`App: ${join(workspace, 'example/bin/Release/net10.0-windows10.0.19041.0/win-x64/Musikcube.WinUI.exe')}`);
    } else {
        run('dotnet', ['build', join(workspace, 'bindings/Musikcore.csproj'), '-c', 'Release'], workspace);
        console.log('WinUI sample requires Windows; skipping.');
    }
} catch (error) {
    console.error(error.message);
    process.exitCode = 1;
}
