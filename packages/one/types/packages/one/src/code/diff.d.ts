import type { DiffHunk, DiffOptions } from "./types.js";
export declare function diffFiles(oldContent: string, newContent: string, options?: DiffOptions): DiffHunk[];
export declare function parseUnifiedDiff(patch: string, options?: Pick<DiffOptions, 'intraline'>): DiffHunk[];
