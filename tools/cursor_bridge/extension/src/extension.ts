// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/**
 * Vestige Cursor Bridge — a VS Code extension that exposes tab-
 * management commands over a local TCP socket so an external tool
 * (e.g. Claude Code, via the companion MCP server) can drive Cursor's
 * editor state: open a file, close unrelated tabs, list open tabs,
 * focus a tab, reveal in the sidebar.
 *
 * Wire protocol: one JSON message per connection, NDJSON (newline-
 * delimited). Each request is `{ id: string, nonce: string, auth: string,
 * command: string, args: any }` and each response is `{ id: string,
 * ok: boolean, result?: any, error?: string, proof: string }`. The socket is accepted on `127.0.0.1:PORT` only —
 * no remote exposure by design — and each request must prove it holds the
 * secret this window writes to the token file, and each reply proves the
 * same back (protocol.ts).
 */
import { randomBytes } from 'crypto';
import * as fs from 'fs';
import * as net from 'net';
import * as path from 'path';
import * as vscode from 'vscode';

import { listenWithRetry } from './listen';
import { BridgeRequest, LineConnection, Reply, tokenFilePath } from './protocol';

const PORT = 39801;
/** How often a window without the port tries for it again. */
const RETRY_MS = 5000;

type CommandHandler = (args: any) => Promise<any>;

/**
 * Get the absolute filesystem path of a tab, or undefined for non-
 * file-backed tabs (walkthroughs, settings editor, diff editors).
 */
function tabPath(tab: vscode.Tab): string | undefined {
  const input = tab.input as { uri?: vscode.Uri } | undefined;
  if (!input || !input.uri) {
    return undefined;
  }
  if (input.uri.scheme !== 'file') {
    return undefined;
  }
  return input.uri.fsPath;
}

/**
 * The form two spellings of one file compare equal in. Windows paths ignore
 * case and accept either slash, and Uri.fsPath lowercases the drive letter,
 * so a caller's C:\ spelling must match it.
 */
function pathKey(p: string): string {
  return process.platform === 'win32' ? path.win32.normalize(p).toLowerCase() : p;
}

/**
 * The editor group that already shows `file`, preferring the active
 * group, or undefined if no group does. showTextDocument with no
 * viewColumn opens in the active group, so a file open only in another
 * group would get a second tab there instead of being focused.
 */
function groupShowing(file: string): vscode.ViewColumn | undefined {
  const active = vscode.window.tabGroups.activeTabGroup;
  const groups = [active, ...vscode.window.tabGroups.all.filter((g) => g !== active)];
  const wanted = pathKey(file);
  const holder = groups.find((g) => g.tabs.some((t) => {
    const p = tabPath(t);
    return p !== undefined && pathKey(p) === wanted;
  }));
  return holder?.viewColumn;
}

/** Show `path` in the group that already holds it, else the active group. */
async function showFile(path: string): Promise<void> {
  const doc = await vscode.workspace.openTextDocument(path);
  await vscode.window.showTextDocument(doc, { preview: false, viewColumn: groupShowing(path) });
}

/** Every file-backed tab whose pathKey is not in `keep`. Non-file tabs are
 *  left alone. */
function tabsOutside(keep: Set<string>): vscode.Tab[] {
  return vscode.window.tabGroups.all.flatMap((group) => group.tabs.filter((tab) => {
    const p = tabPath(tab);
    return p !== undefined && !keep.has(pathKey(p));
  }));
}

