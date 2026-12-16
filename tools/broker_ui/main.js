//===- tools/broker_ui/main.js --------------------------------------------===//
//*                  _        *
//*  _ __ ___   __ _(_)_ __   *
//* | '_ ` _ \ / _` | | '_ \  *
//* | | | | | | (_| | | | | | *
//* |_| |_| |_|\__,_|_|_| |_| *
//*                           *
//===----------------------------------------------------------------------===//
//
// Part of the pstore project, under the Apache License v2.0 with LLVM Exceptions.
// See https://github.com/paulhuggett/pstore/blob/master/LICENSE.txt for license
// information.
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
//
//===----------------------------------------------------------------------===//
const { app, BrowserWindow, dialog, ipcMain, nativeTheme, session } = require('electron')
const { X509Certificate } = require('crypto')
const fs = require('fs')
const os = require('os')
const path = require('path')

// The broker's address. Set PSTORE_BROKER_URL to ws://localhost:8080 if the broker was started with
// --disable-tls.
const brokerURL = new URL(process.env.PSTORE_BROKER_URL || 'wss://localhost:8080')

// Keep a global reference of the window object, if you don't, the window will
// be closed automatically when the JavaScript object is garbage collected.
let mainWindow

function darkSide () {
  mainWindow.webContents.send('dark-mode', nativeTheme.shouldUseDarkColors)
}

function createWindow () {
  // Create the browser window.
  mainWindow = new BrowserWindow({
    width: 800,
    height: 600,
    show: false,
    webPreferences: {
      preload: path.join(__dirname, 'preload.js'),
      // Tells preload.js the broker's address.
      additionalArguments: [`--pstore-broker=${brokerURL.origin}`]
    }
  })
  mainWindow.once('ready-to-show', () => {
    darkSide()
    mainWindow.show()
  })

  // and load the index.html of the app.
  mainWindow.loadFile('index.html')

  // Open the DevTools.
  mainWindow.webContents.openDevTools()

  // Emitted when the window is closed.
  mainWindow.on('closed', function () {
    // Dereference the window object, usually you would store windows
    // in an array if your app supports multi windows, this is the time
    // when you should delete the corresponding element.
    mainWindow = null
  })

  // ipcMain.handle('dark-mode:system', () => {nativeTheme.themeSource = 'system'})
  return mainWindow
}

// Tells the user that the broker can't be reached. Resolves to true if they want to try again; quits
// the application if they don't.
async function askToRetry (window) {
  const { response } = await dialog.showMessageBox(window, {
    type: 'error',
    buttons: ['Quit', 'Retry'],
    message: 'Connection to socket failed',
    detail: `Unable to contact the pstore-brokerd process at ${brokerURL.origin}. Is it running?`,
    cancelId: 0,
    defaultId: 1
  })
  const retry = response === 1
  if (!retry) {
    app.quit()
  }
  return retry
}

// The page has several connections to the broker and they usually fail together. All of the failures
// that arrive while the user is being asked share a single prompt and its answer.
let retryPrompt = null
ipcMain.handle('connection-failed', event => {
  retryPrompt ??= askToRetry(BrowserWindow.fromWebContents(event.sender))
    .finally(() => { retryPrompt = null })
  return retryPrompt
})

// The broker refuses WebSocket connections from web pages that it didn't serve. We're an application
// rather than a web page, so don't send the "Origin" header which describes our page's file.
function omitOrigin () {
  const filter = { urls: [`${brokerURL.protocol}//${brokerURL.hostname}:*/*`] }
  session.defaultSession.webRequest.onBeforeSendHeaders(filter, (details, callback) => {
    const requestHeaders = { ...details.requestHeaders }
    delete requestHeaders.Origin
    callback({ requestHeaders })
  })
}

// Returns the path of the certificate that the broker creates for itself.
// Note that this must match identity_directory() in tools/brokerd/http_server.cpp.
function brokerCertificatePath () {
  if (process.env.PSTORE_BROKER_CERT) {
    return process.env.PSTORE_BROKER_CERT
  }
  const directory = process.platform === 'win32'
    ? path.join(process.env.LOCALAPPDATA, 'pstore')
    : path.join(os.homedir(), '.pstore')
  return path.join(directory, 'broker', 'cert.pem')
}

// Returns true if the PEM certificate is the one that belongs to the broker.
function isBrokerCertificate (pem) {
  try {
    // Read the file every time: the broker may have replaced its certificate.
    const expected = new X509Certificate(fs.readFileSync(brokerCertificatePath()))
    return new X509Certificate(pem).raw.equals(expected.raw)
  } catch (error) {
    console.error('Unable to check the broker\'s certificate:', error.message)
    return false
  }
}

// The broker's certificate is self-signed so it isn't trusted by default. Trust that exact
// certificate, but only for the broker's own address. Everything else gets the usual checks.
function trustBrokerCertificate () {
  const useDefaultChecks = -3
  session.defaultSession.setCertificateVerifyProc((request, callback) => {
    const trusted = request.hostname === brokerURL.hostname &&
                    isBrokerCertificate(request.certificate.data)
    callback(trusted ? 0 : useDefaultChecks)
  })
}

// This method will be called when Electron has finished
// initialization and is ready to create browser windows.
// Some APIs can only be used after this event occurs.
app.on('ready', () => {
  omitOrigin()
  trustBrokerCertificate()
  createWindow()
})

// Quit when all windows are closed.
app.on('window-all-closed', function () {
  // On macOS it is common for applications and their menu bar
  // to stay active until the user quits explicitly with Cmd + Q
  if (process.platform !== 'darwin') {
    app.quit()
  }
})

app.on('activate', function () {
  // On macOS it's common to re-create a window in the app when the
  // dock icon is clicked and there are no other windows open.
  if (BrowserWindow.getAllWindows().length === 0) {
    createWindow()
  }
})
