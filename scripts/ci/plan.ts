import { execFileSync } from 'node:child_process'
import { appendFileSync } from 'node:fs'
import { pathToFileURL } from 'node:url'

const jobs = ['quality', 'rust', 'native', 'abi']

export function plan(mode: string, paths: string[]) {
  if (mode !== 'quick' || !paths.length) return jobs
  const selected = new Set(['quality'])
  for (const file of paths) {
    if (file.endsWith('.md') || file.startsWith('docs/')) continue
    if (/^(Cargo\.(lock|toml)$|packages\/(engine|harmony-ffi)\/|packages\/uvc-core\/(rust\/|Cargo.toml$))/.test(file)) {
      selected.add('rust')
      selected.add('abi')
    } else if (/^(apps\/uvc-probe-cli|packages\/(uvc-core|gl-shaders))\//.test(file)) {
      selected.add('native')
    } else return jobs
  }
  return jobs.filter(job => selected.has(job))
}

function changed(base: string) {
  const git = (...args: string[]) => execFileSync('git', args, { encoding: 'utf8' })
  try {
    const ancestor = git('merge-base', '--', base, 'HEAD').trim()
    return git('diff', '--no-renames', '--name-only', '-z', ancestor, 'HEAD', '--').split('\0').filter(Boolean)
  } catch {
    console.warn('Cannot compare revisions. Running all checks.')
    return []
  }
}

export function verify(selected: string[], results: Record<string, {result: string}>) {
  if (results.plan?.result !== 'success' || !selected.includes('quality') ||
      selected.some(name => !jobs.includes(name))) throw Error('Invalid CI plan')
  for (const name of jobs) {
    const expected = selected.includes(name) ? 'success' : 'skipped'
    const actual = results[name]?.result
    if (expected !== actual) throw Error(name + ' expected ' + expected)
  }
}

if (process.argv[1] && import.meta.url === pathToFileURL(process.argv[1]).href) {
  const env = process.env
  if (process.argv[2] === 'verify') {
    const results = JSON.parse(env.RESULTS!)
    for (const job of jobs) console.log('-', job, results[job]?.result)
    verify(JSON.parse(env.JOBS!), results)
  } else {
    const selected = plan(env.MODE!, env.MODE === 'quick' ? changed(env.BASE || 'origin/main') : [])
    console.log(selected)
    appendFileSync(env.GITHUB_OUTPUT!, 'jobs=' + JSON.stringify(selected) + '\n')
  }
}
