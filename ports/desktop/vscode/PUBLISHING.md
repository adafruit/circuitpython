# Publishing the extension

The `vscode` job of `.github/workflows/desktop.yml` runs the unit tests and packages the `.vsix`
on every push. A tag `vscode-vX.Y.Z` (X.Y.Z = `version` in package.json, checked) makes the
`publish-vscode` job send that same `.vsix` to the Visual Studio Marketplace and to Open VSX. Each
store is skipped until it is set up, so the tag is harmless before then.

## The program the extension downloads

`release.json` names a `desktop-v*` release and the sha256 of each program package. CI rewrites
it before packaging (`node tools/pin-release.js --latest`: the newest `desktop-v*` release on
GitHub; on a `desktop-v*` tag the release job pins that tag's own packages). The committed file is
the fallback for packaging by hand; refresh it with `node tools/pin-release.js --latest`.

So publish an extension version only after a `desktop-v*` release whose program understands the
extension's command line. desktop-v0.9.16 predates `--trace` (it has `--trace-bus`), so 0.5.0
needs a newer desktop release first.

## One-time setup

### GitHub

1. Settings > Environments > New environment `marketplace`. Add yourself as a required reviewer
   and limit it to tags `vscode-v*` (Deployment branches and tags > Selected > tag rule
   `vscode-v*`).

### Visual Studio Marketplace (Trusted Publishing, no token)

1. On https://marketplace.visualstudio.com/manage, open the publisher **makerclass**.
2. Add a Trusted Publishing (OIDC) policy for GitHub Actions: repository
   `MakerClassCZ/cp-desktop-lab`, workflow `desktop.yml`, environment `marketplace`.
3. In GitHub, Settings > Secrets and variables > Actions > Variables: `VSCE_TRUSTED_PUBLISHING` =
   `true` (repository or `marketplace` environment variable). Without it the step is skipped.

The job runs `npx @vscode/vsce@4.1.1 publish --oidc` with `id-token: write`. Personal access
tokens for all organizations were retired on 2026-12-01, so there is no `VSCE_PAT` path.

### Open VSX

1. Sign in at https://open-vsx.org with GitHub, link an Eclipse account and sign the Publisher
   Agreement (profile page).
2. Create an access token (Settings > Access Tokens).
3. Create the namespace once: `npx ovsx@1.4.0 create-namespace makerclass -p TOKEN`.
4. Ask for the namespace to be verified (an issue at https://github.com/EclipseFdn/open-vsx.org).
5. In GitHub, add the token as the secret `OVSX_PAT` of the `marketplace` environment (or of
   the repository). Without it the step is skipped.

## A release

1. Bump `version` in package.json, describe it in CHANGELOG.md, commit.
2. `git tag vscode-vX.Y.Z && git push lab vscode-vX.Y.Z`.
3. Approve the `marketplace` environment in the workflow run.

The Marketplace refuses a version it already has: every publish needs a new version.

## By hand

```
node --test test/*.test.js
node tools/pin-release.js --latest
npx --yes @vscode/vsce@4.1.1 package
```

`python tools/make-icon.py` redraws `images/icon.png` (needs Pillow).
