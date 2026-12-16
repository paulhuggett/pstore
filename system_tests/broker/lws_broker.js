//===- system_tests/broker/lws_broker.js ----------------------------------===//
//===----------------------------------------------------------------------===//
//
// Part of the pstore project, under the Apache License v2.0 with LLVM Exceptions.
// See https://github.com/paulhuggett/pstore/blob/master/LICENSE.txt for license
// information.
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
//
//===----------------------------------------------------------------------===//
// Checks the broker's use of the libwebsockets-based HTTP server. The server itself is tested by
// ../httpd/lws_httpd.js.
//
// Usage: node lws_broker.js <binaries-directory>
'use strict';

const assert = require ('assert');
const child_process = require ('child_process');
const fs = require ('fs');
const net = require ('net');
const os = require ('os');
const path = require ('path');
const tls = require ('tls');

const {host, is_windows, opcode, is_uptime, request, start_server, with_timeout, ws_client, ws_connect} =
    require ('../httpd/http_client.js');

/// Runs the "poker" tool to send a message to the broker.
function poke (binaries, pipe_path, args) {
    const exe = path.join (binaries, 'pstore-broker-poker' + (is_windows ? '.exe' : ''));
    const child = child_process.spawn (exe, [ '--pipe-path', pipe_path, ...args ], {stdio : 'inherit'});
    return with_timeout (new Promise ((resolve, reject) => {
        child.on ('error', reject);
        child.on ('exit', code => code === 0 ? resolve () : reject (new Error (`poker: ${code}`)));
    }), `poker ${args}`);
}

/// Resolves to true if a connection to the address is accepted.
function accepts_connection (address, port) {
    return new Promise (resolve => {
        const socket = net.connect ({host : address, port, timeout : 2000});
        const done = result => {
            socket.destroy ();
            resolve (result);
        };
        socket.on ('connect', () => done (true));
        socket.on ('error', () => done (false));
        socket.on ('timeout', () => done (false));
    });
}

/// Resolves to the error code with which a TLS connection fails or to null if it's successful.
function tls_error (server, options) {
    return with_timeout (new Promise (resolve => {
        const socket = tls.connect ({host, port : server.port, ...options});
        socket.on ('secureConnect', () => {
            socket.destroy ();
            resolve (null);
        });
        socket.on ('error', error => resolve (error.code));
    }), 'TLS connection');
}

/// Starts a broker which keeps its certificate in the \p temporary directory.
async function start_broker (binaries, temporary, scheme, args = []) {
    const exe = path.join (binaries, 'pstore-brokerd' + (is_windows ? '.exe' : ''));
    // We must set pipe-path to avoid this broker interacting with another.
    const pipe_path = is_windows ? '\\\\.\\pipe\\pstore_lws_broker' : path.join (temporary, 'pipe');
    const server = await start_server (
        exe, [ '--pipe-path', pipe_path, '--http-port', '0', '--announce-http-port', ...args ],
        new RegExp (`^${scheme} listening on port ([0-9]+)\\r?\\n`, 'm'),
        {HOME : temporary, LOCALAPPDATA : temporary});
    return {...server, pipe_path};
}

async function stop_broker (binaries, server) {
    await poke (binaries, server.pipe_path, [ '--kill' ]);
    assert.deepStrictEqual (await with_timeout (server.exited, 'exit'), {code : 0, signal : null});
}

/// Checks the certificate that the broker creates for itself.
async function check_certificate (server, directory) {
    console.log ('certificate');
    if (!is_windows) {
        assert.strictEqual (fs.statSync (directory).mode & 0o777, 0o700);
        assert.strictEqual (fs.statSync (path.join (directory, 'key.pem')).mode & 0o777, 0o600);
    }
    assert.strictEqual (await tls_error (server, {ca : server.ca, servername : 'localhost'}), null);
    assert.strictEqual (await tls_error (server, {ca : server.ca, servername : 'example.com'}),
                        'ERR_TLS_CERT_ALTNAME_INVALID');
    assert.strictEqual (await tls_error (server, {servername : 'localhost'}),
                        'DEPTH_ZERO_SELF_SIGNED_CERT');
    // There's no plain-text access.
    await assert.rejects (request ({port : server.port}, {path : '/', agent : false}));
    await assert.rejects (ws_connect ({port : server.port}, '/uptime'));
}

