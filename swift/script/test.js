const { execFileSync, spawn } = require('node:child_process');
const { randomBytes } = require('node:crypto');
const { once } = require('node:events');
const { mkdirSync, mkdtempSync, rmSync, symlinkSync, writeFileSync } = require('node:fs');
const { createServer } = require('node:net');
const { join } = require('node:path');

async function ports() {
    const sockets = [createServer(), createServer()];
    try {
        return await Promise.all(sockets.map(async socket => {
            socket.listen(0, '127.0.0.1');
            await once(socket, 'listening');
            return socket.address().port;
        }));
    } finally {
        for (const socket of sockets) {
            socket.close();
        }
    }
}

/* uncompressed silent PCM with real RIFF metadata, independent of external encoders. */
function silence(title, seconds) {
    function chunk(tag, bytes) {
        const header = Buffer.alloc(8);
        header.write(tag);
        header.writeUInt32LE(bytes.length, 4);
        return Buffer.concat([header, bytes, Buffer.alloc(bytes.length % 2)]);
    }
    /* taglib reads the front cover from the WAV's embedded ID3v2.3 picture. */
    function frame(id, data) {
        const header = Buffer.alloc(10);
        header.write(id);
        header.writeUInt32BE(data.length, 4);
        return Buffer.concat([header, data]);
    }
    const cover = Buffer.from('iVBORw0KGgoAAAANSUhEUgAAAAEAAAABCAQAAAC1HAwCAAAAC0lEQVR42mNk+A8AAQUBAScY42YAAAAASUVORK5CYII=', 'base64');
    const tags = Buffer.concat([
        frame('TIT2', Buffer.from('\0' + title)),
        frame('TPE1', Buffer.from('\0Artist')),
        frame('TALB', Buffer.from('\0Album')),
        frame('TCON', Buffer.from('\0Jazz')),
        frame('APIC', Buffer.concat([Buffer.from('\0image/png\0\x03\0'), cover])),
    ]);
    const header = Buffer.from([73, 68, 51, 3, 0, 0, 0, 0, tags.length >> 7, tags.length & 127]);
    const format = Buffer.from('0100010044ac00008858010002001000', 'hex');
    return chunk('RIFF', Buffer.concat([
        Buffer.from('WAVE'), chunk('fmt ', format), chunk('id3 ', Buffer.concat([header, tags])),
        chunk('data', Buffer.alloc(44100 * 2 * seconds)),
    ]));
}

async function test(workspace, build, sdk, runClient, { timeout = 75000, trackSeconds } = {}) {
    const runtime = join(sdk, 'share/musikcube');
    const executable = join(build, 'test-server');
    execFileSync('clang', ['tests/server.c', '-I' + join(sdk, 'include'), '-L' + runtime, '-lmusikcore',
        '-Xlinker', '-rpath', '-Xlinker', runtime, '-o', executable], { cwd: workspace, stdio: 'inherit' });

    const root = mkdtempSync(join(build, 'profile-'));
    try {
        const plugins = join(root, 'plugins');
        const serverPlugins = join(root, 'server-plugins');
        const music = join(root, 'music');
        const server = join(root, 'server');
        const client = join(root, 'client');
        mkdirSync(join(server, 'musikcube'), { recursive: true });
        mkdirSync(join(client, 'musikcube'), { recursive: true });
        /* the client can inspect the server plugin without opening public listeners. */
        writeFileSync(join(client, 'musikcube/plugin_remoteserver.json'), JSON.stringify({
            websocket_server_enabled: false, http_server_enabled: false,
        }));
        mkdirSync(music);
        mkdirSync(plugins);
        mkdirSync(serverPlugins);
        for (const plugin of ['nullout', 'server', 'ffmpegdecoder', 'taglibreader', 'httpdatastream', 'supereqdsp']) {
            const file = 'lib' + plugin + '.dylib';
            symlinkSync(join(runtime, 'plugins', file), join(serverPlugins, file));
            symlinkSync(join(runtime, 'plugins', file), join(plugins, file));
        }
        writeFileSync(join(music, '01.wav'), silence('First', trackSeconds ?? 3));
        writeFileSync(join(music, '02.wav'), silence('Second', trackSeconds ?? 5));
        const [port, audio] = await ports();
        const password = randomBytes(16).toString('hex');
        writeFileSync(join(server, 'musikcube/plugin_remoteserver.json'), JSON.stringify({
            websocket_server_enabled: true, websocket_server_port: port,
            http_server_enabled: true, http_server_port: audio, use_ipv6: false, password,
        }));
        const child = spawn(executable, [serverPlugins, music], {
            env: { ...process.env, XDG_CONFIG_HOME: server }, stdio: ['pipe', 'pipe', 'inherit'],
        });
        const closed = once(child, 'close');
        const deadline = setTimeout(() => child.kill('SIGKILL'), timeout);
        try {
            const [ready] = await Promise.race([once(child.stdout, 'data'), closed]);
            if (ready?.toString().trim() !== 'ready') {
                throw new Error('Swift test server failed to start');
            }
            const env = {
                XDG_CONFIG_HOME: client,
                MUSIKCORE_TEST_PLUGINS: plugins,
                MUSIKCORE_TEST_MUSIC: music,
                MUSIKCORE_TEST_LIBRARY: join(server, 'musikcube/1'),
                MUSIKCORE_TEST_PORT: port,
                MUSIKCORE_TEST_AUDIO_PORT: audio,
                MUSIKCORE_TEST_PASSWORD: password,
            };
            await runClient(env);
        } finally {
            child.stdin.end();
            const [code] = await closed;
            clearTimeout(deadline);
            if (code !== 0) {
                throw new Error('Swift test server failed to shut down');
            }
        }
    } finally {
        rmSync(root, { recursive: true, force: true });
    }
}

module.exports = { test };
