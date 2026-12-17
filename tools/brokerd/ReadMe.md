# The pstore broker

`pstore-brokerd` is a service which manages pstore’s garbage collection processes. It also has an HTTP server which provides a [status page](https://localhost:8080/index2.html) and the WebSocket channels used by the [broker dashboard](../broker_ui).

## HTTPS

The HTTP server accepts only connections from the local machine. By default, it uses TLS: its addresses begin with `https://localhost:8080` and `wss://localhost:8080`.

The first time that it’s needed, the broker creates a self-signed certificate for `localhost`. It’s valid for a year, and is replaced if it has less than 30 days remaining when the broker starts. The files are in a directory that belongs to the user running the broker:

| Platform | Directory |
| --- | --- |
| Windows | `%LOCALAPPDATA%\pstore\broker` |
| Linux, macOS, etc. | `~/.pstore/broker` |

`cert.pem` is the certificate; `key.pem` is the private key, which must be kept secret. A web browser will warn that the certificate isn’t trusted because it isn’t signed by a certificate authority. Other tools can be told to trust it. For example:

~~~bash
$ curl --cacert ~/.pstore/broker/cert.pem https://localhost:8080/
~~~

If the certificate can’t be created or read, the broker logs an error and continues without its HTTP server: it never falls back to plain-text.

| Switch | Purpose |
| --- | --- |
| `--tls-cert`, `--tls-key` | The paths of a PEM certificate and private key to be used instead of the broker’s own. |
| `--disable-tls` | Serve plain-text HTTP. |
| `--disable-http` | Don’t start the HTTP server. |
| `--http-port` | The port on which to listen. |
