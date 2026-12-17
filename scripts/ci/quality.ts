import assert from 'node:assert/strict'
import { execFileSync } from 'node:child_process'
import { readFileSync } from 'node:fs'
import { dirname, join } from 'node:path'
import { plan, verify } from './plan.ts'

const all = ['quality', 'rust', 'native', 'abi']
assert.deepEqual(plan('quick', ['README.md']), ['quality'])
assert.deepEqual(plan('quick', ['packages/engine/src/lib.rs']), ['quality', 'rust', 'abi'])
assert.deepEqual(plan('quick', ['packages/uvc-core/src/frame_assembler.cpp']), ['quality', 'native'])
assert.deepEqual(plan('quick', ['packages/uvc-core/rust/lib.rs', 'apps/uvc-probe-cli/src/main.cpp']), all)
assert.deepEqual(plan('quick', ['.github/workflows/ci.yml']), all)
assert.deepEqual(plan('quick', []), all)
assert.deepEqual(plan('full', ['README.md']), all)
const success = {result:'success'}
const skipped = {result:'skipped'}
const results = {plan:success, quality:success, rust:skipped, native:skipped, abi:skipped}
verify(['quality'], results)
assert.throws(() => verify(all, results))
assert.throws(() => verify(['quality'], {...results, abi:success}))
assert.throws(() => verify(['quality'], {...results, quality:{result:'failure'}}))

const files = new Set(execFileSync('git', ['ls-files', '-z'], {encoding:'utf8'}).split('\0').filter(Boolean))
for (const file of files) {
  if (!file.endsWith('.md')) continue
  const text = readFileSync(file, 'utf8')
  const skill = file.match(/^agentskills\/([^/]+)\/SKILL\.md$/)
  if (skill) {
    const meta = text.match(/^---\nname: (\S+)\ndescription: (.+)\n---\n/)
    assert.equal(meta?.[1], skill[1], file)
    assert(readFileSync('AGENTS.md', 'utf8').includes('('+file+')'), file)
  } else if (file !== 'AGENTS.md') {
    const other = file.endsWith('.en.md') ? file.replace(/\.en\.md$/, '.md') : file.replace(/\.md$/, '.en.md')
    assert(files.has(other), 'Missing translation for '+file)
    assert(text.includes('('+other.split('/').pop()+')'), 'Missing language link in '+file)
  }
  const prose = text.replace(/^```[^\n]*\n[\s\S]*?^```/gm, '')
  for (const [,link] of prose.matchAll(/\]\(([^)]+)\)/g)) {
    if (/^(?:[a-z]+:|#)/i.test(link)) continue
    const target = join(dirname(file), decodeURIComponent(link.split('#')[0]))
    assert(files.has(target) || [...files].some(f => f.startsWith(target+'/')), file+' → '+target)
  }
}
