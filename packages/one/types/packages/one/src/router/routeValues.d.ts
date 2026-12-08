import { type Value } from "../platform/values.js";
import type { RouteParams } from "../../../one-route-manifest/src/match.js";
export type RouteValues = Readonly<{
    pathname: Value<string>;
    href: Value<string>;
    params: Value<RouteParams>;
}>;
export declare function useRouteValues(): RouteValues;
