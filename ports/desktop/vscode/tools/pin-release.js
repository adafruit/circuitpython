// Writes release.json: the desktop-v* release whose programs the extension downloads, with the
// sha256 of each package. Run before `vsce package`.
//   node tools/pin-release.js TAG DIR    the packages in DIR (a release being built)
//   node tools/pin-release.js TAG        a published release's digests from GitHub
//   node tools/pin-release.js --latest   the newest published desktop-v* release
// GITHUB_TOKEN or GH_TOKEN, if set, lifts GitHub's rate limit.
const crypto = require('crypto');
const fs = require('fs');
const https = require('https');
const path = require('path');
const { PACKAGES } = require('../program');

const REPO = process.env.CP_LAB_REPO || 'MakerClassCZ/cp-desktop-lab';
const OUT = path.join(__dirname, '..', 'release.json');
const NAMES = Object.values(PACKAGES);

function api(url) {
    const headers = { 'User-Agent': 'cp-desktop-lab-pin', Accept: 'application/vnd.github+json' };
    const token = process.env.GITHUB_TOKEN || process.env.GH_TOKEN;
    if (token) {
        headers.Authorization = 'Bearer ' + token;
    }
    return new Promise((resolve, reject) => {
        https.get(url, { headers }, (res) => {
            const chunks = [];
            res.on('data', (c) => chunks.push(c));
            res.on('end', () => {
                const body = Buffer.concat(chunks).toString('utf8');
                if (res.statusCode !== 200) {
                    reject(new Error('HTTP ' + res.statusCode + ' for ' + url + ': ' + body.slice(0, 200)));
                } else {
                    resolve(JSON.parse(body));
                }
            });
        }).on('error', reject);
    });
}

function fromDir(tag, dir) {
    const assets = {};
    for (const name of NAMES) {
        const data = fs.readFileSync(path.join(dir, name));
        assets[name] = { sha256: crypto.createHash('sha256').update(data).digest('hex'), size: data.length };
    }
    return { repo: REPO, tag, assets };
}

function fromRelease(release) {
    const assets = {};
    for (const name of NAMES) {
        const a = release.assets.find((x) => x.name === name);
        if (!a || !/^sha256:[0-9a-f]{64}$/.test(a.digest || '')) {
            throw new Error(release.tag_name + ' has no ' + name + ' with a sha256 digest');
        }
        assets[name] = { sha256: a.digest.slice(7), size: a.size };
    }
    return { repo: REPO, tag: release.tag_name, assets };
}

async function main(args) {
    let pinned;
    if (args[0] === '--latest') {
        const list = await api('https://api.github.com/repos/' + REPO + '/releases?per_page=50');
        const release = list.find((r) => !r.draft && r.tag_name.startsWith('desktop-v'));
        if (!release) {
            throw new Error('no desktop-v* release in ' + REPO);
        }
        pinned = fromRelease(release);
    } else if (args.length === 2) {
        pinned = fromDir(args[0], args[1]);
    } else if (args.length === 1) {
        pinned = fromRelease(await api('https://api.github.com/repos/' + REPO + '/releases/tags/' + encodeURIComponent(args[0])));
    } else {
        throw new Error('usage: node tools/pin-release.js TAG [DIR] | --latest');
    }
    fs.writeFileSync(OUT, JSON.stringify(pinned, null, 2) + '\n');
    console.log('release.json: ' + pinned.tag);
}

if (require.main === module) {
    main(process.argv.slice(2)).catch((e) => {
        console.error(e.message);
        process.exit(1);
    });
}

module.exports = { fromDir, fromRelease };
