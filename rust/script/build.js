/* build the sibling musikcube SDK and the Rust frontend in release mode. */
const { spawnSync } = require('node:child_process');
const { existsSync, mkdirSync, realpathSync, rmSync } = require('node:fs');
const { dirname, join, resolve } = require('node:path');

const workspace = resolve(__dirname, '..');
const source = resolve(workspace, '../../musikcube');
const root = dirname(source);
const vendor = join(root, 'vendor-x86_64-zig-glibc2.28');
const build = join(source, 'build/rust-sdk-linux');
const sdk = join(workspace, 'sdk');

function run(program, args, env = process.env, capture = false, cwd = source) {
  const result = spawnSync(program, args, {
    cwd,
    env,
    encoding: 'utf8',
    stdio: capture ? ['ignore', 'pipe', 'inherit'] : 'inherit',
  });

  if (result.error || result.status !== 0) {
    throw result.error || new Error(`${program} failed (${result.signal || result.status})`);
  }
  return capture ? result.stdout.trim() : undefined;
}

async function buildLinux() {
  if (process.arch !== 'x64') {
    throw new Error('The Linux SDK build requires x86-64.');
  }
  const { buildArchiveConfiguration, configureZigArchive } = require(join(source, 'script/unix-build-config'));
  const config = buildArchiveConfiguration(root, 'zig');

  /* the Zig toolchain also reads static libraries through this checkout link. */
  const link = join(source, 'vendor');
  if (!existsSync(link) || realpathSync(link) !== realpathSync(vendor)) {
    throw new Error(`The musikcube vendor link must point to ${vendor}. Build the Zig vendors first.`);
  }

  /* verify the vendor build and reuse musikcube's compiler and sysroot setup. */
  await configureZigArchive(config, { root, vendor, run });
  mkdirSync(build, { recursive: true });
  mkdirSync(config.env.TMPDIR, { recursive: true });

  console.log('Staging native dependencies and building musikcore...');
  run('bash', [join(source, 'script/stage-vendor-libraries.sh'), vendor], config.env, false, build);
  run('cmake', [
    '-S', source, '-B', build, ...config.cmake,
    '-DCMAKE_BUILD_TYPE=Release', '-DBUILD_STANDALONE=true', '-DBUILD_TESTING=OFF',
    `-DMUSIKCUBE_VENDOR_ROOT=${vendor}`,
    `-DMUSIKCUBE_RUNTIME_OUTPUT_DIRECTORY=${join(build, 'bin')}`,
  ], config.env);
  run('cmake', ['--build', build, '--parallel', '8', '--target', 'musikcube', 'musikcubed'], config.env);
  run('sh', [join(source, 'script/patch-rpath.sh'), source], config.env, false, build);

  /* remove old plugins and libraries so the SDK cannot mix builds. */
  console.log('Installing SDK and building Rust release...');
  for (const name of ['lib', 'plugins']) {
    rmSync(join(sdk, 'share/musikcube', name), { recursive: true, force: true });
  }
  for (const component of ['musikcoreSDK', 'musikcorePlugins']) {
    run('cmake', ['--install', build, '--prefix', sdk, '--component', component], config.env);
  }

}

async function main() {
  if (process.platform === 'linux') {
    await buildLinux();
  }
  else if (process.platform === 'darwin') {
    run(process.execPath, [join(__dirname, 'stage-sdk-macos.js')]);
  }
  else if (process.platform === 'win32') {
    run('powershell.exe', ['-NoProfile', '-ExecutionPolicy', 'Bypass', '-File',
      join(__dirname, 'Build-WindowsSdk.ps1')]);
  }
  else {
    throw new Error(`Unsupported platform: ${process.platform}`);
  }

  run('cargo', ['build', '--release', '--locked'], { ...process.env, MUSIKCORE_SDK: sdk }, false, workspace);
  const executable = process.platform === 'win32' ? 'musikcube.exe' : 'musikcube';
  console.log(`SDK: ${sdk}\nApp: ${join(workspace, 'build/cargo/release', executable)}`);
}

main().catch(error => {
  console.error(error.message);
  process.exitCode = 1;
});
