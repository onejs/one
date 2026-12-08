import { type Vec3Tuple } from "../math.js";
import { type Plugin } from "../world.js";
export type FollowCameraOptions = {
    offset?: Vec3Tuple;
    stiffness?: number;
    bank?: number;
};
export declare function followCamera(camera: number, target: number, { offset, stiffness, bank }?: FollowCameraOptions): Plugin;
export type FlyControlsOptions = {
    speed?: number;
    lookSpeed?: number;
};
export declare function flyControls(camera: number, { speed, lookSpeed }?: FlyControlsOptions): Plugin;
