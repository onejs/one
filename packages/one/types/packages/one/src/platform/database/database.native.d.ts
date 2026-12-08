import type { SQLiteArguments as Arguments, SQLiteBindings as Bindings, SQLiteDatabase, SQLiteRow as Row, SQLiteStatement, SQLiteValue as Value } from "./databaseContract.js";
export declare class Database implements SQLiteDatabase {
    private readonly native;
    private transactionDepth;
    private readonly queries;
    constructor(path?: string);
    static openAsync(path?: string): Promise<AsyncDatabase>;
    exec(sql: string): void;
    close(): void;
    prepare(sql: string): SQLiteStatement;
    query(sql: string): SQLiteStatement;
    transaction<T extends unknown[], R>(fn: (...args: T) => R): (...args: T) => R;
}
declare class AsyncDatabase {
    private readonly native;
    private constructor();
    static open(path: string): Promise<AsyncDatabase>;
    exec(sql: string): Promise<void>;
    close(): Promise<void>;
    prepare(sql: string): Promise<{
        all: (...args: Arguments) => Promise<Row[]>;
        get: (...args: Arguments) => Promise<Row | null>;
        values: (...args: Arguments) => Promise<Value[][]>;
        iterateValues: (...args: Arguments) => AsyncGenerator<Value[], void, unknown>;
        run: (...args: Arguments) => Promise<{
            changes: number;
            lastInsertRowid: number;
        }>;
        runBatch: (batch: readonly Bindings[]) => Promise<void>;
        finalize: () => Promise<void>;
    }>;
}
export {};
