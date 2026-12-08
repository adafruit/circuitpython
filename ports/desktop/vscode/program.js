// Finding the circuitpython program, and downloading the release this extension was packaged
// with. No VS Code here: tested with node (test/program.test.js).
const crypto = require('crypto');
const fs = require('fs');
const path = require('path');
const { execFile } = require('child_process');

const RELEASES = 'https://github.com/MakerClassCZ/cp-desktop-lab/releases';
const BUILD_DOCS = 'https://github.com/MakerClassCZ/cp-desktop-lab/blob/desktop/ports/desktop/docs/building.md';
const LEGACY_DEFAULT = 'circuitpython';     // launch.json's program before 0.5.0

// process.platform-process.arch -> the release's package (a folder of the same name inside).
const PACKAGES = {
    'linux-x64': 'circuitpython-linux-x86_64.tar.gz',
    'linux-arm64': 'circuitpython-linux-aarch64.tar.gz',
    'linux-ia32': 'circuitpython-linux-i386.tar.gz',
    'darwin-arm64': 'circuitpython-macos-arm64.tar.gz',
    'win32-x64': 'circuitpython-windows-x64.zip',
};

function exeName(platform) {
    return platform === 'win32' ? 'circuitpython.exe' : 'circuitpython';
}

// The package for this computer, or null when the releases have none.
function assetFor(platform, arch) {
    const name = PACKAGES[platform + '-' + arch];
    if (!name) {
        return null;
    }
    return { name, dir: name.replace(/\.(tar\.gz|zip)$/, ''), exe: exeName(platform) };
}

function unsupportedMessage(platform, arch) {
    return 'CP Desktop Lab has no ready-made program for ' + platform + ' ' + arch
        + ' (built: Linux x86_64, aarch64 and i386, Windows x64, macOS on Apple silicon). Build it from source ('
        + BUILD_DOCS + ') and set cpDesktopLab.program to it.';
}

function isFile(p) {
    try {
        return fs.statSync(p).isFile();
    } catch (e) {
        return false;
    }
}

// A path as it is, or with .exe on Windows.
function existing(p, platform, check) {
    if (check(p)) {
        return p;
    }
    if (platform === 'win32' && path.win32.extname(p) === '' && check(p + '.exe')) {
        return p + '.exe';
    }
    return null;
}

// A bare name looked up on PATH (with PATHEXT on Windows).
function onPath(name, env, platform, check) {
    const p = platform === 'win32' ? path.win32 : path.posix;
    const dirs = String(env.PATH || env.Path || '').split(platform === 'win32' ? ';' : ':').filter(Boolean);
    const exts = platform === 'win32'
        ? [''].concat(String(env.PATHEXT || '.EXE').split(';').filter(Boolean).map((e) => e.toLowerCase()))
        : [''];
    for (const dir of dirs) {
        for (const ext of exts) {
            const full = p.join(dir, name + ext);
            if ((platform !== 'win32' || ext !== '' || p.extname(name) !== '') && check(full)) {
                return full;
            }
        }
    }
    return null;
}

function hasDir(name) {
    return /[/\\]/.test(name);
}

// One configured program: a path, or a bare name on PATH.
function resolveOne(name, o) {
    return hasDir(name) || path.isAbsolute(name)
        ? existing(name, o.platform, o.isFile)
        : onPath(name, o.env, o.platform, o.isFile);
}

// launch.json's program -> the cpDesktopLab.program setting -> the managed download -> PATH.
// A program named in launch.json or the setting is used as given (the terminal reports a wrong
// one); only the old default, a bare "circuitpython", is looked for. Returns
// { program, source } or null.
function findProgram(o) {
    const opts = Object.assign({ platform: process.platform, env: process.env, isFile }, o);
    for (const [source, value] of [['launch', opts.launch], ['setting', opts.setting]]) {
        if (value && value !== LEGACY_DEFAULT) {
            return { program: resolveOne(value, opts) || value, source };
        }
    }
    if (opts.managed && opts.isFile(opts.managed)) {
        return { program: opts.managed, source: 'download' };
    }
    const found = onPath(LEGACY_DEFAULT, opts.env, opts.platform, opts.isFile);
    return found ? { program: found, source: 'path' } : null;
}

