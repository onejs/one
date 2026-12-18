import type { Link as WebLink, LinkProps as WebLinkProps, Redirect as WebRedirect } from "./Link.js";
import type { LoadingState as NavigationLoadingState, NavigationOptions, NavigationTarget } from "./navigation.js";
import type { NavigatorState } from "./navigationState.js";
import type { router as publicRouter, useNavigationContainerRef } from "./routeContext.js";
import type { SearchParamsUpdate, SearchValue } from "./searchParamsTypes.js";
import type { LoaderProps } from "../../../one-route-manifest/src/loaders.js";
type RelativePath = `./${string}` | `../${string}` | '..';
type ExternalPath = `${string}:${string}` | `//${string}`;
type Separator = '?' | '#';
type PathOnly<Path> = Path extends `${infer Base}${Separator}${string}` ? Base : Path;
type InputParam = NonNullable<Exclude<NavigationTarget, string>['params']>[string];
type DynamicKey<Part> = Part extends `[[${infer Name}]]` ? Name : Part extends `[${infer Name}]` ? Name : never;
type DynamicKeys<Path> = Path extends `${infer First}/${infer Rest}` ? DynamicKey<First> | DynamicKeys<Rest> : DynamicKey<Path>;
type OptionalKeys<Path> = Path extends `${infer First}/${infer Rest}` ? OptionalKeys<First> | OptionalKeys<Rest> : Path extends `[[${infer Name}]]` ? Name : never;
type KeyName<Key> = Key extends `...${infer Name}` ? Name : Key;
type ParamType<Key, Input extends boolean> = Key extends `...${string}` ? Input extends true ? readonly (string | number)[] : string[] : Input extends true ? string | number : string;
type Params<Path, Input extends boolean> = {
    [Key in Exclude<DynamicKeys<Path>, OptionalKeys<Path>> as KeyName<Key>]: ParamType<Key, Input>;
} & {
    [Key in OptionalKeys<Path> as KeyName<Key>]?: ParamType<Key, Input>;
};
export interface StandardSchemaV1<Input = unknown, Output = Input> {
    readonly '~standard': StandardSchemaV1.Props<Input, Output>;
}
export declare namespace StandardSchemaV1 {
    interface Props<Input = unknown, Output = Input> {
        readonly version: 1;
        readonly vendor: string;
        readonly validate: (input: unknown, options?: Options) => Result<Output> | Promise<Result<Output>>;
        readonly types?: Types<Input, Output> | undefined;
    }
    type Result<Output> = SuccessResult<Output> | FailureResult;
    interface Options {
        readonly libraryOptions?: Record<string, unknown> | undefined;
    }
    interface SuccessResult<Output> {
        readonly value: Output;
        readonly issues?: undefined;
    }
    interface FailureResult {
        readonly issues: readonly Issue[];
    }
    interface Issue {
        readonly message: string;
        readonly path?: readonly (PropertyKey | PathSegment)[] | undefined;
    }
    interface PathSegment {
        readonly key: PropertyKey;
    }
    interface Types<Input = unknown, Output = Input> {
        readonly input: Input;
        readonly output: Output;
    }
    type InferInput<Schema extends StandardSchemaV1> = NonNullable<Schema['~standard']['types']>['input'];
    type InferOutput<Schema extends StandardSchemaV1> = NonNullable<Schema['~standard']['types']>['output'];
}
export declare namespace OneRouter {
    interface __routes<T extends string = string> extends Record<string, unknown> {
    }
    type Declared<T extends string, Key extends string, Default> = __routes<T> extends Record<Key, infer Value> ? Value : Default;
    type Static = Declared<string, 'StaticRoutes', string>;
    type Dynamic<T extends string> = Declared<T, 'DynamicRoutes', string>;
    type DynamicRouteTemplate = Declared<string, 'DynamicRouteTemplate', string>;
    type RelativePathString = RelativePath;
    type ExternalPathString = ExternalPath;
    type AbsoluteRoute = Static | DynamicRouteTemplate;
    type OneRouterRoutes = AbsoluteRoute | RelativePathString;
    type AllRoutes = OneRouterRoutes | ExternalPathString;
    type UntypedSearchParams = Record<string, SearchValue | null | undefined>;
    type UnknownInputParams = Record<string, InputParam>;
    type InputRouteParams<Path> = Params<Path, false>;
    type InputRouteParamsBlank = Record<string, string | undefined | null>;
    type InpurRouteParamsGeneric = InputRouteParamsBlank | InputRouteParams<string>;
    type SearchParams<Path extends AllRoutes = never> = Path extends DynamicRouteTemplate ? InputRouteParams<Path> & Record<string, string | string[]> : Record<string, string | string[]>;
    type Route<Path> = {
        Params: InputRouteParams<Path>;
        Props: {
            params: InputRouteParams<Path>;
        };
        Loader: (props: {
            params: InputRouteParams<Path>;
        }) => unknown;
    };
    type NavigationRef = ReturnType<typeof useNavigationContainerRef>;
    type LinkToOptions = NavigationOptions;
    type LoadingState = NavigationLoadingState;
    type ResultState = Partial<Omit<NavigatorState, 'routes'>> & {
        routes: (Pick<NavigatorState['routes'][number], 'name'> & Partial<Omit<NavigatorState['routes'][number], 'name' | 'state'>> & {
            state?: ResultState;
        })[];
        state?: ResultState;
        hash?: string;
        linkOptions?: LinkToOptions;
    };
    type RootStateListener = (state: ResultState) => void;
    type LoadingStateListener = (state: LoadingState) => void;
    type Router = typeof publicRouter;
    const router: Router;
    type WebAnchorProps = Pick<WebLinkProps, 'target' | 'rel' | 'download'>;
    type LinkProps<T extends string | object = string> = WebLinkProps<T>;
    type LinkComponent = typeof WebLink;
    const Link: LinkComponent;
    const Redirect: typeof WebRedirect;
    type SingleRoutePart<T extends string> = T extends '' | `${string}/${string}` | `${string}${Separator}${string}` | `(${string})` | `[${string}]` ? never : T;
    type CatchAllRoutePart<T extends string> = T extends '' | `${string}${Separator}${string}` | `${string}(${string})${string}` | `${string}[${string}]${string}` ? never : T;
    type SearchParamsOf<Schema> = Schema extends StandardSchemaV1 ? SearchParamsUpdate<Schema> : Record<never, never>;
    type SearchOutputOf<Schema> = Schema extends StandardSchemaV1<unknown, infer Output> ? Output : Record<string, never>;
    type SearchTypes = Declared<string, 'SearchParamTypes', Record<never, never>>;
    type SearchOutputs = Declared<string, 'SearchParamOutputs', Record<never, never>>;
    type LoaderSearchParams<Path> = PathOnly<Path> extends keyof SearchOutputs ? Extract<SearchOutputs[PathOnly<Path>], object> : undefined;
    type LinkSearchParams<Path> = PathOnly<Path> extends keyof SearchTypes ? SearchTypes[PathOnly<Path>] : UntypedSearchParams;
    type RouteTypes = Declared<string, 'RouteTypes', Record<never, never>>;
    type RouteType<Path extends string> = Path extends keyof RouteTypes ? RouteTypes[Path] : {
        Params: Params<Path, false>;
        LoaderProps: LoaderProps<Params<Path, false>, LoaderSearchParams<Path>>;
    };
    type RouteObject<Path extends string = string> = Path extends DynamicRouteTemplate ? {
        pathname: Path;
        params: Params<Path, true> & LinkSearchParams<Path>;
    } : {
        pathname: Path;
        params?: LinkSearchParams<Path>;
    };
    type Suffix = '' | `${Separator}${string}`;
    type DynamicTemplatePath<Path> = Path extends `${infer First}/${infer Rest}` ? `${DynamicTemplatePath<First>}/${DynamicTemplatePath<Rest>}` : Path extends `[${string}]` ? string : Path;
    type DynamicRoutesHref = DynamicTemplatePath<DynamicRouteTemplate>;
    type DynamicRoutesHref2 = Dynamic<string>;
    type StringHref<T extends string | object> = Static | (T extends string ? Dynamic<T> : DynamicRoutesHref) | RelativePath | ExternalPath;
    type Href<T extends string | object = string> = __routes extends {
        IsTyped: true;
    } ? `${Extract<StringHref<T>, string>}${Suffix}` | RouteObject<Extract<Static | DynamicRouteTemplate | RelativePath | ExternalPath, string>> : NavigationTarget;
}
export type Href<T extends string | object = string> = OneRouter.Href<T>;
export type RouteType<Path extends string = string> = OneRouter.RouteType<Path>;
export declare function href<T extends OneRouter.Href>(value: T): T;
export {};
