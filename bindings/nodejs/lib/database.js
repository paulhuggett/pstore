import { existsSync } from 'node:fs'
import { createRequire } from 'node:module'
import { fileURLToPath } from 'node:url'

// Load the native code. It is found in a directory named after the build
// configuration ("npm run build" or "npm run build:debug").
function loadNative () {
  const candidates = ['Release', 'Debug'].map(config =>
    fileURLToPath(new URL(`../build/${config}/pstore-native.node`, import.meta.url)))
  const path = candidates.find(existsSync)
  if (path === undefined) {
    throw new Error('The pstore native module was not found. Use "npm run build" to build it.')
  }
  return createRequire(import.meta.url)(path)
}

const native = loadNative()

// A wrapper for the pstore database interface.
export class Database {
  // Pass to sync() to move to the most recent revision.
  static head_revision = -1

  #db

  // Opens the existing database file at 'path' for reading.
  constructor (path) {
    this.#db = new native.Database(path)
  }

  // get(addr,size)/get(extent)
  // Returns a buffer containing the data at the extent given by addr,size.
  get (...args) {
    return this.#db.get(...args)
  }

  // id()
  // Returns the database UUID.
  id () {
    return this.#db.id()
  }

  // index(name[,create])
  // Returns the named index. If the index does not yet exist and 'create' is
  // true or missing then an empty index is returned; if 'create' is false, null
  // is returned. The only index currently supported is 'write'.
  //
  // An index is a snapshot of the revision that was current when it was obtained.
  // Call index() again after using sync() to see the contents of the new revision.
  index (...args) {
    return this.#db.index(...args)
  }

  // path()
  // Returns the path of the database store file.
  path () {
    return this.#db.path()
  }

  // revision()
  // Returns the revision to which the database is currently synced.
  revision () {
    return this.#db.revision()
  }

  // size()
  // Returns the logical size in bytes of the database store file. Note that,
  // on some platforms, this may be less than the physical size of the file.
  size () {
    return this.#db.size()
  }

  // sync(rev)
  // Switches to the revision number 'rev' and returns the resulting revision. The
  // special constant head_revision can be used to move to the most recent
  // revision.
  sync (rev) {
    return this.#db.sync(rev)
  }
}
