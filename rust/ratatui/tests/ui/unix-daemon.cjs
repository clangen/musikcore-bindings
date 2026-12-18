const assert = require('node:assert/strict');
const { execFileSync } = require('node:child_process');
const fs = require('node:fs');
const path = require('node:path');

async function main() {
  const args = process.argv.slice(2);
  if (args.length !== 3) {
    throw new Error('Usage: node unix-daemon.cjs <musikcube checkout> <musikcubed> <staged ratatui binary>');
  }
  const [source, executable, frontend] = args.map(arg => path.resolve(arg));
  const { Terminal } = require(path.join(source, 'tests/ui/support/terminal'));
  const { daemonPorts } = require(path.join(source, 'tests/ui/scenarios/local-daemon'));
  const { DOWN, UP } = require(path.join(source, 'tests/ui/support/library'));
  const build = path.resolve(__dirname, '../../../build');
  fs.mkdirSync(build, { recursive: true });
  const root = fs.mkdtempSync(path.join(build, 'ratatui-daemon-'));
  const profile = path.join(root, 'config', 'musikcube');
  fs.mkdirSync(profile, { recursive: true });
  fs.symlinkSync(frontend, path.join(root, 'musikcube'));
  const [metadata, audio] = await daemonPorts();
  const settings = path.join(profile, 'settings.json');
  const readSettings = () => JSON.parse(fs.readFileSync(settings));
  fs.writeFileSync(settings, JSON.stringify({
    DaemonExecutablePath: executable, ResumePlaybackOnStartup: false, LibraryType: 1,
    RemoteLibraryConnectLocal: false, SaveSessionOnExit: true,
  }));
  fs.writeFileSync(path.join(profile, 'plugin_remoteserver.json'), JSON.stringify({
    websocket_server_enabled: true, websocket_server_port: metadata,
    http_server_enabled: false, http_server_port: audio,
  }));
  const env = { ...process.env, HOME: root, XDG_CONFIG_HOME: path.join(root, 'config'), TERM: 'xterm-256color' };
  const daemon = (...args) => execFileSync(executable, args, { env, encoding: 'utf8', timeout: 8000 });
  let terminal;
  const launch = () => { terminal = new Terminal(root, env, 30, 110); };
  async function quit() {
    terminal.send('\x04');
    await terminal.expectExit();
    await terminal.close();
  }
  try {
    launch();
    await terminal.expect('playback is stopped');
    terminal.send('?');
    await terminal.expect('playback toggle pause');
    terminal.send('\r');
    await terminal.expect('press a key for playback toggle pause');
    await terminal.expect('ESC  cancel', { timeoutMs: 2000 });
    const editor = terminal.screen.text().split('\n');
    const command = editor.findIndex(line => /ENTER.*save.*ESC.*cancel/.test(line));
    assert.ok(command >= 2);
    const start = editor[command].indexOf('│');
    const end = editor[command].lastIndexOf('│');
    assert.equal(editor[command - 1].slice(start + 1, end).trim(), '');
    assert.match(editor[command - 2].slice(start + 1, end), /_/);
    terminal.send('\x1b');
    await terminal.expect('ESC  close', { absent: 'press a key', timeoutMs: 2000 });
    terminal.send('\x1b');
    await terminal.expect('library type: local', { absent: 'ESC  close', timeoutMs: 2000 });
    terminal.send('\r');
    await terminal.expect('select library type');
    await terminal.expect('ESC  cancel', { timeoutMs: 2000 });
    const lines = terminal.screen.text().split('\n');
    const remote = lines.findIndex(line => /│ remote\s+│/.test(line));
    assert.ok(remote >= 0);
    const left = lines[remote].indexOf('│ remote');
    const right = lines[remote].indexOf('│', left + 1);
    assert.equal(lines[remote + 1].slice(left + 1, right).trim(), '');
    assert.match(lines[remote + 2].slice(left, right), /ENTER.*select/);
    terminal.send(DOWN + '\r');
    await terminal.expect('starts the daemon');
    terminal.send('\r');
    await terminal.expect('connected to local daemon', { absent: 'server setup' });
    assert.match(daemon('--running'), /running with pid/);
    terminal.send('n');
    await terminal.expect('─ play queue');
    daemon('--command=volume', '35');
    await terminal.expect('35%');
    await quit();
    assert.equal(readSettings().LibraryType, 1);
    assert.equal(readSettings().SaveSessionOnExit, true);
    assert.equal(readSettings().RemoteLibraryConnectLocal, true);
    daemon('--stop');
    launch();
    await terminal.expect('playback is stopped');
    terminal.send('s');
    await terminal.expect('library type: local via daemon');
    terminal.send('\r');
    await terminal.expect('select library type');
    terminal.send(UP + '\r');
    await terminal.expect('server setup');
    assert.match(daemon('--running'), /NOT running/);
    assert.equal(readSettings().RemoteLibraryConnectLocal, false);
    await quit();
  } catch (error) {
    console.error(terminal?.screen.text(), terminal?.transcript.toString().slice(-500));
    throw error;
  } finally {
    await terminal?.close();
    daemon('--stop');
  }
}
main().catch(error => { console.error(error); process.exitCode = 1; });
