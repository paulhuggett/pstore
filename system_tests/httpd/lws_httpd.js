//===- system_tests/httpd/lws_httpd.js ------------------------------------===//
//===----------------------------------------------------------------------===//
//
// Part of the pstore project, under the Apache License v2.0 with LLVM Exceptions.
// See https://github.com/paulhuggett/pstore/blob/master/LICENSE.txt for license
// information.
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
//
//===----------------------------------------------------------------------===//
// Exercises the libwebsockets-based pstore-httpd. Uses only Node.js's built-in modules.
//
// Usage: node lws_httpd.js <binaries-directory> <temporary-path> [<openssl-tool-path>]
'use strict';

const assert = require ('assert');
const child_process = require ('child_process');
const crypto = require ('crypto');
const fs = require ('fs');
const http = require ('http');
const http2 = require ('http2');
const https = require ('https');
const net = require ('net');
const path = require ('path');
const tls = require ('tls');

const host = '127.0.0.1';
const step_timeout = 10 * 1000;
const is_windows = process.platform === 'win32';

const opcode = {text : 1, binary : 2, close : 8, ping : 9, pong : 10};

/// Fails if the promise isn't settled within a reasonable time.
function with_timeout (promise, what) {
    let timer;
    const timeout = new Promise ((_, reject) => {
        timer = setTimeout (() => reject (new Error (`timeout: ${what}`)), step_timeout);
    });
    return Promise.race ([ promise, timeout ]).finally (() => clearTimeout (timer));
}

// Starting and stopping the server
// --------------------------------

async function start_server (exe, args) {
    const child = child_process.spawn (exe, [ '--port', '0', ...args ],
                                       {stdio : [ 'ignore', 'pipe', 'inherit' ]});
    const exited = new Promise (resolve => child.on ('exit', (code, signal) => resolve ({code, signal})));
    const port = await with_timeout (new Promise ((resolve, reject) => {
        let output = '';
        child.stdout.on ('data', data => {
            output += data;
            const match = /^Listening on port ([0-9]+)\r?\n/m.exec (output);
            if (match) {
                resolve (Number (match[1]));
            }
        });
        exited.then (status => reject (new Error (`server exited: ${JSON.stringify (status)}`)))
            .catch (reject);
    }), 'server start');
    return {child, exited, port};
}

// HTTP
// ----

/// Sends an HTTP/1.1 request.
function request (server, options) {
    const module = server.ca ? https : http;
    return with_timeout (new Promise ((resolve, reject) => {
        const req = module.request ({host, port : server.port, ca : server.ca, ...options}, res => {
            const chunks = [];
            res.on ('data', chunk => chunks.push (chunk));
            res.on ('end', () => resolve ({
                status : res.statusCode,
                version : res.httpVersion,
                headers : res.headers,
                body : Buffer.concat (chunks).toString ()
            }));
        });
        req.on ('error', reject);
        req.end (options.body);
    }), `${options.method || 'GET'} ${options.path}`);
}

/// Sends a request on an established HTTP/2 session.
function request2 (session, headers) {
    return with_timeout (new Promise ((resolve, reject) => {
        const stream = session.request (headers);
        const result = {body : ''};
        stream.on ('response', h => {
            result.status = h[':status'];
            result.headers = h;
        });
        stream.setEncoding ('utf8');
        stream.on ('data', chunk => result.body += chunk);
        stream.on ('end', () => resolve (result));
        stream.on ('error', reject);
        stream.end ();
    }), `HTTP/2 ${JSON.stringify (headers)}`);
}

