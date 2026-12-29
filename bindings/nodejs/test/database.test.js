import assert from 'node:assert/strict'
import { execFileSync } from 'node:child_process'
import { existsSync, mkdtempSync, rmSync, writeFileSync } from 'node:fs'
import { tmpdir } from 'node:os'
import { join } from 'node:path'
import { after, before, beforeEach, describe, it } from 'node:test'
import { fileURLToPath } from 'node:url'
import { Worker } from 'node:worker_threads'

import { Database } from '../lib/database.js'

// The bindings are read-only so a copy of the pstore-write tool is used to create the
// stores for these tests. Set PSTORE_WRITE to use a specific executable.
function findPstoreWrite () {
  const exe = process.platform === 'win32' ? 'pstore-js-write.exe' : 'pstore-js-write'
  const candidates = [
    process.env.PSTORE_WRITE,
    ...['', 'Release/', 'Debug/'].map(dir =>
      fileURLToPath(new URL(`../build/bin/${dir}${exe}`, import.meta.url)))
  ]
  const path = candidates.find(c => c && existsSync(c))
  assert.ok(path, 'pstore-js-write was not found: use "npm test" to build it')
  return path
}

describe('Database', () => {
  let dir
  let path
  let db

  function add (key, value) {
    execFileSync(findPstoreWrite(), [`--add=${key},${value}`, path])
  }

  before(() => {
    dir = mkdtempSync(join(tmpdir(), 'pstore-js-'))
    path = join(dir, 'test.db')
    add('key1', 'value1') // revision 1
    add('key2', 'value2') // revision 2
  })
  after(() => {
    db = undefined
    // On Windows, a file can't be deleted until its database is garbage collected.
    try {
      rmSync(dir, { recursive: true, force: true })
    } catch (e) {
      if (process.platform !== 'win32') throw e
    }
  })
  beforeEach(() => {
    db = new Database(path)
  })

  // Returns the contents of the write index as an object.
  function contents (index) {
    return Object.fromEntries([...index].map(([key, extent]) => [key, db.get(extent).toString()]))
  }

  describe('constructor', () => {
    it('throws if the file does not exist', () => {
      assert.throws(() => new Database(join(dir, 'missing.db')), Error)
    })
    it('throws if the file is not a pstore', () => {
      const bad = join(dir, 'bad.db')
      writeFileSync(bad, 'x'.repeat(4096))
      assert.throws(() => new Database(bad), Error)
    })
    it('requires a string', () => {
      assert.throws(() => new Database(), TypeError)
      assert.throws(() => new Database(1), TypeError)
    })
  })

  it('describes the store', () => {
    assert.match(db.id(), /^[0-9a-f]{8}(-[0-9a-f]{4}){3}-[0-9a-f]{12}$/i)
    assert.ok(db.path().endsWith('test.db'))
    assert.ok(db.size() > 0)
    assert.equal(db.revision(), 2)
  })

  describe('index', () => {
    it('iterates over the keys and values', () => {
      const index = db.index('write')
      assert.equal(index.size(), 2)
      assert.deepEqual(contents(index), { key1: 'value1', key2: 'value2' })
      // Each use of the index starts from the beginning.
      assert.equal([...index].length, 2)
    })
    it('follows the iterator protocol', () => {
      const it = db.index('write')[Symbol.iterator]()
      assert.equal(it.next().done, false)
      assert.equal(it.next().done, false)
      assert.deepEqual(it.next(), { done: true, value: undefined })
      assert.deepEqual(it.next(), { done: true, value: undefined })
    })
    it('may be missing', () => {
      db.sync(0)
      assert.equal(db.index('write', false), null)
      const index = db.index('write', true)
      assert.equal(index.size(), 0)
      assert.deepEqual([...index], [])
    })
    it('checks its arguments', () => {
      assert.throws(() => db.index(), TypeError)
      assert.throws(() => db.index('unknown'), TypeError)
      assert.throws(() => db.index('write', 1), TypeError)
    })
    it('cannot be constructed directly', () => {
      const index = db.index('write')
      const iterator = index[Symbol.iterator]()
      assert.throws(() => new index.constructor(), TypeError)
      assert.throws(() => new iterator.constructor(), TypeError)
    })
    it('is a snapshot which is unaffected by sync()', () => {
      const index = db.index('write')
      db.sync(0)
      assert.equal(db.index('write').size(), 0)
      assert.deepEqual(contents(index), { key1: 'value1', key2: 'value2' })
    })
  })

  describe('sync', () => {
    it('moves between revisions', () => {
      assert.equal(db.sync(1), 1)
      assert.equal(db.revision(), 1)
      assert.deepEqual(contents(db.index('write')), { key1: 'value1' })
      assert.equal(db.sync(Database.head_revision), 2)
      assert.deepEqual(contents(db.index('write')), { key1: 'value1', key2: 'value2' })
    })
    it('rejects bad revisions', () => {
      assert.throws(() => db.sync(3), Error)
      assert.throws(() => db.sync(-2), RangeError)
      assert.throws(() => db.sync(0xffffffff), RangeError)
      assert.throws(() => db.sync(1.5), TypeError)
      assert.throws(() => db.sync(NaN), TypeError)
      assert.throws(() => db.sync('1'), TypeError)
      assert.throws(() => db.sync(), TypeError)
    })
  })

  describe('get', () => {
    it('accepts an address and size', () => {
      const [, { addr, size }] = [...db.index('write')].find(([key]) => key === 'key1')
      assert.equal(db.get(addr, size).toString(), 'value1')
      assert.equal(db.get(addr, 0).length, 0)
    })
    it('returns a copy of the data', () => {
      const [, extent] = [...db.index('write')].find(([key]) => key === 'key1')
      db.get(extent).fill(0)
      assert.equal(db.get(extent).toString(), 'value1')
    })
    it('rejects bad extents', () => {
      assert.throws(() => db.get(-1, 1), RangeError)
      assert.throws(() => db.get(0, -1), RangeError)
      assert.throws(() => db.get(db.size(), 1), Error)
      assert.throws(() => db.get(0, Number.MAX_SAFE_INTEGER), Error)
      assert.throws(() => db.get({}), TypeError)
      assert.throws(() => db.get(0), TypeError)
      assert.throws(() => db.get(), TypeError)
    })
  })

  it('may be used from a worker thread', async () => {
    db.index('write')
    const worker = new Worker(`
      const { parentPort, workerData } = require('node:worker_threads')
      import(workerData.module).then(({ Database }) => {
        const db = new Database(workerData.path)
        parentPort.postMessage([...db.index('write')].length)
      })`, {
      eval: true,
      workerData: { path, module: new URL('../lib/database.js', import.meta.url).href }
    })
    const [count] = await new Promise((resolve, reject) => {
      worker.once('message', message => resolve([message]))
      worker.once('error', reject)
      worker.once('exit', code => reject(new Error(`worker exited with code ${code}`)))
    })
    await worker.terminate()
    assert.equal(count, 2)
    // The main thread's instance is unaffected.
    assert.equal([...db.index('write')].length, 2)
  })
})
