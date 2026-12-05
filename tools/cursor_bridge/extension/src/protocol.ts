// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/**
 * The bridge's wire framing, kept apart from the VS Code API so it can be
 * tested under plain Node. One NDJSON request per line, each carrying the
 * secret the extension wrote to its token file (tokenFilePath), so a web
 * page that reaches the loopback port cannot drive the editor. A line that
 * is not a request with that secret closes the connection.
 */
import { timingSafeEqual } from 'crypto';
import * as os from 'os';
import * as path from 'path';

/** Where the extension writes the secret and the MCP server reads it.
 *  The same path is in mcp_server/src/index.ts. */
export function tokenFilePath(): string {
  return path.join(os.homedir(), '.config', 'vestige-cursor-bridge', 'token');
}

function tokenMatches(given: unknown, expected: string): boolean {
  if (typeof given !== 'string') {
    return false;
  }
  const a = Buffer.from(given, 'utf8');
  const b = Buffer.from(expected, 'utf8');
  return a.length === b.length && timingSafeEqual(a, b);
}

/** Longest request line a connection buffers. */
export const MAX_LINE_BYTES = 64 * 1024;

/** What a connection needs from its socket. */
export interface LineSink {
  write(text: string): void;
  destroy(): void;
}

/** A parsed request handed to the command dispatcher. */
export interface BridgeRequest {
  id: string;
  command: string;
  args: unknown;
}

/** Reads one connection's bytes and hands each request line to dispatch. */
export class LineConnection {
  private buffer = '';
  private closed = false;

  constructor(
    private readonly token: string,
    private readonly sink: LineSink,
    private readonly dispatch: (request: BridgeRequest) => void
  ) {}

  feed(chunk: string): void {
    if (this.closed) {
      return;
    }
    this.buffer += chunk;
    let idx: number;
    while (!this.closed && (idx = this.buffer.indexOf('\n')) >= 0) {
      const line = this.buffer.substring(0, idx).trim();
      this.buffer = this.buffer.substring(idx + 1);
      if (Buffer.byteLength(line, 'utf8') > MAX_LINE_BYTES) {
        this.refuse('request too long');
      } else if (line.length > 0) {
        this.handleLine(line);
      }
    }
    if (!this.closed && Buffer.byteLength(this.buffer, 'utf8') > MAX_LINE_BYTES) {
      this.refuse('request too long');
    }
  }

  private handleLine(line: string): void {
    let req: any;
    try {
      req = JSON.parse(line);
    } catch {
      this.refuse('not a bridge request');
      return;
    }
    if (req === null || typeof req !== 'object' || !tokenMatches(req.token, this.token)) {
      this.refuse('not authorised');
      return;
    }
    this.dispatch({ id: req.id ?? '', command: req.command ?? '', args: req.args ?? {} });
  }

  private refuse(error: string): void {
    this.sink.write(JSON.stringify({ id: null, ok: false, error }) + '\n');
    this.closed = true;
    this.buffer = '';
    this.sink.destroy();
  }
}