/// The checks that don't depend on the HTTP version. \p get issues a request given its method and
/// path.
async function check_content (get) {
    const index = await get ('GET', '/');
    assert.strictEqual (index.status, 200);
    assert.strictEqual (index.headers['content-type'], 'text/html');
    assert.strictEqual (index.headers['server'], 'pstore-http');
    assert.strictEqual (Number (index.headers['content-length']), index.body.length);
    assert.ok (index.headers['date']);
    assert.ok (index.headers['last-modified']);
    assert.match (index.body, /Hello from the pstore HTTP server!/);
    assert.deepStrictEqual ((await get ('GET', '/index.html')).body, index.body);

    const head = await get ('HEAD', '/');
    assert.strictEqual (head.status, 200);
    assert.strictEqual (head.headers['content-length'], index.headers['content-length']);
    assert.strictEqual (head.body, '');

    const version = await get ('GET', '/cmd/version');
    assert.strictEqual (version.status, 200);
    assert.strictEqual (version.headers['content-type'], 'application/json');
    assert.match (JSON.parse (version.body).version, /^[0-9]+\.[0-9]+$/);

    assert.strictEqual ((await get ('GET', '/missing')).status, 404);
    assert.strictEqual ((await get ('GET', '/cmd/missing')).status, 404);
    assert.strictEqual ((await get ('GET', '/../../../../etc/passwd')).status, 404);

    const del = await get ('DELETE', '/');
    assert.strictEqual (del.status, 405);
    assert.strictEqual (del.headers['allow'], 'GET, HEAD');
}

// WebSockets
// ----------

/// The example key and the server's expected response from RFC 6455 section 1.3.
const ws_sample_key = 'dGhlIHNhbXBsZSBub25jZQ==';
const ws_sample_accept = 's3pPLMBiTxaQ9kYGzzhZRbK+xOo=';

/// A minimal WebSocket client which runs on any duplex stream.
class ws_client {
    constructor (stream, initial) {
        this.stream = stream;
        this.buffer = Buffer.alloc (0);
        this.frames = [];
        this.waiting = [];
        this.ended = false;
        stream.on ('data', data => this.receive (data));
        stream.on ('close', () => this.finish ());
        stream.on ('end', () => this.finish ());
        stream.on ('error', () => this.finish ());
        this.receive (initial);
    }

    finish () {
        this.ended = true;
        this.waiting.splice (0).forEach (w => w (null));
    }

    receive (data) {
        this.buffer = Buffer.concat ([ this.buffer, data ]);
        for (;;) {
            if (this.buffer.length < 2) {
                return;
            }
            let length = this.buffer[1] & 0x7F;
            let header = 2;
            if (length === 126) {
                header = 4;
            } else if (length === 127) {
                header = 10;
            }
            if (this.buffer.length < header) {
                return;
            }
            if (header === 4) {
                length = this.buffer.readUInt16BE (2);
            } else if (header === 10) {
                length = Number (this.buffer.readBigUInt64BE (2));
            }
            if (this.buffer.length < header + length) {
                return;
            }
            const frame = {
                fin : (this.buffer[0] & 0x80) !== 0,
                op : this.buffer[0] & 0x0F,
                payload : this.buffer.subarray (header, header + length)
            };
            this.buffer = this.buffer.subarray (header + length);
            const waiter = this.waiting.shift ();
            if (waiter) {
                waiter (frame);
            } else {
                this.frames.push (frame);
            }
        }
    }

    /// Returns the next frame or null if the connection has closed.
    next_frame () {
        if (this.frames.length > 0) {
            return Promise.resolve (this.frames.shift ());
        }
        if (this.ended) {
            return Promise.resolve (null);
        }
        return with_timeout (new Promise (resolve => this.waiting.push (resolve)), 'WebSocket frame');
    }

    /// Returns the next complete message. Control frames are returned as they arrive.
    async next_message () {
        const first = await this.next_frame ();
        if (first === null) {
            return null;
        }
        const parts = [ first.payload ];
        for (let fin = first.fin; !fin;) {
            const frame = await this.next_frame ();
            assert.ok (frame !== null && frame.op === 0, 'expected a continuation frame');
            parts.push (frame.payload);
            fin = frame.fin;
        }
        return {op : first.op, payload : Buffer.concat (parts)};
    }

    /// Returns the next message that satisfies the predicate.
    async next_matching (predicate) {
        for (;;) {
            const m = await this.next_message ();
            assert.ok (m !== null, 'the connection closed unexpectedly');
            if (predicate (m)) {
                return m;
            }
        }
    }

    /// Waits for the server to close the connection and returns the status code that it gave.
    async close_code () {
        return (await this.next_matching (m => m.op === opcode.close)).payload.readUInt16BE (0);
    }

