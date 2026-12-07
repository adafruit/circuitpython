// node --test test/program.test.js: finding and downloading the program, without VS Code.
const test = require('node:test');
const assert = require('node:assert');
const crypto = require('crypto');
const fs = require('fs');
const os = require('os');
const path = require('path');
const { execFileSync } = require('child_process');
const program = require('../program');
const pin = require('../tools/pin-release');

test('each computer gets its package; the ones without a build get a message', () => {
    assert.deepStrictEqual(program.assetFor('linux', 'x64'),
        { name: 'circuitpython-linux-x86_64.tar.gz', dir: 'circuitpython-linux-x86_64', exe: 'circuitpython' });
    assert.strictEqual(program.assetFor('linux', 'arm64').name, 'circuitpython-linux-aarch64.tar.gz');
    assert.strictEqual(program.assetFor('linux', 'ia32').name, 'circuitpython-linux-i386.tar.gz');
    assert.strictEqual(program.assetFor('darwin', 'arm64').name, 'circuitpython-macos-arm64.tar.gz');
    assert.deepStrictEqual(program.assetFor('win32', 'x64'),
        { name: 'circuitpython-windows-x64.zip', dir: 'circuitpython-windows-x64', exe: 'circuitpython.exe' });
    for (const [platform, arch] of [['darwin', 'x64'], ['win32', 'arm64'], ['linux', 'arm'], ['freebsd', 'x64']]) {
        assert.strictEqual(program.assetFor(platform, arch), null, platform + ' ' + arch);
        assert.match(program.unsupportedMessage(platform, arch), /Build it from source/);
    }
});

test('the committed release.json names a desktop-v* tag and a sha256 for every package', () => {
    const release = program.loadRelease();
    assert.match(release.tag, /^desktop-v\d/);
    assert.strictEqual(release.repo, 'MakerClassCZ/cp-desktop-lab');
    for (const name of Object.values(program.PACKAGES)) {
        assert.match(release.assets[name].sha256, /^[0-9a-f]{64}$/, name);
    }
});

// A fake file system: only these paths exist.
function files(...paths) {
    const set = new Set(paths);
    return (p) => set.has(p);
}

test('lookup order: launch.json, the setting, the download, PATH', () => {
    const env = { PATH: '/usr/bin:/opt/cp' };
    const base = { platform: 'linux', env, managed: '/s/desktop-v1/circuitpython-linux-x86_64/circuitpython' };
    const all = files('/a/cp', '/b/cp', base.managed, '/opt/cp/circuitpython');
    assert.deepStrictEqual(program.findProgram(Object.assign({ launch: '/a/cp', setting: '/b/cp', isFile: all }, base)), { program: '/a/cp', source: 'launch' });
    assert.deepStrictEqual(program.findProgram(Object.assign({ setting: '/b/cp', isFile: all }, base)), { program: '/b/cp', source: 'setting' });
    assert.deepStrictEqual(program.findProgram(Object.assign({ isFile: all }, base)), { program: base.managed, source: 'download' });
    assert.deepStrictEqual(program.findProgram(Object.assign({ isFile: files('/opt/cp/circuitpython') }, base)), { program: '/opt/cp/circuitpython', source: 'path' });
    assert.strictEqual(program.findProgram(Object.assign({ isFile: files() }, base)), null);
});

test('the old default "circuitpython" in launch.json is looked for; another name is used as given', () => {
    const o = { platform: 'linux', env: { PATH: '/opt/cp' }, managed: '/m/circuitpython', isFile: files('/m/circuitpython') };
    assert.deepStrictEqual(program.findProgram(Object.assign({ launch: 'circuitpython' }, o)), { program: '/m/circuitpython', source: 'download' });
    assert.deepStrictEqual(program.findProgram(Object.assign({ launch: '/nowhere/cp' }, o)), { program: '/nowhere/cp', source: 'launch' });
});

test('Windows: circuitpython.exe, with or without .exe in the configuration', () => {
    const o = { platform: 'win32', env: { PATH: 'C:\\Tools;C:\\cp', PATHEXT: '.COM;.EXE;.BAT' } };
    assert.deepStrictEqual(program.findProgram(Object.assign({ isFile: files('C:\\cp\\circuitpython.exe') }, o)),
        { program: 'C:\\cp\\circuitpython.exe', source: 'path' });
    // A file without an extension on PATH is not a Windows program.
    assert.strictEqual(program.findProgram(Object.assign({ isFile: files('C:\\cp\\circuitpython') }, o)), null);
    assert.deepStrictEqual(program.findProgram(Object.assign({ launch: 'C:\\lab\\circuitpython', isFile: files('C:\\lab\\circuitpython.exe') }, o)),
        { program: 'C:\\lab\\circuitpython.exe', source: 'launch' });
    assert.strictEqual(program.exeName('win32'), 'circuitpython.exe');
    assert.strictEqual(program.managedPath('S', { tag: 'desktop-v1' }, program.assetFor('win32', 'x64')),
        path.join('S', 'desktop-v1', 'circuitpython-windows-x64', 'circuitpython.exe'));
});