/// Checks the broker's pages and channels. Resolves to its certificate.
/// \param binaries  The directory containing the executables.
/// \param temporary  A directory for the test's own use.
async function check_broker (binaries, temporary) {
    const certificate_directory =
        path.join (temporary, is_windows ? 'pstore' : '.pstore', 'broker');
    const certificate = path.join (certificate_directory, 'cert.pem');
    const server = await start_broker (binaries, temporary, 'HTTPS');
    const pipe_path = server.pipe_path;
    try {
        server.ca = fs.readFileSync (certificate);
        server.servername = 'localhost';
        await check_certificate (server, certificate_directory);

        console.log ('pages');
        const index = await request (server, {path : '/', agent : false});
        assert.strictEqual (index.status, 200);
        assert.match (index.body, /Hello from the pstore HTTP server/);
        const version = await request (server, {path : '/cmd/version', agent : false});
        assert.match (JSON.parse (version.body).version, /^[0-9]+\.[0-9]+$/);

        console.log ('interfaces');
        assert.ok (await accepts_connection (host, server.port));
        const external = Object.values (os.networkInterfaces ())
                             .flat ()
                             .find (a => !a.internal && (a.family === 'IPv4' || a.family === 4));
        if (external !== undefined) {
            assert.ok (!await accepts_connection (external.address, server.port),
                       'the server must only be accessible from this machine');
        }

        console.log ('uptime channel');
        const uptime = await ws_connect (server, '/uptime');
        assert.ok (uptime instanceof ws_client, `WebSocket refused: ${uptime}`);
        const t1 = JSON.parse ((await uptime.next_matching (is_uptime)).payload).uptime;
        const t2 = JSON.parse ((await uptime.next_matching (is_uptime)).payload).uptime;
        assert.strictEqual (t2, t1 + 1);

        console.log ('commits channel');
        const commits = await Promise.all ([ 1, 2 ].map (() => ws_connect (server, '/commits')));
        commits.forEach (c => assert.ok (c instanceof ws_client, `WebSocket refused: ${c}`));
        for (let expected = 1; expected <= 3; ++expected) {
            // The store doesn't exist so the garbage collector will exit without doing anything.
            await poke (binaries, pipe_path, [ 'GC', path.join (temporary, 'missing.db') ]);
            for (const c of commits) {
                const m = await c.next_message ();
                assert.strictEqual (m.op, opcode.text);
                assert.deepStrictEqual (JSON.parse (m.payload), {commits : expected});
            }
        }

        console.log ('refusals');
        assert.strictEqual (await ws_connect (server, '/missing'), 404);
        assert.strictEqual (await ws_connect (server, '/uptime', {Origin : 'https://example.com'}),
                            403);

        console.log ('shutdown');
        const start = Date.now ();
        await poke (binaries, pipe_path, [ '--kill' ]);
        for (const c of [uptime, ...commits]) {
            assert.strictEqual (await c.close_code (), 1001);
        }
        assert.deepStrictEqual (await with_timeout (server.exited, 'exit'), {code : 0, signal : null});
        assert.ok (Date.now () - start < 5000);
        // Clients that trust the certificate must be able to rely on it.
        assert.deepStrictEqual (fs.readFileSync (certificate), server.ca);
        return server.ca;
    } finally {
        server.child.kill ('SIGKILL');
    }
}

/// Checks that a restarted broker has the same certificate.
async function check_restart (binaries, temporary, ca) {
    console.log ('restart');
    const server = await start_broker (binaries, temporary, 'HTTPS');
    try {
        assert.strictEqual (await tls_error (server, {ca, servername : 'localhost'}), null);
        await stop_broker (binaries, server);
    } finally {
        server.child.kill ('SIGKILL');
    }
}

/// Checks the --disable-tls switch.
async function check_plain_text (binaries, temporary) {
    console.log ('plain-text');
    const server = await start_broker (binaries, temporary, 'HTTP', [ '--disable-tls' ]);
    try {
        assert.strictEqual ((await request (server, {path : '/', agent : false})).status, 200);
        const uptime = await ws_connect (server, '/uptime');
        assert.ok (uptime instanceof ws_client, `WebSocket refused: ${uptime}`);
        assert.ok (!fs.existsSync (path.join (temporary, is_windows ? 'pstore' : '.pstore')));
        await stop_broker (binaries, server);
    } finally {
        server.child.kill ('SIGKILL');
    }
}

/// Checks that the broker rejects TLS switches that don't make sense.
function check_switches (binaries) {
    console.log ('switches');
    const exe = path.join (binaries, 'pstore-brokerd' + (is_windows ? '.exe' : ''));
    for (const args of [[ '--tls-cert', 'a' ], [ '--tls-key', 'a' ],
                        [ '--disable-tls', '--tls-cert', 'a', '--tls-key', 'b' ]]) {
        const {status, stderr} = child_process.spawnSync (exe, args, {timeout : 10000});
        assert.strictEqual (status, 1);
        assert.match (stderr.toString (), /--tls-cert/);
    }
}

async function run (binaries, temporary) {
    check_switches (binaries);
    // This must be first because it checks that no certificate is created.
    await check_plain_text (binaries, temporary);
    const ca = await check_broker (binaries, temporary);
    await check_restart (binaries, temporary, ca);
}

async function main (binaries) {
    const temporary = fs.mkdtempSync (path.join (os.tmpdir (), 'pstore-'));
    try {
        await run (binaries, temporary);
    } finally {
        fs.rmSync (temporary, {recursive : true, force : true});
    }
}

main (process.argv[2]).then (() => {
    console.log ('PASSED');
    process.exit (0);
}, error => {
    console.error (error);
    process.exit (1);
});