    send (op, payload, fin = true) {
        const data = Buffer.from (payload);
        let header;
        if (data.length < 126) {
            header = Buffer.from ([ 0, data.length ]);
        } else if (data.length < 65536) {
            header = Buffer.from ([ 0, 126, 0, 0 ]);
            header.writeUInt16BE (data.length, 2);
        } else {
            header = Buffer.alloc (10);
            header[1] = 127;
            header.writeBigUInt64BE (BigInt (data.length), 2);
        }
        header[0] = (fin ? 0x80 : 0) | op;
        header[1] |= 0x80;
        const mask = crypto.randomBytes (4);
        this.stream.write (Buffer.concat ([ header, mask, data.map ((b, i) => b ^ mask[i % 4]) ]));
    }
}

/// Opens a WebSocket over HTTP/1.1. Resolves to a ws_client or to the HTTP status code if the server
/// refused.
function ws_connect (server, url_path, headers = {}) {
    const module = server.ca ? https : http;
    return with_timeout (new Promise ((resolve, reject) => {
        const req = module.request ({
            host,
            port : server.port,
            ca : server.ca,
            path : url_path,
            agent : false,
            headers : {
                'Connection' : 'Upgrade',
                'Upgrade' : 'websocket',
                'Sec-WebSocket-Version' : '13',
                'Sec-WebSocket-Key' : ws_sample_key,
                ...headers
            }
        });
        req.on ('upgrade', (res, socket, head) => {
            assert.strictEqual (res.headers['sec-websocket-accept'], ws_sample_accept);
            resolve (new ws_client (socket, head));
        });
        req.on ('response', res => {
            res.resume ();
            resolve (res.statusCode);
        });
        req.on ('error', reject);
        req.end ();
    }), `WebSocket ${url_path}`);
}

/// Opens a WebSocket on an HTTP/2 stream (RFC 8441).
function ws_connect2 (session, url_path, headers = {}) {
    return with_timeout (new Promise ((resolve, reject) => {
        const stream = session.request ({
            ':method' : 'CONNECT',
            ':protocol' : 'websocket',
            ':path' : url_path,
            'sec-websocket-version' : '13',
            ...headers
        }, {endStream : false});
        stream.on ('response', h => {
            resolve (h[':status'] === 200 ? new ws_client (stream, Buffer.alloc (0)) : h[':status']);
        });
        stream.on ('error', reject);
        stream.on ('close', () => reject (new Error ('HTTP/2 stream closed')));
    }), `HTTP/2 WebSocket ${url_path}`);
}

function is_uptime (m) {
    return m.op === opcode.text && /^\{ "uptime": [0-9]+ \}$/.test (m.payload.toString ());
}

/// The WebSocket checks that don't depend on the HTTP version.
async function check_websocket (connect) {
    const ws = await connect ('/uptime');
    assert.ok (ws instanceof ws_client, `WebSocket refused: ${ws}`);

    // We should see consecutive messages from the uptime channel.
    const t1 = JSON.parse ((await ws.next_matching (is_uptime)).payload).uptime;
    const t2 = JSON.parse ((await ws.next_matching (is_uptime)).payload).uptime;
    assert.strictEqual (t2, t1 + 1);

    const echo = m => !is_uptime (m);
    ws.send (opcode.text, 'héllo');
    assert.deepStrictEqual (await ws.next_matching (echo),
                            {op : opcode.text, payload : Buffer.from ('héllo')});
    ws.send (opcode.text, '');
    assert.deepStrictEqual (await ws.next_matching (echo),
                            {op : opcode.text, payload : Buffer.alloc (0)});
    // The largest permitted message.
    const large = crypto.randomBytes (64 * 1024);
    ws.send (opcode.binary, large);
    assert.deepStrictEqual (await ws.next_matching (echo), {op : opcode.binary, payload : large});
    // A fragmented message.
    ws.send (opcode.text, 'one ', false);
    ws.send (0, 'two');
    assert.deepStrictEqual (await ws.next_matching (echo),
                            {op : opcode.text, payload : Buffer.from ('one two')});
    ws.send (opcode.ping, 'ping');
    assert.deepStrictEqual (await ws.next_matching (echo),
                            {op : opcode.pong, payload : Buffer.from ('ping')});
    // A normal close.
    ws.send (opcode.close, [ 1000 >> 8, 1000 & 0xFF ]);
    assert.strictEqual (await ws.close_code (), 1000);

    const too_large = await connect ('/uptime');
    too_large.send (opcode.binary, Buffer.alloc (64 * 1024 + 1));
    assert.strictEqual (await too_large.close_code (), 1009);

    const bad_utf8 = await connect ('/uptime');
    bad_utf8.send (opcode.text, [ 0xFF, 0xFF ]);
    assert.strictEqual (await bad_utf8.close_code (), 1007);
}

