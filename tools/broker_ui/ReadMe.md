# Broker UI

This is an application built with [ElectronJS](http://electron.js.com). It provides a simple dashboard for the [pstore broker deamon](../brokerd).

To get started:

~~~bash
$ npm install
$ npm start
~~~

The application connects to `wss://localhost:8080`. The broker creates its own certificate (see [pstore-brokerd](../brokerd/ReadMe.md)) and this is the only self-signed certificate that the application will accept: it must be run by the same user as the broker so that it can find it.

Two environment variables change where the application looks:

| Variable | Purpose |
| --- | --- |
| `PSTORE_BROKER_URL` | The broker’s address. Use `ws://localhost:8080` if the broker was started with `--disable-tls`. |
| `PSTORE_BROKER_CERT` | The path of the broker’s PEM certificate. Needed if the broker is run by a different user or was given a self-signed certificate with `--tls-cert`. |

Note that `pstore-brokerd` must be running for this tool to work. If the application can’t connect when it starts, you’ll be asked whether to retry the connection or to quit.
