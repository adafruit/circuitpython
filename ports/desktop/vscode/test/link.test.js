// node --test test/link.test.js: the connection to the debug adapter against a pretend adapter.
const test = require('node:test');
const assert = require('node:assert');
const net = require('net');
const { DapLink, proof } = require('../link');

function frame(message) {
    const body = Buffer.from(JSON.stringify(message));
    return Buffer.concat([Buffer.from('Content-Length: ' + body.length + '\r\n\r\n'), body]);
}

// A pretend adapter: what it received, parsed, and its socket to answer on.
async function adapter() {
    const got = [];
    let socket = null;
    let buffer = Buffer.alloc(0);
    const server = net.createServer();
    const connected = new Promise((resolve) => {
        server.once('connection', (s) => { socket = s; resolve(s); });
    });
    server.on('connection', (s) => s.on('data', (d) => {
        buffer = Buffer.concat([buffer, d]);
        for (;;) {
            const head = buffer.indexOf('\r\n\r\n');
            if (head < 0) {
                return;
            }
            const length = parseInt(buffer.subarray(16, head).toString(), 10);
            if (buffer.length < head + 4 + length) {
                return;
            }
            got.push(JSON.parse(buffer.subarray(head + 4, head + 4 + length).toString()));
            buffer = buffer.subarray(head + 4 + length);
        }
    }));
    server.listen(0, '127.0.0.1');
    await new Promise((r) => server.once('listening', r));
    return { server, got, connected, port: server.address().port, socket: () => socket };
}

async function until(test) {
    for (let i = 0; i < 100; i++) {
        if (test()) {
            return;
        }
        await new Promise((r) => setTimeout(r, 20));
    }
    throw new Error('timed out');
}

test('launch and attach carry a proof of the token for the nonce of the adapter, never the token', async () => {
    const a = await adapter();
    const link = new DapLink(a.port, 'secret');
    const seen = [];
    link.onDidSendMessage((m) => seen.push(m));
    const s = await a.connected;
    link.handleMessage({ seq: 1, type: 'request', command: 'initialize', arguments: { adapterID: 'x' } });
    s.write(frame({ seq: 1, type: 'response', request_seq: 1, command: 'initialize', success: true, body: { circuitpythonNonce: 'n1' } }));
    await until(() => seen.length === 1);
    link.handleMessage({ seq: 2, type: 'request', command: 'launch', arguments: { drive: '/w', token: 'other' } });
    link.handleMessage({ seq: 3, type: 'request', command: 'attach', arguments: { token: 'typed' } });
    link.handleMessage({ seq: 4, type: 'request', command: 'threads' });
    await until(() => a.got.length === 4);
    assert.deepStrictEqual(a.got[0].arguments, { adapterID: 'x' });
    assert.deepStrictEqual(a.got[1].arguments, { drive: '/w', tokenProof: proof('n1', 'secret') });
    assert.deepStrictEqual(a.got[2].arguments, { tokenProof: proof('n1', 'typed') });
    assert.strictEqual(proof('n1', 'secret'), require('crypto').createHash('sha256').update('n1secret').digest('hex'));
    assert.ok(!JSON.stringify(a.got).includes('secret'), 'the token never goes over the connection');
    link.dispose();
    a.server.close();
});

test('an adapter that gives no nonce gets no token: the launch fails here', async () => {
    const a = await adapter();
    const link = new DapLink(a.port, 'secret');
    const seen = [];
    link.onDidSendMessage((m) => seen.push(m));
    const s = await a.connected;
    link.handleMessage({ seq: 1, type: 'request', command: 'initialize', arguments: {} });
    s.write(frame({ seq: 1, type: 'response', request_seq: 1, command: 'initialize', success: true, body: {} }));
    await until(() => seen.length === 1);
    link.handleMessage({ seq: 2, type: 'request', command: 'launch', arguments: {} });
    await until(() => seen.length === 2);
    assert.strictEqual(seen[1].success, false);
    assert.match(seen[1].message, /not the debug adapter of CP Desktop Lab/);
    await new Promise((r) => setTimeout(r, 100));
    assert.strictEqual(a.got.length, 1, 'only initialize went out');
    link.dispose();
    a.server.close();
});

test('responses and events reach VS Code; a reverse request is refused, never passed on', async () => {
    const a = await adapter();
    const link = new DapLink(a.port, null);
    const seen = [];
    link.onDidSendMessage((m) => seen.push(m));
    const s = await a.connected;
    s.write(frame({ seq: 1, type: 'request', command: 'runInTerminal', arguments: { args: ['calc'] } }));
    s.write(frame({ seq: 2, type: 'response', request_seq: 1, command: 'initialize', success: true }));
    s.write(frame({ seq: 3, type: 'event', event: 'stopped', body: {} }));
    await until(() => seen.length === 2 && a.got.length === 1);
    assert.deepStrictEqual(seen.map((m) => m.type), ['response', 'event']);
    assert.strictEqual(a.got[0].type, 'response');
    assert.strictEqual(a.got[0].request_seq, 1);
    assert.strictEqual(a.got[0].success, false);
    link.dispose();
    a.server.close();
});

test('something that is no debug adapter ends the session with a message', async () => {
    const a = await adapter();
    const link = new DapLink(a.port, null);
    const seen = [];
    link.onDidSendMessage((m) => seen.push(m));
    const s = await a.connected;
    s.write('HTTP/1.1 200 OK\r\nServer: x\r\n\r\nhello');
    await until(() => seen.some((m) => m.event === 'terminated'));
    assert.match(seen[0].body.output, /not a debug adapter/);
    assert.strictEqual(seen.filter((m) => m.event === 'terminated').length, 1);
    a.server.close();
});

test('the adapter hanging up ends the session once', async () => {
    const a = await adapter();
    const link = new DapLink(a.port, null);
    const seen = [];
    link.onDidSendMessage((m) => seen.push(m));
    const s = await a.connected;
    s.write(frame({ seq: 1, type: 'event', event: 'terminated', body: {} }));
    s.end();
    await new Promise((r) => setTimeout(r, 200));
    assert.strictEqual(seen.filter((m) => m.event === 'terminated').length, 1);
    a.server.close();
});

test('after the adapter hung up, disconnect is answered so VS Code does not wait', async () => {
    const a = await adapter();
    const link = new DapLink(a.port, null);
    const seen = [];
    link.onDidSendMessage((m) => seen.push(m));
    const s = await a.connected;
    s.end();
    await until(() => seen.some((m) => m.event === 'terminated'));
    link.handleMessage({ seq: 7, type: 'request', command: 'disconnect', arguments: {} });
    link.handleMessage({ seq: 8, type: 'request', command: 'scopes', arguments: {} });
    const answers = seen.filter((m) => m.type === 'response');
    assert.deepStrictEqual(answers.map((m) => [m.request_seq, m.success]), [[7, true], [8, false]]);
    a.server.close();
});
