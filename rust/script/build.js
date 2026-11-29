/* build and stage the sibling musikcube SDK, then build the Rust frontend. */
const { spawnSync } = require('node:child_process');
const { join, resolve } = require('node:path');
const fs = require('node:fs');
const { stageRuntime } = require('../../script/build-common');

const workspace = resolve(__dirname, '..');
const source = resolve(process.env.MUSIKCUBE_SOURCE || join(workspace, '../../musikcube'));
const args = process.argv.slice(2);
let sdk = process.env.MUSIKCORE_SDK ? resolve(process.env.MUSIKCORE_SDK) : null;
let clean = false;
for (let i = 0; i < args.length; ++i) {
  if (args[i] === '--clean') clean = true;
  else if (args[i] === '--sdk' && args[i + 1] && !args[i + 1].startsWith('--')) sdk = resolve(args[++i]);
  else {
    console.error('Usage: node script/build.js [--clean] [--sdk <path>]');
    process.exit(1);
  }
}
if (clean && sdk) {
  console.error('--clean cannot be used with an existing SDK');
  process.exit(1);
}

function run(program, args, env = process.env) {
  const result = spawnSync(program, args, { cwd: workspace, env, stdio: 'inherit' });
  if (result.error || result.status !== 0) {
    throw result.error || new Error(`${program} failed (${result.signal || result.status})`);
  }
}

try {
  if (!sdk) {
    sdk = join(workspace, '../build/sdk');
    run(process.execPath, [join(source, 'script/build-and-stage-sdk.js'), `--output=${sdk}`, ...(clean ? ['--clean'] : [])]);
  }
  run(process.execPath, [join(__dirname, 'archive-release.js'), '--sdk', sdk, '--stage-only', '--stage-bin']);
  const executable = process.platform === 'win32' ? 'musikcube.exe' : 'musikcube';
  if (process.platform === 'win32') {
    const output = join(workspace, '../bin');
    stageRuntime(sdk, output);
    fs.copyFileSync(join(workspace, 'bin', executable), join(output, 'musikcube-rust.exe'));
    console.log(`SDK: ${sdk}\nApp: ${join(output, "musikcube-rust.exe")}`);
  } else {
    console.log(`SDK: ${sdk}\nApp: ${join(workspace, "bin", executable)}`);
  }
} catch (error) {
  console.error(error.message);
  process.exitCode = 1;
}
