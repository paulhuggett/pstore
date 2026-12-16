//===- system_tests/httpd/http_client.js ----------------------------------===//
//===----------------------------------------------------------------------===//
//
// Part of the pstore project, under the Apache License v2.0 with LLVM Exceptions.
// See https://github.com/paulhuggett/pstore/blob/master/LICENSE.txt for license
// information.
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
//
//===----------------------------------------------------------------------===//
// HTTP and WebSocket clients for use by the tests. Uses only Node.js's built-in modules.
'use strict';

const assert = require ('assert');
const child_process = require ('child_process');
const crypto = require ('crypto');
const http = require ('http');
const https = require ('https');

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

/// Starts a server and waits for it to be ready. The first capture of \p listening, which is matched
/// against the server's output, must be its port number. \p env adds to the environment variables.
async function start_server (exe, args, listening, env = {}) {
    const child = child_process.spawn (
        exe, args, {stdio : [ 'ignore', 'pipe', 'inherit' ], env : {...process.env, ...env}});
    const exited = new Promise (resolve => child.on ('exit', (code, signal) => resolve ({code, signal})));
    const port = await with_timeout (new Promise ((resolve, reject) => {
        let output = '';
        child.stdout.on ('data', data => {
            output += data;
            const match = listening.exec (output);
            if (match) {
                resolve (Number (match[1]));
            }
        });
        exited.then (status => reject (new Error (`server exited: ${JSON.stringify (status)}`)))
            .catch (reject);
    }), 'server start').catch (error => {
        child.kill ('SIGKILL'); // Don't leave the process running if the test fails.
        throw error;
    });
    return {child, exited, port};
}

// HTTP
// ----

/// Returns the request options which describe a server. If it has a "ca" member, the server uses TLS
/// and must have a certificate for "servername" (by default, the host's address).
function address (server) {
    const result = {host, port : server.port};
    if (server.ca) {
        result.ca = server.ca;
        result.servername = server.servername || '';
    }
    return result;
}

/// Sends an HTTP/1.1 request.
function request (server, options) {
    const module = server.ca ? https : http;
    return with_timeout (new Promise ((resolve, reject) => {
        const req = module.request ({...address (server), ...options}, res => {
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
            ...address (server),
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

function is_uptime (m) {
    return m.op === opcode.text && /^\{ "uptime": [0-9]+ \}$/.test (m.payload.toString ());
}

module.exports = {
    host,
    is_windows,
    opcode,
    is_uptime,
    request,
    start_server,
    with_timeout,
    ws_client,
    ws_connect
};
