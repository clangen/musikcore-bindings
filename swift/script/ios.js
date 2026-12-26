/* package the Swift sources and both native slices as a single local SwiftPM dependency. */
const { execFileSync } = require('node:child_process');
const {
    cpSync, existsSync, mkdirSync, mkdtempSync, readdirSync, realpathSync, renameSync, rmSync,
} = require('node:fs');
const { basename, join, resolve } = require('node:path');
const { run, sdkFromArgs } = require('../../script/build-common');
const { iOS, device, simulator, workspace } = require('./platforms');

const artifacts = join(workspace, 'Artifacts');
const output = resolve(workspace, '../build/swift-ios');

function stageSDK(sdk, profiles) {
    const bundles = readdirSync(sdk).filter(file => file.endsWith('.xcframework'));
    if (!bundles.includes('musikcore_native.xcframework')) {
        throw new Error('Missing musikcore_native.xcframework in ' + sdk);
    }

    /* check both slices before replacing the frameworks used by the local package. */
    for (const bundle of bundles) {
        const name = basename(bundle, '.xcframework');
        for (const { slice } of profiles) {
            const binary = join(sdk, bundle, slice, name + '.framework', name);
            if (!existsSync(binary)) {
                throw new Error('Build the iOS SDK first. Missing ' + binary);
            }
        }
    }

    mkdirSync(artifacts, { recursive: true });
    if (realpathSync(sdk) !== realpathSync(artifacts)) {
        cpSync(join(sdk, 'LICENSE.txt'), join(artifacts, 'LICENSE.txt'));

        /* SwiftPM discovers every XCFramework here, including obsolete plugins. */
        for (const file of readdirSync(artifacts)) {
            if (file.endsWith('.xcframework')) {
                rmSync(join(artifacts, file), { recursive: true });
            }
        }

        for (const file of bundles) {
            cpSync(join(sdk, file), join(artifacts, file), { recursive: true });
        }
    }

    return bundles;
}

function buildClient({ build, options, slice, target }, bundles) {
    /* build a consumer with SwiftPM so that a packaging or linker regression
    fails here, even on machines without a Simulator runtime. */
    run('swift', ['build', '--product', 'Streaming', ...options], join(workspace, 'tests/Simulator'));

    const executable = join(build, 'Streaming');
    cpSync(join(build, 'swiftpm/debug/Streaming'), executable);

    /* the app can launch without its optional plugins. only the native core
    should appear as a direct dependency of the Swift executable. */
    const linked = execFileSync('otool', ['-L', executable], { encoding: 'utf8' });
    const frameworks = join(build, 'Frameworks');
    rmSync(frameworks, { recursive: true, force: true });

    for (const bundle of bundles) {
        const name = basename(bundle, '.xcframework');
        const framework = name + '.framework';
        const required = linked.includes('@rpath/' + framework + '/' + name + ' ');

        if (required !== (name === 'musikcore_native')) {
            throw new Error('Unexpected SwiftPM linkage for ' + name + ' on ' + target);
        }

        /* simctl runs the executable directly. mirror the app's Frameworks directory. */
        cpSync(join(artifacts, bundle, slice, framework), join(frameworks, framework), { recursive: true });
    }

    console.log('Verified musikcore for ' + target);
}

function archive(bundles) {
    const staging = mkdtempSync(join(output, 'package-'));
    const directory = join(staging, 'musikcore');

    try {
        /* the archive uses the checkout's manifest and excludes developer fixtures,
        intermediate builds and paths to the local SDK. */
        mkdirSync(directory);
        for (const path of ['Package.swift', 'bindings', '../LICENSE']) {
            cpSync(join(workspace, path), join(directory, basename(path)), { recursive: true });
        }

        cpSync(join(artifacts, 'LICENSE.txt'), join(directory, 'LICENSE-musikcore.txt'));
        for (const file of bundles) {
            cpSync(join(artifacts, file), join(directory, 'Artifacts', file), { recursive: true });
        }

        const destination = join(output, 'musikcore.zip');
        run('ditto', ['-c', '-k', '--norsrc', '--keepParent', 'musikcore', 'musikcore.zip'], staging);
        renameSync(join(staging, 'musikcore.zip'), destination);
        console.log('Swift package: ' + destination);
    } finally {
        rmSync(staging, { recursive: true, force: true });
    }
}

function main() {
    const sdk = sdkFromArgs(process.argv.slice(2), resolve(workspace, '../../musikcube/build/ios/sdk'));
    const profiles = [device, simulator].map(iOS);
    const bundles = stageSDK(sdk, profiles);

    for (const profile of profiles) {
        buildClient(profile, bundles);
    }

    archive(bundles);
}

try {
    main();
} catch (error) {
    console.error(error.message);
    process.exitCode = 1;
}
