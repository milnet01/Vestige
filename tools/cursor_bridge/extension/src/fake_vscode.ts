// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/**
 * A stand-in for the `vscode` module, which only exists inside the editor, so
 * extension.ts can run under plain Node. Import this before the extension.
 */

export interface FakeTab {
  input: { uri: { scheme: string; fsPath: string } };
}

export const tab = (fsPath: string): FakeTab => ({ input: { uri: { scheme: 'file', fsPath } } });

export const editor = {
  groups: [] as { viewColumn: number; tabs: FakeTab[] }[],
  /** What the next close reports; false leaves the tabs in `stuck` open. */
  closeSucceeds: true,
  stuck: new Set<FakeTab>(),
  shown: [] as (number | undefined)[],
  revealed: [] as unknown[],
  folders: undefined as { uri: { fsPath: string } }[] | undefined,
  warnings: [] as string[],
};

export function reset(...tabs: FakeTab[][]): void {
  editor.groups = tabs.map((t, i) => ({ viewColumn: i + 1, tabs: t }));
  editor.closeSucceeds = true;
  editor.stuck = new Set();
  editor.shown = [];
  editor.revealed = [];
  editor.folders = undefined;
  editor.warnings = [];
}

export const openPaths = (): string[] =>
  editor.groups.flatMap((g) => g.tabs.map((t) => t.input.uri.fsPath));

const fake = {
  window: {
    showWarningMessage(message: string) { editor.warnings.push(message); },
    showInformationMessage() {},
    tabGroups: {
      get all() { return editor.groups; },
      get activeTabGroup() { return editor.groups[0]; },
      async close(tabs: FakeTab[]) {
        for (const g of editor.groups) {
          g.tabs = g.tabs.filter((t) => !tabs.includes(t) || editor.stuck.has(t));
        }
        return editor.closeSucceeds;
      },
    },
    async showTextDocument(_doc: unknown, options: { viewColumn?: number }) {
      editor.shown.push(options.viewColumn);
    },
  },
  workspace: {
    get workspaceFolders() { return editor.folders; },
    async openTextDocument(p: string) { return { path: p }; },
  },
  commands: {
    registerCommand: () => ({ dispose() {} }),
    async executeCommand(...args: unknown[]) { editor.revealed.push(args); },
  },
  Uri: { file: (p: string) => ({ scheme: 'file', fsPath: p }) },
};

const Module = require('module');
const load = Module._load;
Module._load = function (request: string, ...rest: unknown[]) {
  return request === 'vscode' ? fake : load.call(this, request, ...rest);
};
