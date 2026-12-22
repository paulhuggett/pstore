# Node.js bindings

Prototype [Node.js](https://nodejs.org) bindings for pstore, written using [Node-API](https://nodejs.org/api/n-api.html). They provide read-only access to a store and to its “write” index: the index used by the [pstore-write](../../tools/write/) and [pstore-read](../../tools/read/) tools.

## Building

You’ll need Node.js 22.22.2, 24.15, 26, or a later release of one of those versions, in addition to CMake and a C++20 compiler. [cmake-js](https://github.com/cmake-js/cmake-js) builds the native code and the pstore libraries that it uses directly from this source tree, so there’s no need to build or install pstore first.

~~~bash
npm install
npm test
~~~

| Command | Purpose |
| --- | --- |
| `npm install` | Installs the dependencies and makes a release build |
| `npm run build` | Rebuilds after a change to the C++ code |
| `npm run build:debug` | Discards the existing build and makes a debug build |
| `npm run clean` | Removes the build directory |
| `npm test` | Runs the tests |

## Using the bindings

~~~javascript
import { Database } from './lib/database.js'

const db = new Database('./pstore.db')
for (const [key, extent] of db.index('write')) {
  console.log(key, db.get(extent).toString('utf8'))
}
~~~

| Method | Description |
| --- | --- |
| `new Database(path)` | Opens an existing store for reading |
| `get(extent)`, `get(addr, size)` | Returns a `Buffer` containing a copy of the data at an address |
| `id()` | The store’s UUID |
| `index(name[, create])` | Returns an iterable of `[key, extent]` pairs with a `size()` method. The only name supported is `'write'`. If the store has no such index, returns an empty index or, if `create` is false, `null`. |
| `path()` | The path of the store’s file |
| `revision()` | The current revision number |
| `size()` | The logical size of the store in bytes |
| `sync(revision)` | Moves to a specific revision or, given `Database.head_revision`, to the newest |

An index is a snapshot: call `index()` again after `sync()` to see the contents of the new revision.

[lib/show.js](lib/show.js) is a small example which shows the write index of a store at its newest and oldest revisions:

~~~bash
npm start -- pstore.db
~~~
