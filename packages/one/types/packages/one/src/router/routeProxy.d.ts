import { createRoute } from "./hooks.js";
import type { OneRouter } from "./routeTypes.js";
type Part<Paths> = Paths extends `${infer Head}/${string}` ? Head : Paths;
type ChildPath<Paths, Segment> = Paths extends `${Segment & string}/${infer Tail}` ? Tail : never;
type RouteProperty<Segment> = Segment extends `[...${infer Name}]` | `[[...${infer Name}]]` ? `$${Name}` : Segment extends `[${infer Name}]` | `[[${infer Name}]]` ? `$${Name}` : Segment;
type PathTree<Paths extends string, Base extends string> = ReturnType<typeof createRoute<Base>> & (string extends Paths ? {
    [name: string]: PathTree<string, string>;
} : {
    [Segment in Part<Paths> as RouteProperty<Segment>]: PathTree<ChildPath<Paths, Segment>, `${Base}/${Segment}`>;
});
type TrimSlash<Path> = Path extends `/${infer Rest}` ? Rest : Path;
type PublicRouteTree = PathTree<TrimSlash<Extract<OneRouter.AbsoluteRoute, string>>, ''>;
export declare const route: PublicRouteTree;
export {};
