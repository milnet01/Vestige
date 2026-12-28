// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/**
 * One short-lived TCP call to the Cursor extension: a request with a fresh
 * nonce and a proof of the token, one reply line, which is trusted only when
 * it carries the extension's proof for that nonce.
 */
import * as net from 'net';
import { randomBytes, randomUUID } from 'crypto';

import { proofIsValid, requestAuth } from './auth.js';

export interface BridgeEndpoint {
  host: string;
  port: number;
  timeoutMs: number;
  /** Reads the current secret; throws when it cannot. */
  readToken: () => string;
}

/**
 * Send a single NDJSON command to the extension and resolve with the
 * parsed response. Rejects on connection failure, malformed or
 * unauthenticated response, or timeout — caller turns that into an MCP error.
 */
export function callBridge(ep: BridgeEndpoint, command: string, args: Record<string, unknown>): Promise<unknown> {
  return new Promise((resolve, reject) => {
    const id = randomUUID();
    const nonce = randomBytes(16).toString('hex');
    let token: string;
    try {
      token = ep.readToken();
    } catch (e) {
      reject(e);
      return;
    }
    const socket = new net.Socket();
    let buffer = '';
    let settled = false;

    const timer = setTimeout(() => {
      if (!settled) {
        settled = true;
        socket.destroy();
        // The request was sent: the editor may be waiting on a dialog and
        // still carry it out, so this is not a failure to report as one.
        reject(new Error(`cursor-bridge: no answer to '${command}' within ${ep.timeoutMs}ms; `
          + 'the outcome is unknown, the editor may still complete it'));
      }
    }, ep.timeoutMs);

    socket.connect(ep.port, ep.host, () => {
      socket.write(JSON.stringify({ id, nonce, auth: requestAuth(token, nonce), command, args }) + '\n');
    });

    socket.on('data', (chunk) => {
      buffer += chunk.toString('utf8');
      const idx = buffer.indexOf('\n');
      if (idx < 0) {
        return;
      }
      const line = buffer.substring(0, idx);
      if (settled) {
        return;
      }
      settled = true;
      clearTimeout(timer);
      socket.end();

      let resp: any;
      try {
        resp = JSON.parse(line);
      } catch (e) {
        reject(new Error('cursor-bridge: malformed response'));
        return;
      }
      // Whatever else is in the reply is not read until the sender has shown
      // it holds the secret; a program that only holds the port cannot.
      if (resp === null || typeof resp !== 'object' || !proofIsValid(resp.proof, token, nonce)) {
        reject(new Error('cursor-bridge: the program answering on the bridge port did not prove it is the extension; ignoring its reply'));
        return;
      }
      if (resp.ok) {
        resolve(resp.result);
      } else {
        reject(new Error(resp.error || 'cursor-bridge: unknown error'));
      }
    });

    // The bridge went away before answering (Cursor closed, extension
    // reloaded): say so now instead of waiting for the timeout.
    socket.on('close', () => {
      if (settled) {
        return;
      }
      settled = true;
      clearTimeout(timer);
      reject(new Error(`cursor-bridge: connection closed before a response to '${command}'`));
    });

    socket.on('error', (err) => {
      if (settled) {
        return;
      }
      settled = true;
      clearTimeout(timer);
      // Friendly hint for the most common failure — the extension isn't running.
      const hint = (err as any)?.code === 'ECONNREFUSED'
        ? ' (is the Vestige Cursor Bridge extension installed and Cursor running?)'
        : '';
      reject(new Error(`cursor-bridge: ${err.message}${hint}`));
    });
  });
}
