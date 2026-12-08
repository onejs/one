import type { Skin, SkinDefinition, SkinRole } from "./types.js";
export declare function defineSkin(definition: SkinDefinition): Skin;
export declare function stripValueOf(role: SkinRole, state: unknown): number | undefined;
export declare function stripPosition(role: SkinRole, state: unknown, scale: number, overrideValue?: number): string | undefined;
