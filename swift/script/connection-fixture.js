const { once } = require('node:events');
const { createServer } = require('node:http');
const { connect, createServer: createProxy } = require('node:net');

/* only the connection tests use this port. keep the other clients on the real server
while forcing a disconnect or holding the initial connection before authentication. */
async function connections(port) {
    const host = '127.0.0.1';
    const clients = new Set();
    let accepting = true;
    const waiting = Promise.withResolvers();

    /* hold new sockets open until the test asks to resume. the client can
    cancel while its request is outstanding without racing the real server. */
    const proxy = createProxy(client => {
        clients.add(client);
        client.on('error', () => client.destroy());
        client.on('close', () => clients.delete(client));

        if (!accepting) {
            waiting.resolve();
            return;
        }

        const server = connect(port, host);
        server.on('error', () => server.destroy());
        server.on('close', () => client.destroy());
        client.on('close', () => server.destroy());
        client.pipe(server).pipe(client);
    });

    const disconnect = () => {
        for (const client of clients) {
            client.destroy();
        }
    };

    /* a separate loopback port lets Swift synchronize with the proxy even
    when all playback connections are blocked or disconnected. */
    const control = createServer(async (request, response) => {
        switch (request.url) {
            case '/hold':
                accepting = false;
                break;
            case '/waiting':
                await waiting.promise;
                break;
            case '/resume':
                accepting = true;
                disconnect();
                break;
            case '/disconnect':
                disconnect();
                break;
            default:
                response.statusCode = 404;
        }
        response.end();
    });

    for (const server of [proxy, control]) {
        server.listen(0, host);
        await once(server, 'listening');
    }

    return {
        env: {
            MUSIKCORE_TEST_PROXY: proxy.address().port,
            MUSIKCORE_TEST_CONTROL: control.address().port,
        },
        close() {
            disconnect();
            proxy.close();
            control.close();
            control.closeAllConnections();
        },
    };
}

module.exports = { connections };
