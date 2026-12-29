#!/usr/bin/env node
// Shows the contents of the write index at the first and last revisions.
// Usage: show.js [path]
import { Database } from './database.js'

function show (d) {
  const index = d.index('write')
  console.log(`revision=${d.revision()}, index size=${index.size()}`)
  for (const [key, extent] of index) {
    console.log(key, extent)
    console.log('---\n' + d.get(extent).toString('utf8'))
  }
}

const d = new Database(process.argv[2] ?? './db.db')
console.log(`size=${d.size()}, id=${d.id()}, path=${d.path()}`)
show(d)

d.sync(0)
show(d)
