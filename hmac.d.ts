// Generated from the ZX01 image descriptor table.
export interface MacState {
  readonly name: string;
  readonly digest_size: number;
  readonly block_size: number;
  update: (arg0: Uint8Array) => void;
  digest: () => Uint8Array;
  hexdigest: () => string;
  copy: () => MacState;
}

export declare function _hmac_new(
  arg0: Uint8Array,
  arg1: Uint8Array,
  arg2: string
): MacState;

export declare const _HMAC: any;
export declare const digest_size: null;
export declare const trans_36: Uint8Array;
export declare const trans_5C: Uint8Array;

export declare function compare_digest(
  arg0: string | Uint8Array,
  arg1: string | Uint8Array
): boolean;

export declare function digest(
  arg0: Uint8Array,
  arg1: Uint8Array,
  arg2: string | (() => any)
): Uint8Array;

export declare function HMAC(
  arg0: Uint8Array,
  arg1?: Uint8Array,
  arg2?: string | (() => any)
): MacState;

export declare function create(
  arg0: Uint8Array,
  arg1?: Uint8Array,
  arg2?: string | (() => any)
): MacState;