test('a tag that is not a plain name gives no place to download to', () => {
    assert.strictEqual(program.managedPath('/s', { tag: '../x' }, program.assetFor('linux', 'x64')), null);
});

test('sha256: a matching download passes, another is refused', () => {
    const data = Buffer.from('program');
    const sum = crypto.createHash('sha256').update(data).digest('hex');
    program.checkSha256(data, sum);
    program.checkSha256(data, sum.toUpperCase());
    assert.throws(() => program.checkSha256(Buffer.from('other'), sum), /sha256/);
    assert.throws(() => program.checkSha256(data, undefined), /sha256/);
});

// A package as the release has it: DIR/circuitpython inside a .tar.gz.
function makePackage(root) {
    const asset = { name: 'circuitpython-test.tar.gz', dir: 'circuitpython-test', exe: 'circuitpython' };
    const src = path.join(root, 'src');
    fs.mkdirSync(path.join(src, asset.dir), { recursive: true });
    fs.writeFileSync(path.join(src, asset.dir, asset.exe), '#!/bin/sh\necho hi\n');
    fs.writeFileSync(path.join(src, asset.dir, 'debugadapter.py'), '# adapter\n');
    const archive = path.join(root, asset.name);
    const tar = process.platform === 'win32' ? path.join(process.env.SystemRoot, 'System32', 'tar.exe') : 'tar';
    execFileSync(tar, ['-czf', archive, '-C', src, asset.dir]);
    const data = fs.readFileSync(archive);
    const release = { repo: 'o/r', tag: 'desktop-v9.9.9', assets: { [asset.name]: { sha256: crypto.createHash('sha256').update(data).digest('hex'), size: data.length } } };
    return { asset, data, release };
}

test('download: checked, unpacked into its tag, executable; older tags removed', async () => {
    const root = fs.mkdtempSync(path.join(os.tmpdir(), 'cp-program-'));
    try {
        const { asset, data, release } = makePackage(root);
        const storage = path.join(root, 'storage');
        fs.mkdirSync(path.join(storage, 'desktop-v0.0.1'), { recursive: true });
        const urls = [];
        const exe = await program.install(storage, release, asset, { fetch: async (url) => { urls.push(url); return data; } });
        assert.deepStrictEqual(urls, ['https://github.com/o/r/releases/download/desktop-v9.9.9/circuitpython-test.tar.gz']);
        assert.strictEqual(exe, path.join(storage, 'desktop-v9.9.9', 'circuitpython-test', 'circuitpython'));
        assert.ok(fs.existsSync(path.join(path.dirname(exe), 'debugadapter.py')));
        if (process.platform !== 'win32') {
            assert.ok(fs.statSync(exe).mode & 0o100, 'executable');
        }
        assert.deepStrictEqual(fs.readdirSync(storage), ['desktop-v9.9.9']);
    } finally {
        fs.rmSync(root, { recursive: true, force: true });
    }
});

test('download: a wrong sha256 leaves nothing behind', async () => {
    const root = fs.mkdtempSync(path.join(os.tmpdir(), 'cp-program-'));
    try {
        const { asset, release } = makePackage(root);
        const storage = path.join(root, 'storage');
        await assert.rejects(program.install(storage, release, asset, { fetch: async () => Buffer.from('tampered') }), /sha256/);
        assert.ok(!fs.existsSync(path.join(storage, release.tag)));
        await assert.rejects(program.install(storage, { repo: 'o/r', tag: 't', assets: {} }, asset, { fetch: async () => Buffer.alloc(0) }), /packaged without/);
    } finally {
        fs.rmSync(root, { recursive: true, force: true });
    }
});

test('pin-release: digests from local packages or from GitHub release assets', () => {
    const root = fs.mkdtempSync(path.join(os.tmpdir(), 'cp-pin-'));
    try {
        for (const name of Object.values(program.PACKAGES)) {
            fs.writeFileSync(path.join(root, name), name);
        }
        const local = pin.fromDir('desktop-v1.0.0', root);
        const name = 'circuitpython-windows-x64.zip';
        assert.strictEqual(local.tag, 'desktop-v1.0.0');
        assert.strictEqual(local.assets[name].sha256, crypto.createHash('sha256').update(name).digest('hex'));
        const remote = pin.fromRelease({
            tag_name: 'desktop-v1.0.0',
            assets: Object.values(program.PACKAGES).map((n) => ({ name: n, size: 1, digest: 'sha256:' + 'a'.repeat(64) })),
        });
        assert.strictEqual(remote.assets[name].sha256, 'a'.repeat(64));
        assert.throws(() => pin.fromRelease({ tag_name: 'x', assets: [] }), /has no/);
    } finally {
        fs.rmSync(root, { recursive: true, force: true });
    }
});
