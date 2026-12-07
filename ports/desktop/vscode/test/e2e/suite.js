// Runs inside VS Code (--extensionTestsPath): a breakpoint, a variable, a reconnect after a saved
// file reloads the program, and no reconnect after Stop.
const vscode = require('vscode');
const assert = require('assert');
const fs = require('fs');
const path = require('path');

const program = process.env.CP_E2E_PROGRAM;
const drive = process.env.CP_E2E_DRIVE;
const port = 5799;

const events = [];          // [sessionId, event name, body] from every circuitpython session
vscode.debug.registerDebugAdapterTrackerFactory('cpdesktoplab', {
    createDebugAdapterTracker: (session) => ({
        onDidSendMessage: (m) => {
            if (m.type === 'event') {
                events.push([session.id, m.event, m.body]);
            }
        },
    }),
});

function sleep(ms) {
    return new Promise((r) => setTimeout(r, ms));
}

async function until(what, test, timeoutMs) {
    const end = Date.now() + timeoutMs;
    for (;;) {
        const value = test();
        if (value) {
            return value;
        }
        if (Date.now() > end) {
            throw new Error('timed out waiting for ' + what);
        }
        await sleep(100);
    }
}

function stoppedIn(sessionId) {
    return events.find((e) => e[0] === sessionId && e[1] === 'stopped');
}

async function topFrame(session, threadId) {
    const trace = await session.customRequest('stackTrace', { threadId, startFrame: 0, levels: 1 });
    return trace.stackFrames[0];
}

