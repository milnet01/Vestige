// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/**
 * The MCP server over its own stdio, without the extension (3D_E-1267).
 * Run: npm test.
 */
import { test } from 'node:test';
import * as assert from 'node:assert/strict';
import { spawn } from 'child_process';
import * as path from 'path';
import * as readline from 'readline';
import { fileURLToPath } from 'url';

const SERVER = path.join(path.dirname(fileURLToPath(import.meta.url)), 'index.js');

test('an unknown tool name is answered with a protocol error', { timeout: 10000 }, async () => {
  const child = spawn(process.execPath, [SERVER], { stdio: ['pipe', 'pipe', 'inherit'] });
  const send = (message: object) => child.stdin.write(JSON.stringify({ jsonrpc: '2.0', ...message }) + '\n');
  try {
    send({ id: 1, method: 'initialize',
      params: { protocolVersion: '2025-06-18', capabilities: {}, clientInfo: { name: 'test', version: '0' } } });
    for await (const line of readline.createInterface({ input: child.stdout })) {
      const reply = JSON.parse(line);
      if (reply.id === 1) {
        send({ method: 'notifications/initialized' });
        send({ id: 2, method: 'tools/call', params: { name: 'ide_nope', arguments: {} } });
      } else if (reply.id === 2) {
        assert.equal(reply.error?.code, -32602);
        assert.match(reply.error.message, /unknown tool: ide_nope/);
        return;
      }
    }
    assert.fail('the server closed before answering');
  } finally {
    child.kill();
  }
});
