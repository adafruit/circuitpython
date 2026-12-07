// The editor's side of CP Desktop Lab. The debug adapter itself runs inside
// CircuitPython (python/debugadapter.py); this starts the program in a terminal, points VS Code
// at the adapter's port, lets the user pick the board, and reconnects after the program reloads.
const vscode = require('vscode');
const crypto = require('crypto');
const fs = require('fs');
const net = require('net');
const os = require('os');
const path = require('path');
const { execFile } = require('child_process');
const boards = require('./boards');
const { FileTail } = require('./tail');
const libinstall = require('./libinstall');
const { DapLink } = require('./link');
const program = require('./program');

const BOARD_KEY = 'cpDesktopLab.board';

// Connect and hang up until the adapter answers; it treats a silent client as a probe.
function waitForPort(port, timeoutMs, cancelled) {
    return new Promise((resolve, reject) => {
        const started = Date.now();
        const attempt = () => {
            if (cancelled && cancelled()) {
                reject(new Error('cancelled'));
                return;
            }
            const socket = net.connect(port, '127.0.0.1');
            socket.once('connect', () => { socket.destroy(); resolve(); });
            socket.once('error', () => {
                socket.destroy();
                if (timeoutMs > 0 && Date.now() - started > timeoutMs) {
                    reject(new Error('CircuitPython did not open port ' + port));
                } else {
                    setTimeout(attempt, 250);
                }
            });
        };
        attempt();
    });
}

// Until nothing answers on the port: a program ended with its terminal may hold it a moment longer.
function waitForPortClosed(port, timeoutMs) {
    return new Promise((resolve) => {
        const started = Date.now();
        const attempt = () => {
            const socket = net.connect(port, '127.0.0.1');
            socket.once('connect', () => {
                socket.destroy();
                if (Date.now() - started > timeoutMs) {
                    resolve();
                } else {
                    setTimeout(attempt, 100);
                }
            });
            socket.once('error', () => { socket.destroy(); resolve(); });
        };
        attempt();
    });
}

// The program started by the last launch. After a reload (a file saved on the drive) it waits
// for the editor again, so the next F5 connects to it instead of starting a second one.
let running = null;
let runningConfig = null;
let runningToken = null;    // the debug token the running program was given (CIRCUITPY_DEBUG_TOKEN)
let state = null;           // the workspace's memory: the chosen board
let statusItem = null;
let lastProgram = null;     // the program of the last launch, for --list-boards
let busChannel = null;      // the "CircuitPython bus" panel
let busTail = null;         // following the running program's --trace file
let busDir = null;          // the directory that file is in
let problems = null;        // the Problems panel's entries: an exception that ended code.py
let storageDir = null;      // the extension's global storage: the downloaded program
const release = program.loadRelease();  // the desktop release this extension downloads

function isRunning() {
    return running !== null && running.exitStatus === undefined;
}

function settings() {
    return vscode.workspace.getConfiguration('cpDesktopLab');
}

// The downloaded program's place for this computer, or null.
function managedProgram() {
    return program.managedPath(storageDir, release, program.assetFor(process.platform, process.arch));
}

function findProgram(launch) {
    return program.findProgram({ launch, setting: settings().get('program'), managed: managedProgram() });
}

// For --list-boards: the setting, else the last launch's program, else the download or PATH.
function programPath() {
    const found = program.findProgram({ setting: settings().get('program') || lastProgram, managed: managedProgram() });
    return found ? found.program : null;
}

