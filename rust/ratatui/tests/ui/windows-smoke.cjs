const assert = require('node:assert/strict');
const { execFileSync } = require('node:child_process');
const fs = require('node:fs');
const path = require('node:path');

async function main() {
  const args = process.argv.slice(2);
  if (args.length !== 4) {
    throw new Error('Usage: node windows-smoke.cjs <musikcube checkout> <native build> <staged SDK> <Ratatui exe>');
  }

  const [source, native, sdk, executable] = args.map(value => path.resolve(value));
  const { checkReorderContinuity } = require(path.join(source, 'tests/ui/support/reorder.js'));
  const { Terminal } = require(path.join(source, 'tests/ui/support/terminal.js'));
  const { daemonPorts } = require(path.join(source, 'tests/ui/scenarios/local-daemon.js'));
  const build = path.resolve(__dirname, '../../../build');
  fs.mkdirSync(build, { recursive: true });
  const runtime = fs.mkdtempSync(path.join(build, 'ratatui-profile-'));
  const sdkBin = path.join(sdk, 'bin');
  /* Ninja writes directly to the output directory. Visual Studio adds the configuration. */
  const hostDir = path.join(native, 'tests/ui/bin');
  const hostName = 'musikcube_conpty_host.exe';
  const windowsHost = fs.existsSync(path.join(hostDir, hostName))
    ? path.join(hostDir, hostName)
    : path.join(hostDir, 'Release', hostName);
  assert.ok(fs.existsSync(windowsHost), 'Build musikcube_conpty_host before the smoke test.');

  // the shared terminal driver launches this filename inside the pseudo-terminal.
  fs.copyFileSync(executable, path.join(runtime, 'musikcube-cmd.exe'));
  const seedOutput = execFileSync(process.execPath, [
    path.join(source, 'tests/scripts/seed-test-library.js'),
    '--tracks', '1000',
    '--seconds', '8',
    '--indexer', path.join(native, 'runtime/Release/musikcube_seed_library.exe'),
    '--fixture-dir', runtime,
    native,
  ], { encoding: 'utf8', timeout: 120_000 });
  const database = seedOutput.trim().split(/\r?\n/).at(-1);
  assert.ok(fs.existsSync(database), seedOutput);
  const profile = path.dirname(path.dirname(path.dirname(database)));
  const settingsPath = path.join(profile, 'musikcube', 'settings.json');
  const settings = fs.existsSync(settingsPath) ? JSON.parse(fs.readFileSync(settingsPath)) : {};
  fs.writeFileSync(settingsPath, JSON.stringify({ ...settings, RemoteLibraryHostname: '127.0.0.1' }));
  fs.writeFileSync(path.join(profile, 'musikcube', 'playback.json'), JSON.stringify({ OutputPlugin: 'Null Output' }));

  const env = Object.fromEntries(Object.entries(process.env)
    .filter(([key]) => !['path', 'no_color'].includes(key.toLowerCase())));
  Object.assign(env, {
    Path: sdkBin + ';' + process.env.Path,
    APPDATA: profile,
    USERPROFILE: profile,
    HOME: profile,
    TERM: 'xterm-256color',
    MUSIKCORE_PLUGIN_DIR: path.join(sdkBin, 'plugins'),
  });

  async function checkTrackReorder(terminal, first, second, label) {
    const output = [];
    const capture = chunk => output.push(chunk);
    terminal.child.stdout.on('data', capture);
    try {
      await checkReorderContinuity(terminal, first, second, label);
    } finally {
      terminal.child.stdout.off('data', capture);
    }
    assert.doesNotMatch(Buffer.concat(output).toString('utf8'), /\.\.\./, label + ' repainted loaded rows as placeholders');
  }

  async function checkTrackRemoval(terminal, keep, remove) {
    const missing = [];
    const capture = () => {
      const screen = terminal.screen.text();
      if (!screen.includes(keep)) missing.push(screen);
    };
    terminal.events.on('update', capture);
    try {
      terminal.send('\x1bOF\x1b[3~');
      await terminal.expect(keep, { absent: remove });
    } finally {
      terminal.events.off('update', capture);
    }
    assert.equal(missing.length, 0, 'removing a track hid the remaining loaded row');
  }

  const offlineProfile = path.join(runtime, 'offline-profile');
  fs.mkdirSync(path.join(offlineProfile, 'musikcube'), { recursive: true });
  const [offlinePort] = await daemonPorts();
  fs.writeFileSync(path.join(offlineProfile, 'musikcube', 'settings.json'), JSON.stringify({
    LibraryType: 2,
    ControlPlaybackOnServer: true,
    RemoteLibraryViewed: true,
    RemoteLibraryHostname: '127.0.0.1',
    RemoteLibraryWssPort: offlinePort,
  }));
  const offline = new Terminal(runtime, {
    ...env, APPDATA: offlineProfile, USERPROFILE: offlineProfile, HOME: offlineProfile,
  }, 28, 130, {
    windowsHost,
  });
  try {
    await offline.waitFor(() => /connecting to server playback|server playback unavailable/.test(
      offline.screen.text()), 'offline server playback status');
    offline.send('n');
    await offline.waitFor(() => offline.screen.text().split('\n')[0].includes('play queue'), 'offline queue view');
    offline.send('s');
    await offline.expect('configure connection');
    offline.send('\x04');
    await offline.expectExit();
  } finally {
    offline.saveArtifacts(path.join(runtime, 'offline-startup'));
    await offline.close();
  }
  let server;
  const terminal = new Terminal(runtime, env, 28, 130, {
    windowsHost,
  });
  try {
    const first = 'Artist 001 - Album 01 - Track 01';
    const track = 'Artist 001 - Album 02 - Track 01';
    const second = 'Artist 001 - Album 02 - Track 02';
    await terminal.expect('┌─ artists');
    await terminal.expect(first);
    await terminal.expect('playback is stopped');
    const startupRows = terminal.screen.text().split('\n');
    assert.match(startupRows.at(-3), /repeat off/);
    assert.equal(startupRows.at(-2).trim(), '', 'one blank row separates transport and shortcuts');
    terminal.saveArtifacts(path.join(runtime, 'startup'));
    const startup = terminal.screen.svg();
    assert.ok(startup.includes('rgb(220,82,86)'), 'the focused frame uses musikcube red');
    assert.ok(startup.includes('rgb(66,66,56)'), 'the full-width shortcut bar has its own background');
    assert.ok(startup.includes('rgb(230,220,116)'), 'shortcut badges use musikcube yellow');

    function cell(text) {
      const lines = terminal.screen.text().split('\n');
      const y = lines.findIndex(line => line.includes(text));
      assert.ok(y >= 0, `expected a visible cell containing ${text}`);
      return [lines[y].indexOf(text) + 1, y + 1];
    }
    function mouseAt(x, y, button = 0, release = true) {
      const sequence = `\x1b[<${button};${x};${y}`;
      terminal.send(sequence + 'M' + (release ? sequence + 'm' : ''));
    }
    mouseAt(...cell('Artist 002'));
    await terminal.waitFor(() => terminal.screen.text().split('\n').some(line =>
      line.includes('Artist 002 - Album 01 - Track 01')), 'mouse selects a category');
    mouseAt(...cell('Artist 002 - Album 01 - Track 01'), 2);
    await terminal.expect('track actions');
    terminal.send('\x1b');
    await terminal.expect('tracks (sorted by album)', { absent: 'track actions' });
    const secondArtistTrack = 'Artist 002 - Album 01 - Track 01';
    // a release starts a new double-click candidate after the context click.
    mouseAt(...cell(secondArtistTrack));
    mouseAt(...cell(secondArtistTrack));
    await terminal.waitFor(() => terminal.screen.text().split('\n').slice(-4).some(line =>
      line.includes(secondArtistTrack)), 'double click plays a track');
    terminal.send('n\x18');
    await terminal.expect('playback is stopped');
    terminal.send('X');
    await terminal.expect('play queue', { absent: secondArtistTrack });
    terminal.send('t');
    await terminal.expect(first);
    const scrollArea = terminal.screen.text().split('\n');
    const border = scrollArea[3].length;
    const bottom = scrollArea.findIndex((line, index) => index > 3 && line.startsWith('└'));
    mouseAt(border, bottom, 0, false);
    await terminal.expect('Artist 010 - Album 10 - Track 10');
    mouseAt(border, 5, 32, false);
    terminal.send(`\x1b[<0;${border};5m`);
    await terminal.expect(first);
    for (let step = 0; step < 9; step++) mouseAt(...cell('tracks (sorted by album)'), 65, false);
    await terminal.expect('Artist 001 - Album 03 - Track 02', { absent: first });
    mouseAt(border, 5);
    await terminal.expect(first);
    mouseAt(...cell('settings'));
    await terminal.expect('library type: local');
    const settings = terminal.screen.svg();
    assert.match(settings, /fill="rgb\(220,82,86\)"[^>]*>[^<]*library type: local/);
    assert.match(settings, /fill="rgb\(220,220,220\)"[^>]*>[^<]*output driver:/);
    mouseAt(...cell('library type: local'));
    await terminal.expect('select library type');
    const chooser = terminal.screen.svg();
    assert.ok(chooser.includes('rgb(102,217,238)'), 'the chooser frame uses musikcube cyan');
    assert.ok(/fill="rgb\(66,66,56\)"\/>\r?\n<text[^>]*>select library type/.test(chooser),
      'the chooser title sits on the charcoal dialog background');
    terminal.saveArtifacts(path.join(runtime, 'settings-chooser'));
    terminal.send('\x1b');
    await terminal.expect('library type: local', { absent: 'select library type' });

    terminal.send('`');
    await terminal.expect('debug logs');
    await terminal.expect('musikcube-ratatui-');
    terminal.send('\x1b');

    terminal.send('t');
    await terminal.expect('tracks (sorted by album)', { absent: '┌─ artists' });
    await terminal.expect('Artist 001 - Album 01 - 1:20');
    terminal.saveArtifacts(path.join(runtime, 'tracks'));
    await terminal.expect('┌─ search');
    mouseAt(...cell('search'));
    terminal.send('Album 02');
    await terminal.expect(track, { absent: first });
    terminal.send('\x1b');
    await terminal.expect(first, { absent: '│Album 02' });
    terminal.send('\x1b\r');
    await terminal.expect('album actions');
    terminal.send('\x1b');
    await terminal.expect('tracks (sorted by album)', { absent: 'album actions' });
    terminal.send('\x1b[Z');
    terminal.send('Album 02');
    await terminal.expect(track, { absent: first });
    terminal.saveArtifacts(path.join(runtime, 'filtered'));

    const frames = [];
    const sample = () => frames.push(terminal.screen.text());
    terminal.events.on('update', sample);
    try {
      await terminal.resize(35, 180);
      await terminal.waitFor(() => terminal.screen.text().split('\n')[34]?.includes('^D  quit'), 'resized footer');
      assert.ok(frames.every(frame => frame.includes(track)), 'the visible track disappeared during resize');
    } finally {
      terminal.events.off('update', sample);
    }
    terminal.send('\x1bOBI');
    await terminal.expect('Title: ' + track);
    terminal.send('\x1b');
    await terminal.expect('tracks (sorted by album)', { absent: 'Track information' });
    terminal.send('\x1b\r');
    await terminal.expect('track actions');
    await terminal.expect('add to end of play queue');
    terminal.saveArtifacts(path.join(runtime, 'track-actions'));
    terminal.send('\x1bOF\x1bOA\x1bOA\r');
    await terminal.expect('tracks (sorted by album)', { absent: 'track actions' });
    terminal.send('\x1bOBa');
    terminal.send('n');
    await terminal.waitFor(() => terminal.screen.text().split('\n')[0].includes('play queue'), 'queue title');
    await terminal.expect(track);
    await terminal.expect(second);
    await checkTrackReorder(terminal, track, second, 'Ratatui queue');
    terminal.saveArtifacts(path.join(runtime, 'queue'));
    terminal.send('\x1bOH\r');
    await terminal.waitFor(() => terminal.screen.text().split('\n').slice(-5).some(line =>
      line.includes(track) && line.includes('Artist 001')), 'active track in transport strip');
    terminal.send('\x18');
    await terminal.expect('playback is stopped');

    terminal.send('\x1bs');
    await terminal.expect('Save queue as playlist');
    terminal.send('Ratatui Smoke\r');
    await terminal.expect('play queue', { absent: 'Save queue as playlist' });
    await checkTrackRemoval(terminal, track, second);
    terminal.send('b2');
    await terminal.expect('┌─ albums');
    terminal.send('\x1bOB');
    await terminal.expect(track, { absent: first });
    const browserRows = terminal.screen.text().split('\n');
    const sidebar = browserRows[0].indexOf('┐') + 1;
    const browseBottom = browserRows.findIndex(line => line.startsWith('└'));
    mouseAt(sidebar, browseBottom, 0, false);
    await terminal.expect('Artist 010 - Album 10 - Track 01', { absent: track });
    mouseAt(sidebar, 2, 32, false);
    terminal.send(`\x1b[<0;${sidebar};2m\x1bOB`);
    await terminal.expect(track, { absent: first });
    terminal.send('\x06');
    terminal.send('\x1b[Z\x1bOA');
    await terminal.expect(first, { absent: track });
    terminal.send('\tAlbum 02');
    await terminal.expect(track, { absent: first });
    terminal.send('\t\x1b\r');
    await terminal.expect('album actions');
    terminal.send('\x1b');
    await terminal.expect('tracks (sorted by album)', { absent: 'album actions' });
    terminal.saveArtifacts(path.join(runtime, 'browse-tracks'));
    terminal.send('nb');
    await terminal.expect(track, { absent: first });
    terminal.send('\x1b\r');
    await terminal.expect('album actions');
    terminal.send('\x1b');
    await terminal.expect('tracks (sorted by album)', { absent: 'album actions' });
    terminal.send('\x1b[Z\x1b[Z\r');
    await terminal.waitFor(() => terminal.screen.text().split('\n').slice(-5).some(line =>
      line.includes(track) && line.includes('Artist 001')), 'Enter plays from the highlighted album');
    terminal.send('\x18');
    await terminal.expect('playback is stopped');
    terminal.send('6');
    await terminal.expect('select category');
    terminal.send('\x1b');
    terminal.send('5');
    await terminal.expect('Ratatui Smoke');
    await terminal.expect(second);
    terminal.send('\t');
    await checkTrackReorder(terminal, track, second, 'Ratatui playlist');
    await checkTrackRemoval(terminal, track, second);
    terminal.send('\x1b[Z\r');
    await terminal.expect(track);
    terminal.send('\x18');
    await terminal.expect('playback is stopped');
    terminal.send('b');
    await terminal.expect(track, { absent: first });
    terminal.send('\x1bOC\x1bOB\x1bOB\r');
    await terminal.waitFor(() => terminal.screen.text().split('\n').slice(-5).some(line =>
      line.includes(second)), 'Enter starts the highlighted second track');
    terminal.send('n');
    await terminal.expect('Artist 001 - Album 02 - Track 10');
    terminal.send('\x18');
    await terminal.expect('playback is stopped');
    terminal.send('d');
    await terminal.expect('tracks in');
    await terminal.expect(first);
    terminal.send('s');
    await terminal.expect('library type: local');
    await terminal.expect('browse (SPACE to add)');
    await terminal.expect('music paths');
    terminal.saveArtifacts(path.join(runtime, 'settings'));
    terminal.send('\r');
    await terminal.expect('select library type');
    await terminal.expect('remote');
    terminal.send('\x1b');
    await terminal.expect('library type: local', { absent: 'select library type' });
    terminal.send('\r');
    await terminal.expect('select library type');
    const [metadataPort, audioPort] = await daemonPorts();
    const password = 'ratatui-smoke-fixture';
    const serverProfile = path.join(runtime, 'server-profile');
    fs.mkdirSync(serverProfile);
    fs.cpSync(path.join(profile, 'musikcube'), path.join(serverProfile, 'musikcube'), { recursive: true });
    const serverSettings = JSON.stringify({
      websocket_server_enabled: true,
      http_server_enabled: true,
      websocket_server_port: metadataPort,
      http_server_port: audioPort,
      use_ipv6: false,
      password,
    });
    for (const name of ['plugin_remoteserver.json', 'plugin_musikcubeserver(wss,http).json']) {
      fs.writeFileSync(path.join(serverProfile, 'musikcube', name), serverSettings);
    }
    server = new Terminal(runtime, {
      ...env, APPDATA: serverProfile, USERPROFILE: serverProfile, HOME: serverProfile,
    }, 28, 130, {
      windowsHost,
    });
    await server.expect('playback is stopped');
    await new Promise((resolve, reject) => {
      const connection = require('node:net').createConnection(metadataPort, '127.0.0.1');
      connection.once('connect', () => { connection.destroy(); resolve(); });
      connection.once('error', reject);
      connection.setTimeout(5000, () => connection.destroy(new Error('metadata listener timed out')));
    });

    terminal.send('\x1bOB\r');
    await terminal.expect('remote connection (Esc to save and close)');
    terminal.send('\x15127.0.0.1\t\x15' + metadataPort + '\t\x15' + audioPort + '\t' + password);
    await terminal.expect('*'.repeat(password.length));
    assert.ok(!terminal.screen.text().includes(password), 'the password must stay masked');
    terminal.send('\t ');
    await terminal.expect('musikcube and tls');
    terminal.send('\r ');
    await terminal.expect('[ ] use tls', { absent: 'musikcube and tls' });
    terminal.send('\t\t\t\r');
    await terminal.expect('select transcoder format');
    terminal.send('\x1bOH\x1bOB\r');
    await terminal.expect('format: opus', { absent: 'select transcoder format' });
    terminal.send('\t\r');
    await terminal.expect('select transcoder bitrate');
    terminal.send('\x1bOH\x1bOB\r');
    await terminal.expect('bitrate: 96', { absent: 'select transcoder bitrate' });
    terminal.send('\t\r');
    await terminal.expect('playback mode');
    terminal.send('\x1b');
    terminal.saveArtifacts(path.join(runtime, 'remote-connection'));
    terminal.send('\x1b');
    await terminal.expect('configure connection', { absent: 'remote connection (Esc to save and close)' });
    await terminal.expect('connected to ws://127.0.0.1:' + metadataPort, { absent: 'not connected' });
    const saved = JSON.parse(fs.readFileSync(settingsPath));
    assert.equal(saved.RemoteLibraryHostname, '127.0.0.1');
    assert.equal(saved.RemoteLibraryWssPort, metadataPort);
    assert.equal(saved.RemoteLibraryHttpPort, audioPort);
    assert.equal(saved.RemoteLibraryPassword, password);
    assert.equal(saved.RemoteLibraryTranscoderFormat, 'opus');
    assert.equal(saved.RemoteLibraryTranscoderBitrate, 96);

    terminal.send('\t\r');
    await terminal.expect('remote connection (Esc to save and close)');
    await terminal.expect('format: opus');
    terminal.send('\x1b[Z\r');
    await terminal.expect('│ remote');
    terminal.send('\x1bOB\r');
    await terminal.expect('> playback mode: remote');
    terminal.send('\r\x1bOA\r');
    await terminal.expect('> playback mode: streaming');
    terminal.send('\x1b');
    await terminal.expect('configure connection', { absent: 'remote connection (Esc to save and close)' });
    terminal.send('t');
    await terminal.expect(track);
    terminal.send('s');
    await terminal.expect('configure connection');
    const settingsFocus = async label => {
      await terminal.waitFor(() => terminal.screen.svg().split('\n').some(line =>
        line.includes('fill="rgb(220,82,86)"') && line.includes(label)),
      'settings focus on ' + label);
    };
    terminal.send('\x1b[Z');
    await settingsFocus('library type: remote');
    for (const label of ['configure connection', 'output driver:', 'output device:']) {
      terminal.send('\t');
      await settingsFocus(label);
    }
    terminal.send('\r');
    await terminal.expect('select output device');
    await terminal.expect('│ default');
    terminal.send('\x1bOH\r');
    await terminal.expect('output device: default', { absent: 'select output device' });
    await settingsFocus('output device:');
    terminal.send('\x1bOA');
    await settingsFocus('output driver:');
    terminal.send('\x1bOB');
    await settingsFocus('output device:');
    for (const label of ['output driver:', 'configure connection', 'library type: remote']) {
      terminal.send('\x1b[Z');
      await settingsFocus(label);
    }
    terminal.send('\x1bOB');
    await settingsFocus('configure connection');
    terminal.send('\x1bOB');
    await settingsFocus('output driver:');
    terminal.send('\x1bOA');
    await settingsFocus('configure connection');
    terminal.send('\x1bOA');
    await settingsFocus('library type: remote');
    terminal.send('\r');
    await terminal.expect('select library type');
    terminal.send('\x1bOA\r');
    await terminal.expect('library type: local', { absent: 'select library type' });

    terminal.send('\x1b[Z');
    await settingsFocus('advanced settings');
    mouseAt(...cell('output driver:'));
    await terminal.expect('select output driver');
    terminal.send('\x1b');
    await terminal.expect('library type: local');
    terminal.send('\r');
    await terminal.expect('select output driver');
    terminal.send('\x1b');
    await terminal.expect('output driver:', { absent: 'select output driver' });
    const mode = terminal.screen.text().includes('playback mode: gapless') ? 'gapless' : 'crossfade';
    const alternate = mode === 'gapless' ? 'crossfade' : 'gapless';
    mouseAt(...cell(`playback mode: ${mode}`));
    await terminal.expect('ENTER  select');
    terminal.send(mode === 'gapless' ? '\x1bOB\r' : '\x1bOA\r');
    await terminal.expect(`playback mode: ${alternate}`);

    mouseAt(...cell('> advanced settings'));
    await terminal.expect('ENTER  edit');
    await terminal.expect('5000');
    assert.match(terminal.screen.svg(),
      /fill="rgb\(230,220,116\)"\/>\r?\n<text[^>]*> ENTER <\/text>/);
    await terminal.expect('advanced settings', { absent: 'sync metadata on startup' });
    terminal.saveArtifacts(path.join(runtime, 'advanced-settings'));
    terminal.send('\r');
    await terminal.expect('ENTER  save');
    terminal.send('\x15invalid\r');
    await terminal.expect('Enter a value allowed by the setting schema.');
    terminal.send('\x154321');
    mouseAt(...cell('ENTER  save'));
    await terminal.expect('4321', { absent: 'ENTER  save' });
    mouseAt(...cell('ESC  close'));
    await terminal.expect('> advanced settings', { absent: 'ENTER  edit' });

    mouseAt(...cell('> server setup'));
    await terminal.expect('M-s  save');
    await terminal.expect('metadata server enabled');
    await terminal.expect('audio streaming enabled');
    await terminal.expect('maximum active transcoders:');
    await terminal.expect('password:');
    terminal.saveArtifacts(path.join(runtime, 'server-setup'));
    const metadataPortRow = () => {
      const lines = terminal.screen.text().split('\n');
      return lines[lines.findIndex(line => line.includes('metadata server enabled')) + 1];
    };
    const originalPort = Number(metadataPortRow().match(/port: *(\d+)/)[1]);
    const [updatedPort] = await daemonPorts();
    terminal.send('\t\x15' + updatedPort);
    await terminal.waitFor(() => metadataPortRow().includes(String(updatedPort)), 'edited metadata port');
    mouseAt(...cell('ESC  cancel'));
    await terminal.expect('> server setup', { absent: 'M-s  save' });
    mouseAt(...cell('> server setup'));
    await terminal.waitFor(() => metadataPortRow()?.includes(String(originalPort)), 'discarded metadata port');

    terminal.send('\t\x150\x1bs');
    await terminal.expect('enter a valid metadata port');
    terminal.send('\x15' + updatedPort);
    await terminal.waitFor(() => metadataPortRow().includes(String(updatedPort)), 'corrected metadata port');
    mouseAt(...cell('M-s  save'));
    await terminal.expect('> server setup', { absent: 'M-s  save' });
    mouseAt(...cell('> server setup'));
    await terminal.waitFor(() => metadataPortRow()?.includes(String(updatedPort)), 'saved metadata port');
    mouseAt(...cell('ESC  cancel'));
    await terminal.expect('> server setup', { absent: 'M-s  save' });

    mouseAt(...cell('> configure plugins'));
    await terminal.expect('ENTER  configure');
    await terminal.expect('GME decoder');
    const gme = cell('GME decoder');
    const expectLoopSetting = value => terminal.waitFor(() => terminal.screen.text().split('\n').some(line =>
      line.includes('always_loop_forever') && line.includes(value)), 'always_loop_forever set to ' + value);
    mouseAt(...gme);
    terminal.send('\r');
    await expectLoopSetting('false');
    terminal.send('\r');
    await terminal.expect('ESC  cancel');
    terminal.send('\x1bOB\r');
    await expectLoopSetting('true');
    terminal.send('\x1b');
    await terminal.expect('ENTER  configure', { absent: 'always_loop_forever' });
    terminal.send('\r');
    await expectLoopSetting('true');
    terminal.saveArtifacts(path.join(runtime, 'plugin-settings'));
    terminal.send('\x04');
    const exitTimeout = setTimeout(() => terminal.child.kill(), 10_000);
    try {
      await terminal.closed;
    } finally {
      clearTimeout(exitTimeout);
    }
    assert.equal(terminal.result.code, 0, JSON.stringify(terminal.result));
    console.log(`Ratatui smoke passed. Captures: ${runtime}`);
  } catch (error) {
    terminal.saveArtifacts(runtime);
    terminal.child.kill();
    throw new Error(`Smoke failed. See ${runtime}`, { cause: error });
  } finally {
    if (server) {
      server.saveArtifacts(path.join(runtime, 'server'));
      if (!server.result) server.send('\x04');
      await server.close();
    }
  }
}

main().catch(error => {
  console.error(error);
  process.exitCode = 1;
});
