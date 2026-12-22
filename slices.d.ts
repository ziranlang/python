// Generated from the ZX01 image descriptor table.
export type SliceConstructor = ((arg0: any) => Slice) &
  ((arg0: any, arg1: any) => Slice) &
  ((arg0: any, arg1: any, arg2: any) => Slice);

export interface Slice {
  readonly start: any;
  readonly stop: any;
  readonly step: any;
  indices: (
    arg0: number | boolean | { __index__: () => number }
  ) => [number, number, number];
}

export declare const slice: SliceConstructor;