// No program found: download the pinned release, pick one, or open the releases page.
async function askForProgram() {
    const asset = program.assetFor(process.platform, process.arch);
    const entry = asset && release && release.assets && release.assets[asset.name];
    const canDownload = Boolean(entry && storageDir);
    let message;
    const buttons = [];
    if (canDownload) {
        message = 'CP Desktop Lab: the circuitpython program was not found. Download ' + release.tag + ' ('
            + Math.max(1, Math.round(entry.size / 1e6)) + ' MB) from GitHub, or locate a program you have?';
        buttons.push('Download');
    } else if (asset) {
        message = 'CP Desktop Lab: the circuitpython program was not found. Locate it, or get it from the releases page.';
    } else {
        message = program.unsupportedMessage(process.platform, process.arch);
    }
    buttons.push('Locate…', 'Open releases page');
    const answer = await vscode.window.showWarningMessage(message, { modal: true }, ...buttons);
    if (answer === 'Download') {
        try {
            return await vscode.window.withProgress(
                { location: vscode.ProgressLocation.Notification, title: 'CP Desktop Lab: downloading ' + asset.name },
                () => program.install(storageDir, release, asset));
        } catch (e) {
            vscode.window.showErrorMessage('CP Desktop Lab: ' + e.message);
            return undefined;
        }
    }
    if (answer === 'Locate…') {
        const picked = await vscode.window.showOpenDialog({
            canSelectMany: false, openLabel: 'Use this program',
            filters: process.platform === 'win32' ? { Programs: ['exe'] } : undefined,
        });
        if (!picked || picked.length === 0) {
            return undefined;
        }
        await settings().update('program', picked[0].fsPath, vscode.ConfigurationTarget.Global);
        return picked[0].fsPath;
    }
    if (answer === 'Open releases page') {
        vscode.env.openExternal(vscode.Uri.parse(program.RELEASES));
    }
    return undefined;
}

// `program --list-boards`: which boards there are and which adapters are plugged in.
function listBoards(program) {
    return new Promise((resolve) => {
        if (!program) {
            resolve(null);
            return;
        }
        execFile(program, ['--list-boards'], { timeout: 5000, windowsHide: true }, (error, stdout) => {
            const list = boards.parseListBoards(stdout || '');
            resolve(error && list.length === 0 ? null : list);
        });
    });
}

// A name saved before the boards were renamed (desktop, linux) counts as none: asked again.
function rememberedBoard() {
    const board = state ? state.get(BOARD_KEY) : undefined;
    return boards.BOARDS.includes(board) ? board : undefined;
}

function updateStatus() {
    if (!statusItem) {
        return;
    }
    const board = rememberedBoard() || 'virtual';
    statusItem.text = '$(circuit-board) ' + board;
    statusItem.tooltip = 'CircuitPython board for the next debug run (' + (boards.DESCRIPTIONS[board] || board) + '). Click to change.';
    statusItem.show();
}

// The quick pick of boards, the plugged-in adapters marked when the program can tell.
async function pickBoard() {
    const list = await listBoards(programPath());
    const current = rememberedBoard();
    const items = boards.BOARDS.map((name) => {
        const entry = list && list.find((b) => b.name === name);
        let detail = boards.DESCRIPTIONS[name];
        if (entry && !entry.always) {
            detail = (entry.present ? '$(plug) connected · ' : 'not connected · ') + detail;
        }
        return { label: name, description: name === current ? 'current' : '', detail };
    });
    const choice = await vscode.window.showQuickPick(items, {
        placeHolder: list ? 'The board CircuitPython runs as' : 'The board CircuitPython runs as (set cpDesktopLab.program to see which adapters are plugged in)',
    });
    if (!choice) {
        return undefined;
    }
    await state.update(BOARD_KEY, choice.label);
    updateStatus();
    return choice.label;
}

// The board for a launch: the configuration's, else for "auto" the one plugged-in adapter, else
// (for "ask") the remembered choice, else asked.
async function resolveBoard(config) {
    const fixed = boards.configuredBoard(config);
    if (fixed) {
        return fixed;
    }
    if (config.board === 'auto') {
        const found = boards.chooseAuto((await listBoards(config.program)) || []);
        if (found) {
            return found;
        }
    }
    if (config.board !== 'auto' && rememberedBoard()) {
        return rememberedBoard();
    }
    return pickBoard();
}