async function run() {
    const folder = vscode.workspace.workspaceFolders[0];
    const uri = vscode.Uri.file(path.join(drive, 'code.py'));
    vscode.debug.addBreakpoints([new vscode.SourceBreakpoint(new vscode.Location(uri, new vscode.Position(1, 0)))]);
    const config = {
        type: 'cpdesktoplab', request: 'launch', name: 'e2e',
        program, drive, port, board: 'virtual',
    };

    // A breakpoint and a variable.
    assert.ok(await vscode.debug.startDebugging(folder, config), 'startDebugging');
    const first = await until('a session', () => vscode.debug.activeDebugSession, 30000);
    const stop1 = await until('the breakpoint', () => stoppedIn(first.id), 30000);
    const frame = await topFrame(first, stop1[2].threadId);
    assert.strictEqual(frame.line, 2, 'stopped on line 2');
    const x = await first.customRequest('evaluate', { expression: 'x', frameId: frame.id, context: 'watch' });
    assert.strictEqual(x.result, '41');

    // code.py ends, a file is saved: the program reloads and the extension connects again by
    // itself and stops at the breakpoint again.
    await first.customRequest('continue', { threadId: stop1[2].threadId });
    await until('the session to end', () => events.find((e) => e[0] === first.id && e[1] === 'terminated'), 30000);
    fs.writeFileSync(path.join(drive, 'code.py'), 'x = 41\nx += 1\nprint("e2e again", x)\n');
    const second = await until('a new session', () => {
        const s = vscode.debug.activeDebugSession;
        return s && s.id !== first.id ? s : undefined;
    }, 60000);
    const stop2 = await until('the breakpoint again', () => stoppedIn(second.id), 30000);
    assert.strictEqual((await topFrame(second, stop2[2].threadId)).line, 2, 'stopped on line 2 again');

    // Stop: no new session follows.
    await vscode.debug.stopDebugging(second);
    await until('the session to end', () => vscode.debug.activeDebugSession === undefined, 15000);
    await sleep(4000);
    assert.strictEqual(vscode.debug.activeDebugSession, undefined, 'no reconnect after Stop');

    // The board command is there.
    const commands = await vscode.commands.getCommands(true);
    assert.ok(commands.includes('cpDesktopLab.selectBoard'), 'cpDesktopLab.selectBoard registered');

    // An exception that ends code.py: the Problems panel shows it on its line.
    vscode.debug.removeBreakpoints(vscode.debug.breakpoints);
    fs.writeFileSync(path.join(drive, 'code.py'), 'def boom():\n    return 1 / 0\nboom()\n');
    const pending = until('a session', () => vscode.debug.activeDebugSession, 30000);
    await vscode.debug.startDebugging(folder, config);
    const raising = await pending;
    // The uncaught-exception filter (on by default) stops where it is raised; then it ends code.py.
    const stop3 = await until('the uncaught exception', () => stoppedIn(raising.id), 30000);
    assert.strictEqual((await topFrame(raising, stop3[2].threadId)).line, 2, 'stopped where it was raised');
    await raising.customRequest('continue', { threadId: stop3[2].threadId });
    const problem = await until('the exception in Problems', () => {
        const list = vscode.languages.getDiagnostics(uri);
        return list.length > 0 ? list[0] : undefined;
    }, 30000);
    assert.strictEqual(problem.range.start.line, 1);
    assert.match(problem.message, /ZeroDivisionError/);

    // Run this file: the editor's file in place of code.py, the workspace's launch giving the rest.
    fs.mkdirSync(path.join(drive, 'games'), { recursive: true });
    fs.mkdirSync(path.join(drive, '.vscode'), { recursive: true });
    fs.writeFileSync(path.join(drive, '.vscode', 'launch.json'), JSON.stringify({ configurations: [config] }));
    // Read by VS Code a moment later; before that a launch has no board and asks for one.
    await until('the launch configuration', () => (vscode.workspace.getConfiguration('launch', folder.uri).get('configurations') || []).length > 0, 15000);
    const snake = vscode.Uri.file(path.join(drive, 'games', 'snake.py'));
    fs.writeFileSync(snake.fsPath, 'print("e2e snake")\n');
    await vscode.window.showTextDocument(snake);
    await vscode.commands.executeCommand('cpDesktopLab.runFile');
    const running = await until('a session of the file', () => {
        const s = vscode.debug.activeDebugSession;
        return s && s.configuration.code === 'games/snake.py' ? s : undefined;
    }, 30000);
    await until('the file to end', () => events.find((e) => e[0] === running.id && e[1] === 'terminated'), 30000);
    // code.py still raises ZeroDivisionError: had it run, Problems would have it again.
    assert.strictEqual(vscode.languages.getDiagnostics(uri).length, 0, 'the file ran, not code.py');

    for (const terminal of vscode.window.terminals) {
        terminal.dispose();
    }
    await sleep(1000);
    let checks = 9;

    // A launch with no program finds the one in the setting; a conditional breakpoint stops once,
    // at i == 3, and a logpoint prints without stopping.
    fs.writeFileSync(path.join(drive, 'code.py'), 'total = 0\nfor i in range(5):\n    total += i\nprint("done", total)\n');
    vscode.debug.removeBreakpoints(vscode.debug.breakpoints);
    const at = (line) => new vscode.Location(uri, new vscode.Position(line, 0));
    vscode.debug.addBreakpoints([
        new vscode.SourceBreakpoint(at(2), true, 'i == 3'),
        new vscode.SourceBreakpoint(at(3), true, undefined, undefined, 'total is {total}'),
    ]);
    await vscode.workspace.getConfiguration('cpDesktopLab').update('program', program, vscode.ConfigurationTarget.Global);
    const bare = Object.assign({}, config, { name: 'e2e no program' });
    delete bare.program;
    assert.ok(await vscode.debug.startDebugging(folder, bare), 'start without a program');
    const cond = await until('a session without a program', () => {
        const s = vscode.debug.activeDebugSession;
        return s && s.name === 'e2e no program' ? s : undefined;
    }, 30000);
    const stop4 = await until('the conditional breakpoint', () => stoppedIn(cond.id), 30000);
    const f4 = await topFrame(cond, stop4[2].threadId);
    assert.strictEqual(f4.line, 3, 'stopped on the conditional line');
    const iv = await cond.customRequest('evaluate', { expression: 'i', frameId: f4.id, context: 'watch' });
    assert.strictEqual(iv.result, '3', 'stopped when i == 3');
    await cond.customRequest('continue', { threadId: stop4[2].threadId });
    await until('the run to end', () => events.find((e) => e[0] === cond.id && e[1] === 'terminated'), 30000);
    const stops = events.filter((e) => e[0] === cond.id && e[1] === 'stopped').length;
    assert.strictEqual(stops, 1, 'one stop: the logpoint does not stop');
    const said = events.filter((e) => e[0] === cond.id && e[1] === 'output').map((e) => e[2].output).join('');
    assert.match(said, /total is 10/, 'the logpoint printed');
    vscode.debug.removeBreakpoints(vscode.debug.breakpoints);
    checks += 3;

    // The libraries code.py imports, from PyPI into lib/ (skipped offline: CP_E2E_OFFLINE=1).
    if (process.env.CP_E2E_OFFLINE !== '1') {
        fs.writeFileSync(path.join(drive, 'code.py'), 'import board\nimport adafruit_pcf8523.pcf8523\n');
        await vscode.commands.executeCommand('cpDesktopLab.installFromCode');
        for (const name of ['adafruit_pcf8523', 'adafruit_register', 'adafruit_bus_device']) {
            assert.ok(fs.existsSync(path.join(drive, 'lib', name)), name + ' in lib/');
        }
        checks += 1;
    }

    // With an MCP2221 plugged in (CP_E2E_MCP2221=1): its I2C scan reaches the bus panel's file.
    if (process.env.CP_E2E_MCP2221 === '1') {
        vscode.debug.removeBreakpoints(vscode.debug.breakpoints);
        fs.writeFileSync(path.join(drive, 'code.py'),
            'import board, busio\ni2c = busio.I2C(board.SCL, board.SDA)\nwhile not i2c.try_lock():\n    pass\nprint("scan", i2c.scan())\n');
        const trace = path.join(require('os').tmpdir(), 'circuitpython-bus-' + port + '.txt');
        assert.ok(await vscode.debug.startDebugging(folder, Object.assign({}, config, { board: 'mcp2221' })), 'start on mcp2221');
        const text = await until('the scan in the bus trace', () => {
            const t = fs.existsSync(trace) ? fs.readFileSync(trace, 'utf8') : '';
            return t.split('\n').filter((l) => l.includes(' probe')).length >= 100 ? t : undefined;
        }, 30000);
        assert.match(text, /I2C 0x08 probe/);
        checks += 1;
        for (const terminal of vscode.window.terminals) {
            terminal.dispose();
        }
        await sleep(1000);
    }
    console.log('e2e: ' + checks + ' checks passed');
}

module.exports = { run };
