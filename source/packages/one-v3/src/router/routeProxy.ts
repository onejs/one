import { createRoute } from './hooks'
import type { OneRouter } from './routeTypes'

type Part<Paths> = Paths extends `${infer Head}/${string}` ? Head : Paths
type ChildPath<Paths, Segment> = Paths extends `${Segment & string}/${infer Tail}`
  ? Tail
  : never

type RouteProperty<Segment> = Segment extends
  | `[...${infer Name}]`
  | `[[...${infer Name}]]`
  ? `$${Name}`
  : Segment extends `[${infer Name}]` | `[[${infer Name}]]`
    ? `$${Name}`
    : Segment

type PathTree<Paths extends string, Base extends string> = ReturnType<
  typeof createRoute<Base>
> &
  (string extends Paths
    ? { [name: string]: PathTree<string, string> }
    : {
        [Segment in Part<Paths> as RouteProperty<Segment>]: PathTree<
          ChildPath<Paths, Segment>,
          `${Base}/${Segment}`
        >
      })

type TrimSlash<Path> = Path extends `/${infer Rest}` ? Rest : Path
type PublicRouteTree = PathTree<TrimSlash<Extract<OneRouter.AbsoluteRoute, string>>, ''>

const routeTools = /* @__PURE__ */ createRoute()

function routeBranch(): PublicRouteTree {
  const branch: PublicRouteTree = Object.create(routeTools)
  return new Proxy(branch, {
    get(_target, key) {
      if (Object.hasOwn(routeTools, key)) return Reflect.get(routeTools, key)
      if (typeof key === 'string') return routeBranch()
    },
  })
}

export const route = /* @__PURE__ */ routeBranch()
