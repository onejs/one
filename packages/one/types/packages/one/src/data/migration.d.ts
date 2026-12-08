import type { DataSchema } from "./schema.js";
type Scalar = string | number | bigint | Uint8Array | null;
type Row = Record<string, unknown>;
type Awaitable<T> = T | PromiseLike<T>;
type Driver = {
    exec(sql: string, params?: Scalar[]): Awaitable<unknown>;
    query(sql: string, params?: Scalar[]): Awaitable<readonly Row[]>;
};
type PreparedDatabase = {
    exec(sql: string): unknown;
    prepare(sql: string): {
        all(...params: Scalar[]): readonly Row[];
        run(...params: Scalar[]): unknown;
    };
};
type DurableStorage = {
    sql: {
        exec(sql: string, ...params: Scalar[]): {
            toArray(): Row[];
        };
    };
    transactionSync<T>(work: () => T): T;
    sync(): Promise<void>;
};
type Database = Driver | PreparedDatabase | DurableStorage;
export type ApplicationMigration = {
    name: string;
    sql: string;
    replaces?: readonly string[];
    migrate?: (driver: Driver) => Awaitable<void>;
};
type Seed = Record<string, readonly Row[]> | ((driver: Driver) => Awaitable<void>);
export declare function migrate(db: Database, { migrations, seed, tableName, }: {
    migrations: readonly ApplicationMigration[];
    seed?: Seed;
    tableName?: string;
}): Promise<void>;
export declare function applyMigrations(driver: Driver, migrations: readonly ApplicationMigration[], options: {
    tableName: string;
    validate?: (driver: Driver) => Awaitable<void>;
}): Promise<void>;
export declare function convergeInTransaction(db: Driver, schema: DataSchema): void;
export declare function converge(db: Database, schema: DataSchema): Promise<void>;
export {};
