/* stage the native SDK using musikcube's shared build script. */
const { spawnSync } = require('node:child_process');
const { join, resolve } = require('node:path');
const workspace = resolve(__dirname, '..');
const source = resolve(process.env.MUSIKCUBE_SOURCE || join(workspace, '../../musikcube'));
const output = join(workspace, 'sdk');
const result = spawnSync(process.execPath, [join(source, 'script/build-and-stage-sdk.js'), `--output=${output}`,
  ...process.argv.slice(2)], {
  stdio: 'inherit',
});
if (result.error || result.status !== 0) {
  console.error(result.error?.message || `SDK build failed (${result.signal || result.status})`);
  process.exitCode = 1;
}
