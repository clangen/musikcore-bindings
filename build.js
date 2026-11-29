/* build all bindings and sample apps, sharing one staged SDK. */
const { join, resolve } = require('node:path');
const { run } = require('./script/build-common');

const root = __dirname;
const args = process.argv.slice(2);
let sdk = process.env.MUSIKCORE_SDK ? resolve(process.env.MUSIKCORE_SDK) : null;
if (args.length === 2 && args[0] === '--sdk' && args[1] && !args[1].startsWith('--')) sdk = resolve(args[1]);
else if (args.length) {
    console.error('Usage: node build.js [--sdk <path>]');
    process.exit(1);
}

try {
    run(process.execPath, [join(root, 'rust/script/build.js'), ...(sdk ? ['--sdk', sdk] : [])], root);
    sdk ||= join(root, 'build/sdk');
    for (const binding of ['dotnet', 'cpp']) {
        run(process.execPath, [join(root, binding, 'script/build.js'), '--sdk', sdk], root);
    }
} catch (error) {
    console.error(error.message);
    process.exitCode = 1;
}
