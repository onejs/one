export type SheetInsetValue = number | string;
export type SheetInsetSide = 'top' | 'right' | 'bottom' | 'left';
export type SheetInset = SheetInsetValue | (Partial<Record<SheetInsetSide, SheetInsetValue>> & {
    keyboard?: SheetInsetValue;
});
type SheetInsets = Record<SheetInsetSide | 'keyboard', number>;
export declare const SHEET_INSET_SIDES: readonly ['top', 'right', 'bottom', 'left'];
export declare const SHEET_INSET_CSS: string;
export declare function sheetInsetStyle(inset: SheetInset | undefined): Record<string, string> | undefined;
export declare function readSheetInsets(viewport: HTMLElement): SheetInsets;
export {};