export const commands: Record<string, CommandHandler> = {
  /** Open or focus a file in a new/existing tab. */
  async ide_open_file(args: { path: string }) {
    if (!args?.path || typeof args.path !== 'string') {
      throw new Error('path required');
    }
    await showFile(args.path);
    return { path: args.path };
  },

  /** Focus an already-open tab. Fails if the file is not open. */
  async ide_focus(args: { path: string }) {
    if (!args?.path || typeof args.path !== 'string') {
      throw new Error('path required');
    }
    if (groupShowing(args.path) === undefined) {
      throw new Error(`file not currently open: ${args.path}`);
    }
    await showFile(args.path);
    return { path: args.path };
  },

  /**
   * Close every file-backed tab whose path is not in `keep`. `keep` must
   * be given, as an array of strings: a missing one would otherwise mean
   * "keep nothing" and close every tab. An empty array is that request,
   * made on purpose.
   */
  async ide_close_others(args: { keep: string[] }) {
    if (!Array.isArray(args?.keep) || !args.keep.every((p) => typeof p === 'string')) {
      throw new Error('keep required: an array of absolute paths');
    }
    const keep = new Set(args.keep.map(pathKey));
    const toClose = tabsOutside(keep);
    // close() answers false when a tab stayed open, as when the user cancels
    // the save prompt, so count what is really left.
    if (toClose.length > 0 && !(await vscode.window.tabGroups.close(toClose))) {
      const stillOpen = tabsOutside(keep).length;
      return { closed: toClose.length - stillOpen, stillOpen };
    }
    return { closed: toClose.length };
  },

  /** Synonym for ide_close_others — some callers find it more readable. */
  async ide_close_all_except(args: { keep: string[] }) {
    return commands.ide_close_others(args);
  },

  /** List the absolute paths of every open file-backed tab. */
  async ide_get_open_tabs(_args: {}) {
    const paths: string[] = [];
    for (const group of vscode.window.tabGroups.all) {
      for (const tab of group.tabs) {
        const p = tabPath(tab);
        if (p) {
          paths.push(p);
        }
      }
    }
    return { paths };
  },

  /** Reveal a file in the sidebar explorer (scrolls to it, highlights it). */
  async ide_reveal_in_explorer(args: { path: string }) {
    if (!args?.path || typeof args.path !== 'string') {
      throw new Error('path required');
    }
    const uri = vscode.Uri.file(args.path);
    await vscode.commands.executeCommand('revealInExplorer', uri);
    return { path: args.path };
  },
};

/**
 * Runs one request. Each result names this window's workspace folders: with
 * several windows open only one holds the port, and this says which answered.
 */
export function dispatch(req: BridgeRequest, reply: Reply): void {
  const { id, command: cmd } = req;
  // Own keys only: a plain object also answers to inherited names such as
  // `toString`, which are not command handlers.
  const handler = Object.prototype.hasOwnProperty.call(commands, cmd) ? commands[cmd] : undefined;
  if (!handler) {
    reply({ id, ok: false, error: `unknown command: ${cmd}` });
    return;
  }

  handler(req.args).then(
    (result) => {
      const workspace = (vscode.workspace.workspaceFolders ?? []).map((f) => f.uri.fsPath);
      reply({ id, ok: true, result: { ...result, workspace } });
    },
    (err: any) => reply({ id, ok: false, error: err?.message ?? String(err) })
  );
}

/** Writes a fresh secret readable by this user only. Called once this
 *  window holds the port, so a second window does not replace it. */
function writeToken(token: string): void {
  const file = tokenFilePath();
  fs.mkdirSync(path.dirname(file), { recursive: true, mode: 0o700 });
  fs.writeFileSync(file, token, { mode: 0o600 });
  fs.chmodSync(file, 0o600);
}

let server: net.Server | undefined;
/** True only while this window's server holds the port. */
let listening = false;
let stopRetrying: (() => void) | undefined;

/** The editor passes only `context`; a test passes its own port and pace. */
export function activate(context: vscode.ExtensionContext, port = PORT, retryMs = RETRY_MS): void {
  const token = randomBytes(32).toString('hex');
  server = net.createServer((socket) => {
    const conn = new LineConnection(token, socket, (req, reply) => dispatch(req, reply));
    socket.on('data', (chunk) => conn.feed(chunk.toString('utf8')));
    socket.on('error', () => {
      // Client disconnects mid-request are fine — drop silently.
    });
  });

  server.on('close', () => {
    listening = false;
  });

  stopRetrying = listenWithRetry(server, port, retryMs, {
    listening: () => {
      writeToken(token);
      listening = true;
      console.log(`[vestige-cursor-bridge] listening on 127.0.0.1:${port}`);
    },
    busy: () => {
      vscode.window.showWarningMessage(
        `Vestige Cursor Bridge: port ${port} in use — another Cursor window is probably answering commands. This window takes over when the port is free.`
      );
    },
    error: (err) => console.error('[vestige-cursor-bridge] server error', err),
  });

  const statusCmd = vscode.commands.registerCommand('vestigeCursorBridge.status', () => {
    vscode.window.showInformationMessage(
      listening
        ? `Vestige Cursor Bridge listening on 127.0.0.1:${port}. Use the MCP server to drive it.`
        : `Vestige Cursor Bridge is not listening in this window: port ${port} is unavailable, most likely held by another Cursor window's bridge.`
    );
  });
  context.subscriptions.push(statusCmd);
}

export function deactivate(): void {
  stopRetrying?.();
  stopRetrying = undefined;
  if (server) {
    server.close();
    server = undefined;
  }
  listening = false;
}
