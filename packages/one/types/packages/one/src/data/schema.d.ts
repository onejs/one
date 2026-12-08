export type ColumnKind = 'string' | 'integer' | 'number' | 'boolean' | 'json' | 'timestamp';
type Value = string | number | boolean | null | readonly Value[] | {
    readonly [key: string]: Value;
};
type DeleteAction = 'cascade' | 'set null' | 'restrict';
export type Column = {
    kind: ColumnKind;
    name?: string;
    optional: boolean;
    default?: Value;
    unique?: true;
    references?: {
        table: string;
        column: string;
        onDelete?: DeleteAction;
    };
};
export declare class ColumnBuilder<T extends Value, Kind extends ColumnKind, Optional extends boolean = false> {
    readonly column: Column & {
        kind: Kind;
        optional: Optional;
        value?: T;
    };
    constructor(column: Column & {
        kind: Kind;
        optional: Optional;
        value?: T;
    });
    optional(): ColumnBuilder<T, Kind, true>;
    from(name: string): ColumnBuilder<T, Kind, Optional>;
    default(value: T | 'now'): ColumnBuilder<T, Kind, Optional>;
    unique(): ColumnBuilder<T, Kind, Optional>;
    references<const D extends TableInput, K extends keyof D['definition']['columns'] & string>(table: D, column: K, options?: {
        onDelete?: DeleteAction;
    }): ColumnBuilder<T, Kind, Optional>;
    references(table: string, column: string, options?: {
        onDelete?: DeleteAction;
    }): ColumnBuilder<T, Kind, Optional>;
}
export declare function string<T extends string = string>(): ColumnBuilder<T, "string", false>;
export declare function integer(): ColumnBuilder<number, "integer", false>;
export declare function number(): ColumnBuilder<number, "number", false>;
export declare function boolean(): ColumnBuilder<boolean, "boolean", false>;
export declare function json<T extends Value = Value>(): ColumnBuilder<T, "json", false>;
export declare function timestamp(): ColumnBuilder<number, "timestamp", false>;
type Columns = Record<string, Column>;
type Builders = Record<string, {
    readonly column: Column;
}>;
type ColumnName<C extends Columns> = keyof C & string;
type ResolvedColumns<B extends Builders> = {
    [K in keyof B]: B[K]['column'];
};
export type LocalPersistence = 'device' | 'memory';
export type LocalOptions<Persistence extends LocalPersistence = LocalPersistence> = {
    persistence?: Persistence;
};
export type Table<Name extends string = string, C extends Columns = Columns, Public extends boolean = boolean, Local extends LocalPersistence | false = LocalPersistence | false> = {
    name: Name;
    dbName?: string;
    columns: C;
    primaryKey: readonly string[];
    public: Public;
    readonly local: Local extends LocalPersistence ? Local : undefined;
    indexes: Readonly<Record<string, {
        columns: readonly string[];
        unique?: boolean;
        where?: string;
    }>>;
};
export declare class TableBuilder<Name extends string, C extends Columns, Public extends boolean = boolean, Local extends LocalPersistence | false = false> {
    readonly definition: Table<Name, C, Public, Local>;
    constructor(definition: Table<Name, C, Public, Local>);
    public(): TableBuilder<Name, C, true, false>;
    private(): TableBuilder<Name, C, false, false>;
    local(options?: {
        persistence?: 'device';
    }): TableBuilder<Name, C, false, 'device'>;
    local(options: {
        persistence: 'memory';
    }): TableBuilder<Name, C, false, 'memory'>;
    local<const Persistence extends LocalPersistence = 'device'>(options?: LocalOptions<Persistence>): TableBuilder<Name, C, false, Persistence>;
    from(dbName: string): TableBuilder<Name, C, Public, Local>;
    columns<const B extends Builders>(builders: B): TableBuilder<Name, ResolvedColumns<B>, Public, Local>;
    primaryKey(...columns: [ColumnName<C>, ...ColumnName<C>[]]): TableBuilder<Name, C, Public, Local>;
    index(name: string, columns: readonly [ColumnName<C>, ...ColumnName<C>[]], options?: {
        unique?: boolean;
        where?: string;
    }): TableBuilder<Name, C, Public, Local>;
}
export declare function table<const Name extends string>(name: Name): TableBuilder<Name, Record<never, never>, false, false>;
type TableInput = {
    readonly definition: Table;
};
type Cardinality = 'one' | 'many';
type Connection<PathTable extends string = string, Kind extends Cardinality = Cardinality> = {
    sourceField: readonly string[];
    destField: readonly string[];
    destSchema: PathTable;
    cardinality: Kind;
};
type Link<From extends Columns, Dest extends Table<Name, Columns>, Name extends string> = {
    sourceField: readonly [ColumnName<From>, ...ColumnName<From>[]];
    destField: readonly [ColumnName<Dest['columns']>, ...ColumnName<Dest['columns']>[]];
    destSchema: {
        readonly definition: Dest;
    };
};
type Connect<C extends Columns, Kind extends Cardinality> = <const D extends TableInput>(configuration: Link<C, D['definition'], D['definition']['name']> & {
    destSchema: D;
}) => readonly [Connection<D['definition']['name'], Kind>];
type Relationship<Name extends string = string> = {
    name: Name;
    relationships: Readonly<Record<string, readonly Connection[]>>;
};
export declare function relationships<const T extends TableInput, const R extends Readonly<Record<string, readonly Connection[]>>>(source: T, configure: (builders: {
    one: Connect<T['definition']['columns'], 'one'>;
    many: Connect<T['definition']['columns'], 'many'>;
}) => R): {
    name: T['definition']['name'];
    relationships: R;
};
export type DataSchema = {
    tables: Readonly<Record<string, Table>>;
    relationships: Readonly<Record<string, Relationship['relationships']>>;
};
export declare function createSchema<const T extends readonly TableInput[], const R extends readonly Relationship[] = readonly []>(options: {
    tables: T;
    relationships?: R;
}): {
    tables: {
        readonly [Entry in T[number]['definition'] as Entry['name']]: Entry;
    };
    relationships: {
        readonly [Entry in R[number] as Entry['name']]: Entry['relationships'];
    };
};
export {};
