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

/// \param binaries  The directory containing the executables.
/// \param temporary  A directory for the test's own use.
async function run (binaries, temporary) {
    const exe = path.join (binaries, 'pstore-brokerd' + (is_windows ? '.exe' : ''));
    // We must set pipe-path to avoid this broker interacting with another.
    const pipe_path = is_windows ? '\\\\.\\pipe\\pstore_lws_broker' : path.join (temporary, 'pipe');
    const server = await start_server (
        exe, [ '--pipe-path', pipe_path, '--http-port', '0', '--announce-http-port' ],
        /^HTTP listening on port ([0-9]+)\r?\n/m);
    try {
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
    } finally {
        server.child.kill ('SIGKILL');
    }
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