async function check_websocket_refusal (server) {
    const scheme = server.ca ? 'https' : 'http';
    assert.strictEqual (await ws_connect (server, '/missing'), 404);
    assert.strictEqual (await ws_connect (server, '/uptime', {Origin : 'https://example.com'}), 403);
    assert.strictEqual (await ws_connect (server, '/uptime', {Origin : 'null'}), 403);
    const ws =
        await ws_connect (server, '/uptime', {Origin : `${scheme}://${host}:${server.port}`});
    assert.ok (ws instanceof ws_client);
    ws.stream.destroy ();
}

// The tests
// ---------

/// Checks that apply to both plain-text and TLS servers.
async function check_server (server) {
    console.log ('  HTTP/1.1 content');
    const agent = new (server.ca ? https : http).Agent ({keepAlive : true, maxSockets : 1});
    await check_content (async (method, url_path) => {
        const response = await request (server, {method, path : url_path, agent});
        assert.strictEqual (response.version, '1.1');
        return response;
    });
    const post = await request (server, {method : 'POST', path : '/', agent, body : 'x'.repeat (10000)});
    assert.strictEqual (post.status, 405);
    assert.strictEqual ((await request (server, {path : '/', agent})).status, 200);
    agent.destroy ();

    console.log ('  WebSockets over HTTP/1.1');
    await check_websocket (url_path => ws_connect (server, url_path));
    await check_websocket_refusal (server);

    console.log ('  multiple WebSocket subscribers');
    const clients = await Promise.all ([ 1, 2, 3 ].map (() => ws_connect (server, '/uptime')));
    const seen = await Promise.all (clients.map (async c => {
        const result = [];
        while (result.length < 3) {
            result.push (JSON.parse ((await c.next_matching (is_uptime)).payload).uptime);
        }
        return result;
    }));
    seen.forEach (s => assert.deepStrictEqual (s, seen[0]));
    clients.forEach (c => c.stream.destroy ());

    console.log ('  a silent client does not delay others');
    const silent = net.connect (server.port, host);
    silent.on ('error', () => {});
    await new Promise (resolve => silent.on ('connect', resolve));
    const start = Date.now ();
    assert.strictEqual ((await request (server, {path : '/', agent : false})).status, 200);
    assert.ok (Date.now () - start < 1000);
    silent.destroy ();
}

async function check_http2 (server) {
    console.log ('  HTTP/2 content');
    const session = http2.connect (`https://${host}:${server.port}`, {ca : server.ca});
    session.on ('error', () => {});
    await with_timeout (new Promise (resolve => session.once ('remoteSettings', resolve)), 'HTTP/2');
    assert.strictEqual (session.alpnProtocol, 'h2');
    assert.strictEqual (session.remoteSettings.enableConnectProtocol, true);

    await check_content ((method, url_path) =>
                             request2 (session, {':method' : method, ':path' : url_path}));

    const many = await Promise.all (
        Array.from ({length : 50}, () => request2 (session, {':path' : '/javascript.js'})));
    many.forEach (r => {
        assert.strictEqual (r.status, 200);
        assert.strictEqual (r.body, many[0].body);
        assert.strictEqual (r.body.length, Number (r.headers['content-length']));
    });

    console.log ('  WebSockets over HTTP/2');
    await check_websocket (url_path => ws_connect2 (session, url_path));
    for (const [url_path, headers] of [[ '/missing', {} ],
                                       [ '/uptime', {origin : 'https://example.com'} ]]) {
        const result = await ws_connect2 (session, url_path, headers).catch (() => 'refused');
        assert.ok (!(result instanceof ws_client), `${url_path} should have been refused`);
    }
    // Refusing a WebSocket must not affect the session's other streams.
    assert.strictEqual ((await request2 (session, {':path' : '/'})).status, 200);
    session.destroy ();
}