const DEFAULT_LAUNCH = {
    type: 'cpdesktoplab', request: 'launch', name: 'CP Desktop Lab: run code.py',
    drive: '${workspaceFolder}', board: 'ask', port: 5678,
};

// Launches offered without a launch.json (the Run and Debug view's list).
class DynamicProvider {
    provideDebugConfigurations() {
        return [Object.assign({}, DEFAULT_LAUNCH)];
    }
}

// The board is resolved once VS Code has substituted ${workspaceFolder} in the program's path.
class Provider {
    // F5 without a launch.json: run code.py of the folder.
    resolveDebugConfiguration(folder, config) {
        if (!config.type && !config.request && !config.name) {
            return Object.assign({}, DEFAULT_LAUNCH);
        }
        return config;
    }

    async resolveDebugConfigurationWithSubstitutedVariables(folder, config) {
        if (config.port !== undefined && !(Number.isInteger(config.port) && config.port > 0 && config.port < 65536)) {
            vscode.window.showErrorMessage('CircuitPython: "port" must be a number from 1 to 65535');
            return undefined;
        }
        if (config.request === 'attach' && !config.token) {
            const token = await vscode.window.showInputBox({
                prompt: 'The token circuitpython --debug printed ("debug port N token ...")', password: true,
                ignoreFocusOut: true,
            });
            return token ? Object.assign({}, config, { token: token.trim() }) : undefined;
        }
        if (config.request !== 'launch') {
            return config;
        }
        const found = findProgram(config.program);
        const exe = found ? found.program : await askForProgram();
        if (!exe) {
            return undefined;
        }
        config = Object.assign({}, config, { program: exe });
        lastProgram = exe;
        // A program already running is connected to when the launch is the one it was started
        // with; with other settings it is restarted, or connected to as it is, as the user says.
        if (isRunning()) {
            const changed = runningConfig ? boards.launchChanged(runningConfig, config) : [];
            if (changed.length === 0) {
                return config;
            }
            const answer = await vscode.window.showWarningMessage(
                'CircuitPython: the running program was started with another ' + changed.join(', ') + '.',
                'Restart it', 'Connect to it as it is');
            if (answer === undefined) {
                return undefined;
            }
            if (answer !== 'Restart it') {
                return Object.assign({}, config, { board: runningConfig.board });
            }
            await stopRunning();
        }
        let board;
        try {
            board = await resolveBoard(config);
        } catch (e) {
            vscode.window.showErrorMessage(e.message);
            return undefined;
        }
        if (board === undefined) {
            return undefined;       // the pick was dismissed: no launch
        }
        return Object.assign({}, config, { board });
    }
}

// The running program's bus trace into the panel, shown (without taking focus) at its first line.
// The file is new, in a directory of its own that only this user can enter: a fixed name in a
// shared temp directory could be a link another user placed there. Returns the file.
function followTrace() {
    stopTrace();
    busDir = fs.mkdtempSync(path.join(os.tmpdir(), 'circuitpython-bus-'));
    const file = path.join(busDir, 'bus.txt');
    fs.writeFileSync(file, '', { flag: 'wx', mode: 0o600 });
    let shown = false;
    busChannel.appendLine('--- ' + new Date().toLocaleTimeString() + ' ---');
    busTail = new FileTail(file, (text) => {
        busChannel.append(text);
        if (!shown) {
            shown = true;
            busChannel.show(true);
        }
    });
    busTail.start();
    return file;
}

function stopTrace() {
    if (busTail !== null) {
        busTail.stop();
        busTail = null;
    }
    if (busDir !== null) {
        try {
            fs.rmSync(busDir, { recursive: true, force: true, maxRetries: 5, retryDelay: 200 });
        } catch (e) {
            // The program still holds it open (Windows): the temp directory keeps it.
        }
        busDir = null;
    }
}

