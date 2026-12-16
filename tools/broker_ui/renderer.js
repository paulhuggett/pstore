//===- tools/broker_ui/renderer.js ----------------------------------------===//
//*                     _                     *
//*  _ __ ___ _ __   __| | ___ _ __ ___ _ __  *
//* | '__/ _ \ '_ \ / _` |/ _ \ '__/ _ \ '__| *
//* | | |  __/ | | | (_| |  __/ | |  __/ |    *
//* |_|  \___|_| |_|\__,_|\___|_|  \___|_|    *
//*                                           *
//===----------------------------------------------------------------------===//
//
// Part of the pstore project, under the Apache License v2.0 with LLVM Exceptions.
// See https://github.com/paulhuggett/pstore/blob/master/LICENSE.txt for license
// information.
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
//
//===----------------------------------------------------------------------===//
import { series } from './series.js'

const bridgeAPI = window.bridgeAPI;

function newWS (broker, channel, onMessage) {
  const socket = new WebSocket(broker + '/' + channel)
  socket.onerror = event => {
    // Only the main process can show a dialog.
    bridgeAPI.connectionFailed().then(retry => {
      if (retry) {
        return newWS(broker, channel, onMessage)
      }
    }).catch(error => {
      console.error(error)
    })
  }
  socket.onopen = () => { console.log('connection open (' + channel + ')') }
  socket.onclose = () => { console.log('connection closed (' + channel + ')') }
  socket.onmessage = onMessage
  return socket
}

let prevCommits = 0
let commits = 0

series(time => {
  const arrived = commits - prevCommits
  d3.select('#tps').text(arrived)
  prevCommits = commits
  return arrived
})

// There is a single for processing channel messages because I want to move to a model where there is a single
// WebSocket for all the channels. A JSON object is sent requesting subscription and unsubscription and each
// channel gets a member of the received message object.
function messageReceived (msg) {
  const obj = JSON.parse(msg.data)
  if (obj.hasOwnProperty('uptime')) {
    d3.select('#uptime').text(humanizeDuration(obj.uptime * 1000))
  }
  if (obj.hasOwnProperty('commits')) {
    commits = obj.commits
    d3.select('#commits').text(commits)
  }
}

newWS(bridgeAPI.broker, 'uptime', messageReceived)
newWS(bridgeAPI.broker, 'commits', messageReceived)

bridgeAPI.ipcRenderer()
