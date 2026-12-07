// The connection to the program's debug adapter, as VS Code's inline debug adapter: it frames the
// messages itself, so it can put the launch's token into the launch request and refuse every
// request the adapter sends back (runInTerminal and the like). The adapter in CircuitPython sends
// none; something else listening on the port might.
const net = require('net');

const HEADER = 'Content-Length: ';
const MAX_BODY = 16 * 1024 * 1024;

class DapLink {
    // token: put into the launch request's arguments; null leaves the request as it is (attach).
    constructor(port, token, connect = net.connect) {
        this.listeners = [];
        this.buffer = Buffer.alloc(0);
        this.ended = false;
        this.terminated = false;
        this.token = token;
        this.socket = connect(port, '127.0.0.1');
        this.socket.on('data', (data) => this.receive(data));
        this.socket.on('error', (e) => this.end('CircuitPython debug port ' + port + ': ' + e.message));
        this.socket.on('close', () => this.end());
        this.onDidSendMessage = (listener) => {
            this.listeners.push(listener);
            return { dispose: () => { this.listeners = this.listeners.filter((l) => l !== listener); } };
        };
    }

    emit(message) {
        for (const listener of this.listeners.slice()) {
            listener(message);
        }
    }

    write(message) {
        if (!this.ended) {
            const body = Buffer.from(JSON.stringify(message), 'utf8');
            this.socket.write(HEADER + body.length + '\r\n\r\n');
            this.socket.write(body);
        }
    }

    // From VS Code to the adapter.
    handleMessage(message) {
        if (this.ended) {
            // VS Code waits for an answer to each request, disconnect too: answered here.
            if (message.type === 'request') {
                const stop = message.command === 'disconnect' || message.command === 'terminate';
                this.emit({
                    seq: 0, type: 'response', request_seq: message.seq, command: message.command, success: stop,
                    message: stop ? undefined : 'the program closed the debug connection',
                });
            }
            return;
        }
        if (message.type === 'request' && message.command === 'launch' && this.token) {
            message = Object.assign({}, message, { arguments: Object.assign({}, message.arguments, { token: this.token }) });
        }
        this.write(message);
    }

    receive(data) {
        this.buffer = Buffer.concat([this.buffer, data]);
        for (;;) {
            const head = this.buffer.indexOf('\r\n\r\n');
            if (head < 0) {
                if (this.buffer.length > 1024) {
                    this.end('CircuitPython debug port: not a debug adapter');
                }
                return;
            }
            const match = /^Content-Length: (\d+)$/i.exec(this.buffer.subarray(0, head).toString('latin1'));
            const length = match ? parseInt(match[1], 10) : -1;
            if (length < 0 || length > MAX_BODY) {
                this.end('CircuitPython debug port: not a debug adapter');
                return;
            }
            if (this.buffer.length < head + 4 + length) {
                return;
            }
            const body = this.buffer.subarray(head + 4, head + 4 + length).toString('utf8');
            this.buffer = this.buffer.subarray(head + 4 + length);
            let message;
            try {
                message = JSON.parse(body);
            } catch (e) {
                this.end('CircuitPython debug port: not a debug adapter');
                return;
            }
            this.fromAdapter(message);
        }
    }

    fromAdapter(message) {
        if (!message || typeof message !== 'object') {
            return;
        }
        if (message.type === 'request') {
            // A reverse request: none is expected, none is done.
            this.write({
                seq: 0, type: 'response', request_seq: message.seq, command: message.command,
                success: false, message: 'CP Desktop Lab does not take ' + message.command + ' from the debug adapter',
            });
            return;
        }
        if (message.type === 'event' && message.event === 'terminated') {
            this.terminated = true;
        }
        this.emit(message);
    }

    // The connection is over: VS Code is told once, with why when it was an error.
    end(why) {
        if (this.ended) {
            return;
        }
        this.ended = true;
        this.socket.destroy();
        if (why) {
            this.emit({ seq: 0, type: 'event', event: 'output', body: { category: 'stderr', output: why + '\n' } });
        }
        if (!this.terminated) {
            this.terminated = true;
            this.emit({ seq: 0, type: 'event', event: 'terminated', body: {} });
        }
    }

    dispose() {
        this.ended = true;
        this.socket.destroy();
    }
}

module.exports = { DapLink };
