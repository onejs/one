import { type ButtonProps } from "./Button.js";
export declare function CommandButton({ command, children, disabled, onClick, ...props }: ButtonProps & {
    command: string;
}): import("react").JSX.Element;