class Factory {
    async createDebugAdapterDescriptor(session) {
        const config = session.configuration;
        const port = config.port || 5678;
        if (config.request === 'launch') {
            if (!isRunning()) {
                const folders = vscode.workspace.workspaceFolders;
                const drive = config.drive || (folders && folders[0].uri.fsPath) || '.';
                let tracePath = null;
                if (boards.traceWanted(config, config.board)) {
                    tracePath = followTrace();
                }
                // The program is the terminal's shell, so its console is the terminal and no
                // quoting of paths is needed on any system. The token goes in the environment,
                // not the command line, which other users of the computer can read.
                runningToken = crypto.randomBytes(16).toString('hex');
                running = vscode.window.createTerminal({
                    name: 'CircuitPython' + (config.board && config.board !== 'virtual' ? ' (' + config.board + ')' : ''),
                    shellPath: config.program,
                    shellArgs: boards.buildArgs(config, config.board, drive, port, tracePath),
                    env: { CIRCUITPY_DEBUG_TOKEN: runningToken },
                });
                runningConfig = config;
            }
            running.show(true);
            const terminal = running;
            const token = runningToken;
            try {
                await waitForPort(port, 30000, () => terminal.exitStatus !== undefined);
            } catch (e) {
                if (e.message === 'cancelled') {
                    throw new Error('CircuitPython ended before it opened port ' + port + ' (' + config.program + '); see its terminal');
                }
                throw e;
            }
            if (running !== terminal) {
                throw new Error('CircuitPython was restarted while the editor connected; start debugging again');
            }
            return new vscode.DebugAdapterInlineImplementation(new DapLink(port, token));
        }
        return new vscode.DebugAdapterInlineImplementation(new DapLink(port, null));
    }
}

// Watches each session's messages to tell a program that ended (reconnect when it waits again)
// from a user who pressed Stop (leave it).
const watches = new Map();

class TrackerFactory {
    createDebugAdapterTracker(session) {
        const watch = new boards.SessionWatch();
        watches.set(session.id, watch);
        problems.clear();
        return {
            onDidSendMessage: (message) => {
                watch.fromAdapter(message);
                if (message.type === 'event' && message.event === 'circuitpython.uncaught') {
                    showUncaught(message.body);
                }
            },
            onWillReceiveMessage: (message) => watch.toAdapter(message),
        };
    }
}

// The exception that ended code.py, where it was raised, in the Problems panel.
function showUncaught(body) {
    if (!body || typeof body.path !== 'string' || !Number.isInteger(body.line)) {
        return;
    }
    const line = Math.max(body.line - 1, 0);
    const diagnostic = new vscode.Diagnostic(new vscode.Range(line, 0, line, 1000), String(body.text), vscode.DiagnosticSeverity.Error);
    diagnostic.source = 'CircuitPython';
    problems.set(vscode.Uri.file(body.path), [diagnostic]);
}

// The drive of the running program, else of the workspace's launch (its own drive, else the
// folder): where traceback paths are and where libraries go.
function currentDrive() {
    if (runningConfig && runningConfig.drive) {
        return runningConfig.drive;
    }
    const folders = vscode.workspace.workspaceFolders;
    if (!folders || folders.length === 0) {
        return null;
    }
    return launchConfig(folders[0]).drive.replace('${workspaceFolder}', folders[0].uri.fsPath);
}

// The workspace's own CircuitPython launch, else one made from the settings: the base for Run
// this file.
function launchConfig(folder) {
    const configs = vscode.workspace.getConfiguration('launch', folder.uri).get('configurations') || [];
    const own = configs.find((c) => c.type === 'cpdesktoplab' && c.request === 'launch');
    return Object.assign({ program: programPath() || undefined, drive: folder.uri.fsPath, board: 'ask', port: 5678 },
        own, { type: 'cpdesktoplab', request: 'launch' });
}

