import { interaction as base, rowsSvg, surfaceBox } from "./ooi_list.js";

export const interaction = base;
export const rows = (s, ui) => rowsSvg(s, ui);
export const surface = (s, ui) => surfaceBox(s, ui);
