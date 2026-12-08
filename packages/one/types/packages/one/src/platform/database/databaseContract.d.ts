export type SQLiteValue = string | number | bigint | Uint8Array | null;
export type SQLiteBindings = readonly SQLiteValue[] | Record<string, SQLiteValue>;
export type SQLiteArguments = (SQLiteValue | SQLiteBindings)[];
export type SQLiteRow = Record<string, SQLiteValue>;
export type SQLiteStatement = {
    all(...args: SQLiteArguments): SQLiteRow[];
    get(...args: SQLiteArguments): SQLiteRow | null;
    values(...args: SQLiteArguments): SQLiteValue[][];
    run(...args: SQLiteArguments): {
        changes: number;
        lastInsertRowid: number;
    };
    finalize(): void;
};
export type SQLiteDatabase = {
    exec(sql: string): void;
    close(): void;
    prepare(sql: string): SQLiteStatement;
    query(sql: string): SQLiteStatement;
    transaction<T extends unknown[], R>(fn: (...args: T) => R): (...args: T) => R;
};