// Where the download of this release lives: STORAGE/TAG/DIR/circuitpython[.exe].
function managedPath(storage, release, asset) {
    if (!storage || !release || !asset || !/^[\w.-]+$/.test(release.tag)) {
        return null;
    }
    return path.join(storage, release.tag, asset.dir, asset.exe);
}

function checkSha256(data, want) {
    const got = crypto.createHash('sha256').update(data).digest('hex');
    if (!want || String(want).toLowerCase() !== got) {
        throw new Error('the download does not match the sha256 this extension was packaged with');
    }
}

function downloadUrl(release, asset) {
    return 'https://github.com/' + release.repo + '/releases/download/' + release.tag + '/' + asset.name;
}

function run(cmd, args) {
    return new Promise((resolve, reject) => {
        execFile(cmd, args, { windowsHide: true, timeout: 120000 }, (error, stdout, stderr) => {
            if (error) {
                reject(new Error(cmd + ': ' + (String(stderr).trim() || error.message)));
            } else {
                resolve();
            }
        });
    });
}

// Windows' own tar (bsdtar) unpacks a .zip; Git's GNU tar earlier on PATH would not.
async function unpack(archive, into, platform = process.platform) {
    if (platform !== 'win32') {
        await run('tar', ['-xzf', archive, '-C', into]);
        return;
    }
    const tar = path.join(process.env.SystemRoot || 'C:\\Windows', 'System32', 'tar.exe');
    try {
        await run(tar, ['-xf', archive, '-C', into]);
    } catch (e) {
        const q = (s) => "'" + s.replace(/'/g, "''") + "'";
        await run('powershell.exe', ['-NoProfile', '-NonInteractive', '-Command',
            'Expand-Archive -LiteralPath ' + q(archive) + ' -DestinationPath ' + q(into) + ' -Force']);
    }
}

// Download, check, unpack into STORAGE/TAG/DIR and return the program. Other tags' downloads go.
// fetch(url) -> Buffer; unpack(archive, dir) as above (both replaceable for the tests).
async function install(storage, release, asset, o = {}) {
    const entry = release && release.assets && release.assets[asset.name];
    if (!entry || !entry.sha256) {
        throw new Error('this extension was packaged without ' + asset.name);
    }
    const target = managedPath(storage, release, asset);
    if (!target) {
        throw new Error('no place to keep the program');
    }
    const data = await (o.fetch || defaultFetch)(downloadUrl(release, asset));
    checkSha256(data, entry.sha256);
    fs.mkdirSync(storage, { recursive: true });
    const tmp = fs.mkdtempSync(path.join(storage, '.download-'));
    try {
        const archive = path.join(tmp, asset.name);
        fs.writeFileSync(archive, data);
        const out = path.join(tmp, 'out');
        fs.mkdirSync(out);
        await (o.unpack || unpack)(archive, out);
        const exe = path.join(out, asset.dir, asset.exe);
        if (!isFile(exe)) {
            throw new Error(asset.name + ' has no ' + asset.dir + '/' + asset.exe);
        }
        fs.chmodSync(exe, 0o755);
        const dest = path.dirname(target);
        fs.mkdirSync(path.dirname(dest), { recursive: true });
        fs.rmSync(dest, { recursive: true, force: true });
        fs.renameSync(path.join(out, asset.dir), dest);
    } finally {
        fs.rmSync(tmp, { recursive: true, force: true, maxRetries: 3 });
    }
    for (const name of fs.readdirSync(storage)) {
        if (name !== release.tag && name.startsWith('desktop-v')) {
            try {
                fs.rmSync(path.join(storage, name), { recursive: true, force: true });
            } catch (e) {
                // In use (Windows): left for the next download.
            }
        }
    }
    return target;
}

async function defaultFetch(url) {
    const got = await require('./libinstall').get(url);
    if (got.status !== 200) {
        throw new Error('HTTP ' + got.status + ' for ' + url);
    }
    return got.body;
}

function loadRelease(dir = __dirname) {
    try {
        return JSON.parse(fs.readFileSync(path.join(dir, 'release.json'), 'utf8'));
    } catch (e) {
        return null;
    }
}

module.exports = {
    RELEASES, PACKAGES, LEGACY_DEFAULT, assetFor, unsupportedMessage, exeName, findProgram, onPath,
    managedPath, checkSha256, downloadUrl, unpack, install, loadRelease, isFile,
};
