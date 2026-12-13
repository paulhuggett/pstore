//===- tools/httpd/html/javascript.js -------------------------------------===//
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

    // Use wss: if the page was served over https: and ws: otherwise. Only the page's
    // scheme and host are used: never its path, query or fragment.
    const ws_scheme = window.location.protocol === 'https:' ? 'wss:' : 'ws:';
    const uptime = new WebSocket (ws_scheme + '//' + window.location.host + '/uptime');
    uptime.onerror = function (error) {
        console.error(error);
    };
    uptime.onclose = function () {
        console.log("uptime websocket closed.");
    };
    uptime.onopen = function () {
        console.log("uptime websocket open.");
    };
    uptime.onmessage = function (msg) {
        var obj = JSON.parse(msg.data);
        var el = document.getElementById("message");
        if (el !== null) {
            el.textContent = obj.uptime !== undefined ? obj.uptime : 'Unknown';
        }
    };

    window.onload = () => {
        var request = new XMLHttpRequest ();
        request.open('GET', '/cmd/version');
        request.responseType = 'json';
        request.onload = () => {
            var el = document.getElementById('version');
            if (el !== null) {
                el.textContent = request.response.version;
            }
        };
        request.send();
    };

} ());