function check_tls_version (server, version) {
    return with_timeout (new Promise (resolve => {
        const socket = tls.connect ({
            host,
            port : server.port,
            ca : server.ca,
            minVersion : version,
            maxVersion : version,
            ciphers : 'DEFAULT@SECLEVEL=0'
        }, () => {
            resolve (socket.getProtocol ());
            socket.destroy ();
        });
        socket.on ('error', () => resolve (null));
    }), version);
}

/// The server must exit promptly even though clients are connected.
async function check_shutdown (server) {
    console.log ('  shutdown');
    const ws = await ws_connect (server, '/uptime');
    const idle = net.connect (server.port, host);
    idle.on ('error', () => {});
    const start = Date.now ();
    server.child.kill ('SIGTERM');
    if (is_windows) {
        return; // There is no equivalent of SIGTERM: the process is simply terminated.
    }
    assert.strictEqual (await ws.close_code (), 1001);
    assert.deepStrictEqual (await with_timeout (server.exited, 'exit'), {code : 0, signal : null});
    assert.ok (Date.now () - start < 3000);
}

/// Creates a self-signed certificate. Returns null if the openssl tool isn't available.
function make_certificate (openssl, base) {
    if (!openssl) {
        return null;
    }
    const result = {cert : base + '.cert.pem', key : base + '.key.pem'};
    const {status} = child_process.spawnSync (openssl, [
        'req', '-x509', '-newkey', 'rsa:2048', '-nodes', '-days', '2', '-subj', '/CN=localhost',
        '-addext', 'subjectAltName=DNS:localhost,IP:127.0.0.1', '-keyout', result.key, '-out',
        result.cert
    ], {stdio : 'ignore'});
    return status === 0 ? result : null;
}

async function main (binaries, temporary, openssl) {
    const exe = path.join (binaries, 'pstore-httpd' + (is_windows ? '.exe' : ''));
    const servers = [];
    try {
        console.log ('plain-text');
        const plain = await start_server (exe, []);
        servers.push (plain);
        await check_server (plain);
        await check_shutdown (plain);

        console.log ('TLS');
        const certificate = make_certificate (openssl, temporary);
        if (certificate === null) {
            assert.ok (!process.env.CI, 'openssl is required to test TLS in a CI build');
            console.log ('  SKIPPED: could not run openssl to create a certificate');
            return;
        }
        const secure = await start_server (
            exe, [ '--tls-cert', certificate.cert, '--tls-key', certificate.key ]);
        secure.ca = fs.readFileSync (certificate.cert);
        fs.unlinkSync (certificate.key);
        servers.push (secure);
        await check_server (secure);
        await check_http2 (secure);
        console.log ('  TLS versions');
        assert.strictEqual (await check_tls_version (secure, 'TLSv1.3'), 'TLSv1.3');
        const tls12 = await check_tls_version (secure, 'TLSv1.2');
        if (is_windows) {
            // With SChannel, libwebsockets offers TLS 1.2 only on versions of Windows that lack the
            // SCH_CREDENTIALS API. Elsewhere, it supports nothing but TLS 1.3.
            console.log (`    TLS 1.2: ${tls12 === null ? 'refused' : 'accepted'}`);
        } else {
            assert.strictEqual (tls12, 'TLSv1.2');
        }
        assert.strictEqual (await check_tls_version (secure, 'TLSv1.1'), null);
        await check_shutdown (secure);
    } finally {
        servers.forEach (s => s.child.kill ('SIGKILL'));
    }
}

main (process.argv[2], process.argv[3], process.argv[4]).then (() => {
    console.log ('PASSED');
    process.exit (0);
}, error => {
    console.error (error);
    process.exit (1);
});