// The running program stopped, as the Stop button does: no reconnect to it. A session that has
// ended already is refused (Canceled), and there is nothing to stop then.
async function stopRunning() {
    await vscode.debug.stopDebugging().catch(() => {});
    const old = running;
    const oldPort = (runningConfig && runningConfig.port) || 5678;
    const closed = new Promise((resolve) => {
        const watch = vscode.window.onDidCloseTerminal((t) => {
            if (t === old) {
                watch.dispose();
                resolve();
            }
        });
    });
    old.dispose();
    await closed;
    await waitForPortClosed(oldPort, 10000);
}

// The editor's file (or the one clicked in the explorer) run in place of code.py (--code). A program
// already running is stopped first: it keeps the file it was started with.
async function runFile(uri) {
    const file = uri || (vscode.window.activeTextEditor && vscode.window.activeTextEditor.document.uri);
    const folder = file && vscode.workspace.getWorkspaceFolder(file);
    if (!folder) {
        vscode.window.showErrorMessage('CircuitPython: Run this file needs a file of the workspace open');
        return;
    }
    const config = launchConfig(folder);
    const drive = config.drive.replace('${workspaceFolder}', folder.uri.fsPath);
    const code = boards.codePath(drive, file.fsPath);
    if (code === null) {
        vscode.window.showErrorMessage('CircuitPython: ' + file.fsPath + ' is not on the drive ' + drive);
        return;
    }
    if (isRunning()) {
        await stopRunning();
    }
    await vscode.workspace.saveAll(false);
    await vscode.debug.startDebugging(folder, Object.assign(config, { name: 'CircuitPython: ' + code, code }));
}

// Libraries from PyPI into the drive's lib/, with a notification while it runs and a summary.
// typed: the names are the user's own, so their publisher need not be Adafruit.
async function installInto(names, typed) {
    const drive = currentDrive();
    if (!drive) {
        vscode.window.showErrorMessage('CircuitPython: open the CIRCUITPY folder first');
        return;
    }
    if (names.length === 0) {
        vscode.window.showInformationMessage('CircuitPython: code.py imports no library');
        return;
    }
    let result;
    try {
        result = await vscode.window.withProgress(
            { location: vscode.ProgressLocation.Notification, title: 'CircuitPython: installing into ' + path.join(drive, 'lib') },
            (progress) => libinstall.install(drive, names, (name) => progress.report({ message: name }), { trustNames: typed }));
    } catch (e) {
        vscode.window.showErrorMessage('CircuitPython: ' + e.message);
        return;
    }
    if (result.installed.length > 0) {
        vscode.window.showInformationMessage('CircuitPython: installed into lib/: ' +
            result.installed.map((p) => p.name + ' ' + p.version).join(', '));
    }
    if (result.missing.length > 0) {
        vscode.window.showWarningMessage('CircuitPython: not on PyPI as a CircuitPython library: ' + result.missing.join(', '));
    }
    if (result.refused && result.refused.length > 0) {
        vscode.window.showWarningMessage('CircuitPython: not published by Adafruit, so not installed: ' + result.refused.join(', ')
            + '. Install library... takes a name you trust from anyone.');
    }
}

async function installLibrary() {
    const name = await vscode.window.showInputBox({
        prompt: 'A CircuitPython library: bme280, adafruit_bme280 or adafruit-circuitpython-bme280',
        placeHolder: 'bme280',
    });
    if (name && name.trim()) {
        await installInto([name.trim()], true);
    }
}

async function installFromCode() {
    const drive = currentDrive();
    await installInto(drive ? libinstall.importsOfDrive(drive) : [], false);
}

// `File "code.py", line 3` and `File "/lib/x.py", line 2` in a CircuitPython terminal open that
// file at that line.
const TRACEBACK_LINE = /File "([^"]+)", line (\d+)/g;

class TracebackLinks {
    provideTerminalLinks(context) {
        if (!context.terminal.name.startsWith('CircuitPython')) {
            return [];
        }
        const links = [];
        for (const match of context.line.matchAll(TRACEBACK_LINE)) {
            links.push({
                startIndex: match.index, length: match[0].length, tooltip: 'Open ' + match[1],
                file: match[1], line: parseInt(match[2], 10),
            });
        }
        return links;
    }

