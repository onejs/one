export { diffFiles, parseUnifiedDiff } from "./diff.js";
export { createScannerHighlighter as createCodeHighlighter, scanCodeLines as tokenizeCode, } from "./scanner.js";
export { DARK_CODE_THEME, LIGHT_CODE_THEME, inferLanguageFromPath, resolveCodeTheme, } from "./themes.js";
export type { CodeHighlighter, CodeLine, CodeScope, CodeTheme, CodeThemeMode, CodeToken, DiffFile, DiffHunk, DiffLine, DiffOptions, DiffSpan, HighlightedScope, } from "./types.js";
