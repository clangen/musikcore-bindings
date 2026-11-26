/* build and stage the sibling musikcube SDK, then build the Rust frontend. */
const { spawnSync } = require('node:child_process');
const { join, resolve } = require('node:path');

const workspace = resolve(__dirname, '..');
const source = resolve(process.env.MUSIKCUBE_SOURCE || join(workspace, '../../musikcube'));
const sdk = join(workspace, 'sdk');
const args = process.argv.slice(2);
if (args.length > 1 || (args.length === 1 && args[0] !== '--clean')) {
  console.error('Usage: node script/build.js [--clean]');
  process.exit(1);
}

function run(program, args, env = process.env) {
  const result = spawnSync(program, args, { cwd: workspace, env, stdio: 'inherit' });
  if (result.error || result.status !== 0) {
    throw result.error || new Error(`${program} failed (${result.signal || result.status})`);
  }
}

try {
  run(process.execPath, [join(source, 'script/build-and-stage-sdk.js'), `--output=${sdk}`, ...args]);
  run(process.execPath, [join(__dirname, 'archive-release.js'), '--sdk', sdk, '--stage-only', '--stage-bin']);
  const executable = process.platform === 'win32' ? 'musikcube.exe' : 'musikcube';
  console.log(`SDK: ${sdk}\nApp: ${join(workspace, 'bin', executable)}`);
} catch (error) {
  console.error(error.message);
  process.exitCode = 1;
}