    async handleTerminalLink(link) {
        // CircuitPython names files from the drive's root; a path leading out of it opens nothing.
        const drive = currentDrive();
        if (!drive) {
            return;
        }
        const file = path.join(drive, link.file.replace(/^[/\\]+/, ''));
        if (path.relative(drive, file).startsWith('..')) {
            return;
        }
        const line = Math.max(link.line - 1, 0);
        const doc = await vscode.workspace.openTextDocument(vscode.Uri.file(file));
        await vscode.window.showTextDocument(doc, { selection: new vscode.Selection(line, 0, line, 0) });
    }
}

let reconnecting = false;

// A CircuitPython session other than the one that ended; VS Code may still report that one as
// active for a moment.
function anotherSession(ended) {
    const active = vscode.debug.activeDebugSession;
    return active !== undefined && active.type === 'cpdesktoplab' && active.id !== ended.id;
}

async function reconnectLater(session) {
    const watch = watches.get(session.id);
    watches.delete(session.id);
    const config = session.configuration;
    if (!watch || config.request !== 'launch' || reconnecting
        || !watch.shouldReconnect(settings().get('reconnectAfterReload', true))) {
        return;
    }
    const terminal = running;
    if (terminal === null || terminal.exitStatus !== undefined) {
        return;
    }
    reconnecting = true;
    try {
        // The program listens again after its next reload; until then this waits quietly.
        await waitForPort(config.port || 5678, 0,
            () => running !== terminal || terminal.exitStatus !== undefined || anotherSession(session));
        await vscode.debug.startDebugging(session.workspaceFolder, runningConfig || config);
    } catch (e) {
        // The terminal closed or the user started a session: nothing to do.
    } finally {
        reconnecting = false;
    }
}

function activate(context) {
    state = context.workspaceState;
    storageDir = context.globalStorageUri ? context.globalStorageUri.fsPath : null;
    statusItem = vscode.window.createStatusBarItem(vscode.StatusBarAlignment.Left, 50);
    statusItem.command = 'cpDesktopLab.selectBoard';
    context.subscriptions.push(statusItem);
    busChannel = vscode.window.createOutputChannel('CircuitPython bus');
    problems = vscode.languages.createDiagnosticCollection('CircuitPython');
    context.subscriptions.push(busChannel, problems,
        vscode.window.registerTerminalLinkProvider(new TracebackLinks()));
    updateStatus();

    context.subscriptions.push(
        vscode.commands.registerCommand('cpDesktopLab.selectBoard', pickBoard),
        vscode.commands.registerCommand('cpDesktopLab.showBusTrace', () => busChannel.show()),
        vscode.commands.registerCommand('cpDesktopLab.installLibrary', installLibrary),
        vscode.commands.registerCommand('cpDesktopLab.installFromCode', installFromCode),
        vscode.commands.registerCommand('cpDesktopLab.runFile', runFile),
        vscode.debug.registerDebugConfigurationProvider('cpdesktoplab', new Provider()),
        vscode.debug.registerDebugConfigurationProvider('cpdesktoplab', new DynamicProvider(),
            vscode.DebugConfigurationProviderTriggerKind.Dynamic),
        vscode.debug.registerDebugAdapterDescriptorFactory('cpdesktoplab', new Factory()),
        vscode.debug.registerDebugAdapterTrackerFactory('cpdesktoplab', new TrackerFactory()),
        vscode.debug.onDidTerminateDebugSession((session) => {
            return session.type === 'cpdesktoplab' ? reconnectLater(session) : undefined;
        }),
        vscode.window.onDidCloseTerminal((terminal) => {
            if (terminal === running) {
                running = null;
                runningConfig = null;
                runningToken = null;
                stopTrace();
            }
        }));
}

function deactivate() {}

module.exports = { activate, deactivate };
