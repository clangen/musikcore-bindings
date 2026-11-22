/* all test data stays under build/. each integration run gets a fresh profile
so indexer state, playlists and output preferences cannot touch the real library. */
const fs = require('node:fs');
const path = require('node:path');
const { spawnSync } = require('node:child_process');
const { project: root, build, binary } = require('./paths');
function run(command, args, env = process.env) {
    const result = spawnSync(command, args, { cwd: root, env, stdio: 'inherit' });
    if (result.status !== 0) {
        process.exit(result.status || 1);
    }
}
run(process.execPath, ['--test', 'tests/scripts/distribution.test.js']);
run(process.execPath, ['tests/scripts/fixture.js']);
run('cargo', ['fmt', '--all', '--', '--check']);
run('cargo', ['test', '--locked', '--workspace']);
run('cargo', ['build', '--locked', '--features', 'checks']);
const directory = fs.mkdtempSync(path.join(build, 'integration-'));
fs.mkdirSync(path.join(directory, 'musikcube'), { recursive: true });
fs.writeFileSync(path.join(directory, 'musikcube/plugin_musikcubeserver(wss,http).json'), JSON.stringify({ websocket_server_enabled: false, http_server_enabled: false }));
run(binary, [
    '--verify-fixture', path.join(build, 'fixtures/library'),
], { ...process.env, XDG_CONFIG_HOME: directory, MUSIKCUBE_GUI_CONFIG: directory });

run(binary, ['--verify-ui'], {
    ...process.env, XDG_CONFIG_HOME: directory, MUSIKCUBE_GUI_CONFIG: directory,
});
