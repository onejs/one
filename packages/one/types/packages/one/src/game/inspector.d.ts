import { type Plugin, type World } from "./world.js";
declare function inspectorPlugin(): Plugin;
declare function Panel({ world }: {
    world: World;
}): import("react").JSX.Element;
export declare const Inspector: {
    plugin: () => Plugin;
    Panel: (_: {
        world: World;
    }) => null;
} | {
    plugin: typeof inspectorPlugin;
    Panel: typeof Panel;
};
export {};
