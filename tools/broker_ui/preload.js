//===- tools/broker_ui/preload.js -----------------------------------------===//
//*                 _                 _  *
//*  _ __  _ __ ___| | ___   __ _  __| | *
//* | '_ \| '__/ _ \ |/ _ \ / _` |/ _` | *
//* | |_) | | |  __/ | (_) | (_| | (_| | *
//* | .__/|_|  \___|_|\___/ \__,_|\__,_| *
//* |_|                                  *
//===----------------------------------------------------------------------===//
//
// Part of the pstore project, under the Apache License v2.0 with LLVM Exceptions.
// See https://github.com/paulhuggett/pstore/blob/master/LICENSE.txt for license
// information.
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
//
//===----------------------------------------------------------------------===//
const {contextBridge, ipcRenderer} = require ('electron')

// The broker's address is supplied by main.js.
const brokerSwitch = '--pstore-broker='
const broker = process.argv.find(arg => arg.startsWith(brokerSwitch)).slice(brokerSwitch.length)

contextBridge.exposeInMainWorld('bridgeAPI', {
    broker,
    ipcRenderer : () => {
        ipcRenderer.on('dark-mode', (event, message) => {
            console.log('dark-mode message received')
            document.documentElement.setAttribute('data-theme', message ? 'dark' : 'light');
        })
    },
    // Asks the user what to do about a failed connection. Resolves to true if it should be retried.
    connectionFailed : () => ipcRenderer.invoke('connection-failed')
})
