//===- tools/brokerd/html/javascript.js -----------------------------------===//
//*    _                                _       _    *
//*   (_) __ ___   ____ _ ___  ___ _ __(_)_ __ | |_  *
//*   | |/ _` \ \ / / _` / __|/ __| '__| | '_ \| __| *
//*   | | (_| |\ V / (_| \__ \ (__| |  | | |_) | |_  *
//*  _/ |\__,_| \_/ \__,_|___/\___|_|  |_| .__/ \__| *
//* |__/                                 |_|         *
//===----------------------------------------------------------------------===//
//
// Part of the pstore project, under the Apache License v2.0 with LLVM Exceptions.
// See https://github.com/paulhuggett/pstore/blob/master/LICENSE.txt for license
// information.
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
//
//===----------------------------------------------------------------------===//
(function () {
    'use strict';

    // Builds a WebSocket URL for the given channel on the same host as the page,
    // using wss: if the page was served over https: and ws: otherwise. Only the
    // page's scheme and host are used: never its path, query or fragment.
    function ws_url (channel) {
        const scheme = window.location.protocol === 'https:' ? 'wss:' : 'ws:';
        return scheme + '//' + window.location.host + '/' + channel;
    }
    function new_ws (channel, on_message) {
        const socket = new WebSocket (ws_url (channel));
        socket.onerror = (error) => { console.error (error); };
        socket.onopen = () => { console.log ('connection open'); };
        socket.onclose = () => { console.log ('connection closed') };
        socket.onmessage = on_message;
        return socket;
    }

    window.onload = () => {
        const el = document.getElementById ('message');
        if (el !== null) {
            new_ws ('uptime', (msg) => {
                try {
                    const obj = JSON.parse (msg.data);
                    if (obj.hasOwnProperty ('uptime')) {
                        el.textContent = obj.uptime;
                    } else {
                        el.textContent = 'Unknown';
                    }
                } catch (e) {
                    if (e instanceof SyntaxError) {
                        el.textContent = 'Bad JSON';
                    } else {
                        throw e;
                    }
                }
            });
        }
    };
} ());
